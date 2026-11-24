/* export.c - headless screenshot exporter. No window, no SDL: LVGL renders into a plain
 * RGB565 framebuffer exactly as it will on the panel, and each frame is written as a PNG
 * (RGB565 expanded to 8-bit; PNG encoding by the lodepng copy that ships inside LVGL).
 *
 *   dash_export <out-dir>                    one PNG per state, named by state, blinking parts shown
 *   dash_export --record <1-7> <out.mp4>     a scenario as a 30 fps video, straight from the
 *                                            framebuffer: the clock is stepped 1/30 s per frame,
 *                                            so the result is the same on every run (needs ffmpeg)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "src/libs/lodepng/lodepng.h"
#include "../firmware/ui/dash_ui.h"
#include "sim_data.h"

#define W 800
#define H 480

static uint16_t s_fb[W * H];            /* the framebuffer: RGB565, one full frame */
static uint32_t s_ticks;

static uint32_t tick_cb(void) { return s_ticks; }

static void flush_cb(lv_display_t *d, const lv_area_t *area, uint8_t *px)
{
    (void)area; (void)px;               /* direct mode: LVGL has already drawn into s_fb */
    lv_display_flush_ready(d);
}

static int write_png(const char *path)
{
    static uint8_t rgb[W * H * 3];
    for (int i = 0; i < W * H; i++) {
        uint16_t p = s_fb[i];
        uint8_t r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
        rgb[3 * i + 0] = (uint8_t)((r << 3) | (r >> 2));
        rgb[3 * i + 1] = (uint8_t)((g << 2) | (g >> 4));
        rgb[3 * i + 2] = (uint8_t)((b << 3) | (b >> 2));
    }
    unsigned char *png = NULL;
    size_t size = 0;
    unsigned err = lodepng_encode24(&png, &size, rgb, W, H);
    if (err) { fprintf(stderr, "png encode error %u\n", err); return 1; }
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return 1; }
    fwrite(png, 1, size, f);
    fclose(f);
    lv_free(png);
    return 0;
}

static void render(sim_t *sim, warn_state_t st)
{
    sim_gallery(sim, st);
    dash_ui_update(&sim->car, &sim->out);
    s_ticks += 50;
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
}

/* Every frame goes to ffmpeg as raw RGB565, exactly as the panel would get it. No sound track. */
static int record(sim_t *sim, scenario_t sc, const char *out)
{
    char cmd[1024];
    snprintf(cmd, sizeof cmd,
             "ffmpeg -hide_banner -loglevel error -y -f rawvideo -pixel_format rgb565le -video_size %dx%d "
             "-framerate 30 -i - -an -vf scale=out_color_matrix=bt709:flags=accurate_rnd+full_chroma_int "
             "-c:v libx264 -preset slow -crf 16 -pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 "
             "-color_trc bt709 -movflags +faststart '%s'", W, H, out);
    FILE *ff = popen(cmd, "w");
    if (!ff) { perror("ffmpeg"); return 1; }

    uint32_t frames = scenario_length_ms(sc) * 30u / 1000u;
    warn_state_t last = WARN_STATE_COUNT;
    sim_power_on(sim);
    for (uint32_t f = 0; f < frames; f++) {
        uint32_t t = (uint32_t)((uint64_t)f * 1000u / 30u), dt = t - s_ticks;
        s_ticks = t;
        scenario_apply(sc, t, sim);
        sim_tick(sim, dt);
        dash_ui_update(&sim->car, &sim->out);
        lv_timer_handler();                     /* runs the animations and redraws what changed */
        if (sim->out.top != last) {
            last = sim->out.top;
            fprintf(stderr, "frame %5u  %6.2f s  %s\n", (unsigned)f, t / 1000.0, warn_state_id(last));
        }
        if (fwrite(s_fb, sizeof s_fb, 1, ff) != 1) { perror("write to ffmpeg"); pclose(ff); return 1; }
    }
    int rc = pclose(ff);
    fprintf(stderr, "%u frames, %.1f s at 30 fps -> %s%s\n", (unsigned)frames, frames / 30.0, out, rc ? " (ffmpeg FAILED)" : "");
    return rc ? 1 : 0;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    static sim_t sim;
    bool rec = argc == 4 && strcmp(argv[1], "--record") == 0 && argv[2][0] >= '1' && argv[2][0] < '1' + SCN_COUNT;
    if (argc > 1 && argv[1][0] == '-' && !rec) {
        fprintf(stderr, "usage: dash_export <out-dir> | dash_export --record <1-%d> <out.mp4>\n", (int)SCN_COUNT);
        return 2;
    }

    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, s_fb, NULL, sizeof s_fb, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(disp, flush_cb);

    if (rec) {
        dash_ui_init(lv_screen_active());
        return record(&sim, (scenario_t)(argv[2][0] - '1'), argv[3]);
    }

    lv_mem_monitor_t m0, m1, m2;
    lv_mem_monitor(&m0);
    dash_ui_init(lv_screen_active());
    dash_ui_set_still(true);
    lv_mem_monitor(&m1);

    /* pass 1: draw every state once, without PNG encoding, to measure LVGL's own heap use */
    for (int st = 0; st < WARN_STATE_COUNT; st++) render(&sim, (warn_state_t)st);
    lv_mem_monitor(&m2);
    printf("LVGL heap: %u bytes before UI, %u bytes with all screens built, peak %u bytes while drawing\n",
           (unsigned)(m0.total_size - m0.free_size), (unsigned)(m1.total_size - m1.free_size),
           (unsigned)m2.max_used);

    /* pass 2: draw and save */
    int bad = 0;
    for (int st = 0; st < WARN_STATE_COUNT; st++) {
        char path[512];
        render(&sim, (warn_state_t)st);
        if (sim.out.top != (warn_state_t)st) {
            fprintf(stderr, "gallery for %s ended in %s\n", warn_state_id((warn_state_t)st), warn_state_id(sim.out.top));
            bad++;
        }
        snprintf(path, sizeof path, "%s/%s.png", dir, warn_state_id((warn_state_t)st));
        bad += write_png(path);
        printf("wrote %s\n", path);
    }
    return bad ? 1 : 0;
}
