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
 */
#include "platform.h"
#include "board_config.h"

#include "driver/gpio.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"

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
    return disp;
}
