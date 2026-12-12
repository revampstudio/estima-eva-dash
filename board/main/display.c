/* display.c - the 800x480 RGB panel and LVGL on it. NOT TESTED ON HARDWARE.
 *
 * No panel driver of our own: ESP-IDF's esp_lcd RGB panel driver clocks the pixels out, and
 * Espressif's esp_lvgl_port component runs LVGL (task, tick, flush, vsync wait).
 *
 * How it is set up, following README "Memory estimate" / "Risks":
 *  - two full framebuffers in PSRAM (2 x 768 kB), owned by the panel driver;
 *  - LVGL in direct mode draws only what changed, straight into the hidden one; the driver swaps
 *    them at the next vertical blank (no tearing) and LVGL copies the changed areas across;
 *  - bounce buffers: the driver copies each LCD_BOUNCE_LINES lines from PSRAM to internal RAM just
 *    before sending them, so a busy PSRAM / flash bus (WiFi, drawing) cannot starve the panel.
 *    That is the usual cure for flicker and picture drift on these boards.
 *
 * Portrait builds (DASH_PORTRAIT, ./board/build.sh portrait) keep the same panel set-up and the same
 * two framebuffers swapped at the end of a frame, but not esp_lvgl_port's display. Neither it nor
 * LVGL turns the picture in this mode (sources read for esp_lvgl_port 2.9.2, ESP-IDF 5.5.6,
 * LVGL 9.6.0):
 *  - esp_lvgl_port, software rotation (sw_rotate): "you cannot use neither direct_mode nor
 *    full_refresh" (managed_components/espressif__esp_lvgl_port/README.md line 311); its flush
 *    (src/lvgl9/esp_lvgl_port_disp.c lines 722-738) turns only the flushed area into a third buffer,
 *    then in direct mode hands the whole of that buffer to the panel (lines 755-763): wrong picture.
 *  - esp_lvgl_port, "hardware" rotation: esp_lcd_panel_swap_xy / mirror (lines 775-816). The RGB
 *    driver applies that only when it copies a separate draw buffer into the framebuffer it is
 *    showing (esp-idf components/esp_lcd/rgb/esp_lcd_panel_rgb.c lines 675-697, the copy macro in
 *    rgb_lcd_rotation_sw.h line 48: tears); a draw buffer that IS a framebuffer, as with
 *    avoid_tearing, is shown as it is (esp_lcd_panel_rgb.c lines 698-704).
 *  - LVGL's own rotation in direct mode needs LV_DRAW_TRANSFORM_USE_MATRIX
 *    (third_party/lvgl/src/display/lv_display.c lines 1128-1141), which the software renderer
 *    does not do for rectangles and text (only its vector path reads layer->matrix).
 * So here LVGL draws the 480x800 picture in strips into a small buffer in internal RAM (partial
 * mode), and each strip is turned with LVGL's lv_draw_rotate() straight into the framebuffer that
 * is NOT on screen. After the last strip of a frame that framebuffer is handed to the driver, which
 * shows it from the next frame boundary on. The wait for that boundary comes only when the next
 * frame's first strip is ready (LVGL works out the layout and draws that strip meanwhile); then the
 * areas the previous frame drew are copied into the now free buffer, minus what the new frame
 * redraws anyway, so both always hold the whole picture (what LVGL's direct mode does itself).
 * Measured on the board (DASH_PERF, 7 Dec 2026): this, rather than waiting and copying right after
 * each hand-over, took the normal screen from 17-19 to 21-23 frames/s, the same as landscape.
 */
#include "platform.h"
#include "board_config.h"

#include "driver/gpio.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "ui_kit.h"                 /* DASH_PORTRAIT, UI_W, UI_H */

/* Normal build: two framebuffers, swapped at the vertical blank. DASH_NO_VSYNC (cmake
 * -DDASH_NO_VSYNC=1) is only for running the firmware in Espressif's QEMU, which has no LCD
 * peripheral and so never signals a vertical blank: one framebuffer, a small draw buffer, no waiting. */
#ifdef DASH_NO_VSYNC
#define TEAR_FREE 0
#define NUM_FBS   1
#else
#define TEAR_FREE 1
#define NUM_FBS   2
#endif

static const char *TAG = "display";
static uint32_t s_frames;

static void on_frame(lv_event_t *e)
{
    (void)e;
    s_frames++;
}

uint32_t display_frames(void) { return s_frames; }
void display_backlight(bool on) { gpio_set_level(LCD_GPIO_BACKLIGHT, on ? 1 : 0); }

#if DASH_PORTRAIT
#include <string.h>
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "lvgl_private.h"           /* the display's invalidated areas (on_render_start), lv_area_diff */

#if DASH_PORTRAIT_ROTATION != 90 && DASH_PORTRAIT_ROTATION != 270
#error "DASH_PORTRAIT_ROTATION (board_config.h) must be 90 or 270"
#endif
#if UI_W != LCD_V_RES || UI_H != LCD_H_RES
#error "the portrait UI must be the panel turned on its side"
#endif

#define STRIP_LINES 32              /* LVGL draws this many portrait lines at a time (30 kB) */
#define AREAS_MAX   LV_INV_BUF_SIZE /* LVGL never has more invalidated areas than this in one frame */
#define PIECES_MAX  64              /* pieces while working out what to copy across (see sync_back) */

/* DASH_PERF 1 (debug only): every 10 s, log where the portrait frame time goes (drawing, turning,
 * waiting for the frame boundary, copying across) and how many pixels each frame turns and copies. */
#ifndef DASH_PERF
#define DASH_PERF 0
#endif
#if DASH_PERF
#include "esp_timer.h"
static struct {
    int64_t refr_start, frame_end, last_print;
    int64_t frame, rotate, wait, sync, gap, gap_max;  /* microseconds, summed over the period */
    uint64_t px_flush, px_sync;
    uint32_t frames, flushes, areas, shown_at, vs[5]; /* vs: pictures shown for 1, 2, 3, 4, 5+ panel frames */
} s_perf;
static void perf_refr_start(lv_event_t *e)
{
    (void)e;
    s_perf.refr_start = esp_timer_get_time();
    if (s_perf.frame_end) {
        const int64_t g = s_perf.refr_start - s_perf.frame_end;
        s_perf.gap += g;
        if (g > s_perf.gap_max) s_perf.gap_max = g;
    }
}
#define PERF_NOW() esp_timer_get_time()
#define PERF(x) x
#else
#define PERF_NOW() 0
#define PERF(x)
#endif

static esp_lcd_panel_handle_t s_panel;
static uint16_t *s_fb[2];           /* the panel driver's framebuffers (the same one twice without vsync) */
static int s_back;                  /* the one not on screen: strips are turned into it */
static SemaphoreHandle_t s_frame_done;
static portMUX_TYPE s_latch_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t s_latches; /* times the driver has started a frame from the buffer it was last given */
static uint32_t s_swap_latches;     /* s_latches when the last finished buffer was handed over */
static bool s_swap_pending;         /* handed over, but the driver may still be reading the other one */
static bool s_first_flush;          /* the next flush is the first of a frame */
static lv_area_t s_cur[AREAS_MAX];  /* portrait areas LVGL redraws in the frame being drawn */
static lv_area_t s_prev[AREAS_MAX]; /* ... and in the frame before, now in only one of the buffers */
static int s_ncur, s_nprev;

/* the driver has started a frame (bounce buffers: it latches the buffer it was last given just
 * before this): the other buffer is free once this has happened after the hand-over */
static bool IRAM_ATTR on_frame_done(esp_lcd_panel_handle_t panel, const esp_lcd_rgb_panel_event_data_t *e, void *ctx)
{
    (void)panel; (void)e; (void)ctx;
    portENTER_CRITICAL_ISR(&s_latch_lock);
    s_latches++;
    portEXIT_CRITICAL_ISR(&s_latch_lock);
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_frame_done, &woken);
    return woken == pdTRUE;
}

/* where a portrait area lands on the panel; matches what lv_draw_rotate() does with that angle */
static void to_panel(const lv_area_t *a, lv_area_t *p)
{
#if DASH_PORTRAIT_ROTATION == 90    /* portrait (x, y) -> panel (y, 479 - x) */
    p->x1 = a->y1; p->x2 = a->y2;
    p->y1 = LCD_V_RES - 1 - a->x2; p->y2 = LCD_V_RES - 1 - a->x1;
#else                               /* portrait (x, y) -> panel (799 - y, x) */
    p->x1 = LCD_H_RES - 1 - a->y2; p->x2 = LCD_H_RES - 1 - a->y1;
    p->y1 = a->x1; p->y2 = a->x2;
#endif
}

/* the areas LVGL is about to redraw this frame (joined areas are covered by another one) */
static void on_render_start(lv_event_t *e)
{
    lv_display_t *d = lv_event_get_current_target(e);
    s_ncur = 0;
    for (uint32_t i = 0; i < d->inv_p && s_ncur < AREAS_MAX; i++)
        if (!d->inv_area_joined[i]) s_cur[s_ncur++] = d->inv_areas[i];
    s_first_flush = true;
}

/* Bring the back buffer up to date: copy in what the previous frame drew into the other one,
 * except what this frame is about to redraw anyway (LVGL's own direct mode does the same). */
static void sync_back(void)
{
    static lv_area_t pieces[2][PIECES_MAX];
    const uint16_t *front = s_fb[s_back ^ 1];
    uint16_t *back = s_fb[s_back];
    for (int k = 0; k < s_nprev; k++) {
        int n = 1, cur = 0;
        pieces[0][0] = s_prev[k];
        for (int c = 0; c < s_ncur && n; c++) {
            int m = 0;
            bool full = false;
            for (int i = 0; i < n; i++) {
                lv_area_t out[4];
                const int8_t r = full ? -1 : lv_area_diff(out, &pieces[cur][i], &s_cur[c]);
                if (r < 0 || m + r > PIECES_MAX) {
                    if (r >= 0) full = true;    /* no room to split: copy this piece whole */
                    pieces[cur ^ 1][m++] = pieces[cur][i];
                } else {
                    for (int j = 0; j < r; j++) pieces[cur ^ 1][m++] = out[j];
                }
            }
            n = m;
            cur ^= 1;
        }
        for (int i = 0; i < n; i++) {
            lv_area_t p;
            to_panel(&pieces[cur][i], &p);
            const size_t bytes = (size_t)lv_area_get_width(&p) * sizeof(uint16_t);
            PERF(s_perf.px_sync += (uint64_t)lv_area_get_size(&p));
            for (int32_t y = p.y1; y <= p.y2; y++)
                memcpy(back + y * LCD_H_RES + p.x1, front + y * LCD_H_RES + p.x1, bytes);
        }
    }
}

/* Before the first strip of a frame goes into the back buffer: if the last finished buffer was
 * handed over, wait until the driver has really moved on to it (the frame boundary), then the
 * other one is free. Waiting here rather than right after the hand-over lets LVGL work out the
 * next frame's layout and draw its first strip meanwhile. */
static void finish_swap(void)
{
    if (!s_swap_pending) return;
    PERF(const int64_t t0 = PERF_NOW());
    while (s_latches == s_swap_latches) xSemaphoreTake(s_frame_done, portMAX_DELAY);
    PERF(const int64_t t1 = PERF_NOW());
    PERF(s_perf.wait += t1 - t0);
#if DASH_PERF
    const uint32_t shown = s_latches - s_perf.shown_at;
    if (s_perf.shown_at) s_perf.vs[LV_CLAMP(1, shown, 5) - 1]++;
    s_perf.shown_at = s_latches;
#endif
    s_swap_pending = false;
    s_back ^= 1;
    sync_back();
    PERF(s_perf.sync += PERF_NOW() - t1);
}

static void flush_portrait(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    if (s_first_flush) {
        s_first_flush = false;
        finish_swap();
    }
    PERF(const int64_t t0 = PERF_NOW());
    lv_area_t p;
    const int32_t w = lv_area_get_width(a), h = lv_area_get_height(a);
    to_panel(a, &p);
    /* LVGL's loop already writes each panel row left to right (sequential in PSRAM); a hand-written
     * version with 32-bit stores in IRAM measured no faster on the board */
    lv_draw_rotate(px, s_fb[s_back] + p.y1 * LCD_H_RES + p.x1, w, h,
                   (int32_t)lv_draw_buf_width_to_stride((uint32_t)w, LV_COLOR_FORMAT_RGB565), LCD_H_RES * 2,
                   DASH_PORTRAIT_ROTATION == 90 ? LV_DISPLAY_ROTATION_90 : LV_DISPLAY_ROTATION_270, LV_COLOR_FORMAT_RGB565);
#if DASH_PERF
    s_perf.rotate += PERF_NOW() - t0;
    s_perf.px_flush += (uint64_t)w * (uint64_t)h;
    s_perf.flushes++;
#endif
    if (lv_display_flush_is_last(d)) {
        /* hand the finished buffer over; the driver shows it from the next frame on. The lock
         * stops on_frame_done counting a frame between the hand-over and reading the count. */
        portENTER_CRITICAL(&s_latch_lock);
        esp_lcd_panel_draw_bitmap(s_panel, 0, 0, LCD_H_RES, LCD_V_RES, s_fb[s_back]);
        s_swap_latches = s_latches;
        portEXIT_CRITICAL(&s_latch_lock);
        s_swap_pending = s_fb[0] != s_fb[1];
        memcpy(s_prev, s_cur, sizeof s_cur[0] * (size_t)s_ncur);
        s_nprev = s_ncur;
#if DASH_PERF
        const int64_t t = PERF_NOW();
        s_perf.frame += t - s_perf.refr_start;
        s_perf.frame_end = t;
        s_perf.areas += (uint32_t)s_ncur;
        s_perf.frames++;
        if (t - s_perf.last_print >= 10000000) {
            const uint32_t n = s_perf.frames ? s_perf.frames : 1;
            ESP_LOGI(TAG, "perf %lu frames, ms/frame: work %.1f = render %.1f + rotate %.1f + wait %.1f + sync %.1f;"
                     " gap avg %.1f max %.1f; px/frame turned %lu copied %lu; flushes %.1f areas %.1f;"
                     " shown for 1:%lu 2:%lu 3:%lu 4:%lu 5+:%lu panel frames",
                     (unsigned long)s_perf.frames, s_perf.frame / 1000.0 / n,
                     (s_perf.frame - s_perf.rotate - s_perf.wait - s_perf.sync) / 1000.0 / n,
                     s_perf.rotate / 1000.0 / n, s_perf.wait / 1000.0 / n, s_perf.sync / 1000.0 / n,
                     s_perf.gap / 1000.0 / n, s_perf.gap_max / 1000.0,
                     (unsigned long)(s_perf.px_flush / n), (unsigned long)(s_perf.px_sync / n),
                     (double)s_perf.flushes / n, (double)s_perf.areas / n,
                     (unsigned long)s_perf.vs[0], (unsigned long)s_perf.vs[1], (unsigned long)s_perf.vs[2],
                     (unsigned long)s_perf.vs[3], (unsigned long)s_perf.vs[4]);
            const uint32_t shown_at = s_perf.shown_at;
            memset(&s_perf, 0, sizeof s_perf);
            s_perf.shown_at = shown_at;
            s_perf.last_print = t;
            s_perf.frame_end = t;
        }
#endif
    }
    lv_display_flush_ready(d);
}

static lv_display_t *add_portrait_display(esp_lcd_panel_handle_t panel)
{
    void *fb0 = NULL, *fb1 = NULL;
    esp_err_t err = NUM_FBS == 2 ? esp_lcd_rgb_panel_get_frame_buffer(panel, 2, &fb0, &fb1)
                                 : esp_lcd_rgb_panel_get_frame_buffer(panel, 1, &fb0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "framebuffers: %s", esp_err_to_name(err));
        return NULL;
    }
    s_panel = panel;
    s_fb[0] = fb0;
    s_fb[1] = NUM_FBS == 2 ? fb1 : fb0;
    s_back = NUM_FBS == 2 ? 1 : 0;              /* the driver starts out showing framebuffer 0 */
    s_frame_done = xSemaphoreCreateBinary();
    if (!s_frame_done) return NULL;
    if (TEAR_FREE) {
        /* with bounce buffers this fires when the driver moves on to the framebuffer last given */
        const esp_lcd_rgb_panel_event_callbacks_t cbs = { .on_frame_buf_complete = on_frame_done };
        err = esp_lcd_rgb_panel_register_event_callbacks(panel, &cbs, NULL);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "panel callbacks: %s", esp_err_to_name(err));
            return NULL;
        }
    }

    const size_t strip = (size_t)LCD_V_RES * STRIP_LINES * sizeof(uint16_t);
    void *buf = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, strip, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) {
        ESP_LOGW(TAG, "no internal RAM for the strip buffer: using PSRAM (slower)");
        buf = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, strip, MALLOC_CAP_SPIRAM);
    }
    if (!buf) return NULL;

    if (!lvgl_port_lock(0)) return NULL;
    lv_display_t *disp = lv_display_create(LCD_V_RES, LCD_H_RES);
    if (disp) {
        lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
        lv_display_set_buffers(disp, buf, NULL, (uint32_t)strip, LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(disp, flush_portrait);
        lv_display_add_event_cb(disp, on_render_start, LV_EVENT_RENDER_START, NULL);
#if DASH_PERF
        lv_display_add_event_cb(disp, perf_refr_start, LV_EVENT_REFR_START, NULL);
#endif
    }
    lvgl_port_unlock();
    return disp;
}
#endif

lv_display_t *display_init(void)
{
    /* backlight off until there is a picture */
    const gpio_config_t bl = { .pin_bit_mask = 1ULL << LCD_GPIO_BACKLIGHT, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&bl);
    gpio_set_level(LCD_GPIO_BACKLIGHT, 0);

    const esp_lcd_rgb_panel_config_t panel_cfg = {
        .clk_src = LCD_CLK_SRC_PLL160M,
        .timings = {
            .pclk_hz = LCD_PCLK_HZ,
            .h_res = LCD_H_RES,
            .v_res = LCD_V_RES,
            .hsync_pulse_width = LCD_HSYNC_PULSE,
            .hsync_back_porch = LCD_HSYNC_BACK,
            .hsync_front_porch = LCD_HSYNC_FRONT,
            .vsync_pulse_width = LCD_VSYNC_PULSE,
            .vsync_back_porch = LCD_VSYNC_BACK,
            .vsync_front_porch = LCD_VSYNC_FRONT,
            .flags = { .pclk_active_neg = LCD_PCLK_ACTIVE_NEG },
        },
        .data_width = 16,
        .bits_per_pixel = 16,
        .num_fbs = NUM_FBS,
        .bounce_buffer_size_px = TEAR_FREE ? LCD_H_RES * LCD_BOUNCE_LINES : 0,
        .psram_trans_align = 64,
        .hsync_gpio_num = LCD_GPIO_HSYNC,
        .vsync_gpio_num = LCD_GPIO_VSYNC,
        .de_gpio_num = LCD_GPIO_DE,
        .pclk_gpio_num = LCD_GPIO_PCLK,
        .disp_gpio_num = GPIO_NUM_NC,
        .data_gpio_nums = LCD_GPIO_DATA,
        .flags = { .fb_in_psram = 1 },
    };
    esp_lcd_panel_handle_t panel = NULL;
    esp_err_t err = esp_lcd_new_rgb_panel(&panel_cfg, &panel);
    if (err == ESP_OK) err = esp_lcd_panel_reset(panel);
    if (err == ESP_OK) err = esp_lcd_panel_init(panel);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "RGB panel: %s (is the 8 MB PSRAM found? see the boot log above)", esp_err_to_name(err));
        return NULL;
    }

    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_stack = 16 * 1024;        /* drawing, plus the dashboard's own tick (main.c) */
    port_cfg.task_affinity = 1;             /* WiFi and the TCP stack keep core 0 */
    port_cfg.task_max_sleep_ms = 20;
    err = lvgl_port_init(&port_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "lvgl_port_init: %s", esp_err_to_name(err));
        return NULL;
    }

#if DASH_PORTRAIT
    lv_display_t *disp = add_portrait_display(panel);
    if (!disp) {
        ESP_LOGE(TAG, "portrait display set-up failed");
        return NULL;
    }
#else
    const lvgl_port_display_cfg_t disp_cfg = {
        .panel_handle = panel,
        .buffer_size = TEAR_FREE ? LCD_H_RES * LCD_V_RES : LCD_H_RES * 48,
        .hres = LCD_H_RES,
        .vres = LCD_V_RES,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = { .direct_mode = TEAR_FREE, .buff_spiram = !TEAR_FREE },
    };
    const lvgl_port_display_rgb_cfg_t rgb_cfg = { .flags = { .bb_mode = TEAR_FREE, .avoid_tearing = TEAR_FREE } };
    lv_display_t *disp = lvgl_port_add_disp_rgb(&disp_cfg, &rgb_cfg);
    if (!disp) {
        ESP_LOGE(TAG, "lvgl_port_add_disp_rgb failed");
        return NULL;
    }
#endif
    if (lvgl_port_lock(0)) {
        lv_display_add_event_cb(disp, on_frame, LV_EVENT_REFR_READY, NULL);
        lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
        lv_obj_set_style_bg_opa(lv_screen_active(), LV_OPA_COVER, 0);
        lvgl_port_unlock();
    }

    gpio_set_level(LCD_GPIO_BACKLIGHT, 1);
    ESP_LOGI(TAG, "panel %dx%d, pixel clock %d MHz, %d framebuffer(s) in PSRAM%s",
             LCD_H_RES, LCD_V_RES, LCD_PCLK_HZ / 1000000, NUM_FBS,
             TEAR_FREE ? ", bounce buffer, swap at the vertical blank" : " (DASH_NO_VSYNC test build)");
    if (DASH_PORTRAIT)
        ESP_LOGI(TAG, "portrait %dx%d, turned %d degrees in software", UI_W, UI_H, DASH_PORTRAIT_ROTATION);
    return disp;
}
