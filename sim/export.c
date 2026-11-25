/* export.c - headless screenshot exporter and video recorder. No window: LVGL renders into a plain
 * RGB565 framebuffer exactly as it will on the panel, and each frame is written as a PNG
 * (RGB565 expanded to 8-bit; PNG encoding by the lodepng copy that ships inside LVGL).
 *
 *   dash_export <out-dir>                    one PNG per state, named by state, blinking parts shown
 *   dash_export --record <1-7> <out.mp4>     a scenario as a 30 fps video, straight from the
 *                                            framebuffer: the clock is stepped 1/30 s per frame,
 *                                            so the result is the same on every run (needs ffmpeg).
 *                                            The sound track is the real sound logic (sound_update)
 *                                            on the same clock, mixed by the simulator's own mixer
 *                                            (sim_sound.c; SDL is used only to read the WAV files).
 *   dash_export --timeline <1-7>             the same run without drawing: prints when each screen
 *                                            and each sound starts
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "src/libs/lodepng/lodepng.h"
#include "../firmware/ui/dash_ui.h"
#include "sim_data.h"
#include "sim_sound.h"
#include "../firmware/ui/screens.h"
#include "../firmware/logic/sound.h"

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

#define FPS 30u
#define SAMPLES_PER_FRAME (SIM_SOUND_RATE / FPS)        /* 735: a whole number, so sound and picture stay locked */

static uint32_t s_rec_frame;
static int s_slot_count[SOUND_SLOT_COUNT], s_with_file;

static void on_sound(const char *slot, int mode, int has_file)
{
    fprintf(stderr, "sound  frame %5u  %6.2f s  %-14s %s%s\n", (unsigned)s_rec_frame, s_rec_frame / (double)FPS,
            slot, mode == 0 ? "once" : mode == 1 ? "repeat start" : "repeat stop", mode != 2 && !has_file ? "  (no file: silent)" : "");
    if (mode == 2) return;
    s_with_file += has_file;
    for (int i = 0; i < SOUND_SLOT_COUNT; i++)
        if (strcmp(slot, sound_slot_info((sound_slot_t)i)->name) == 0) s_slot_count[i]++;
}

/* Every frame goes to ffmpeg as raw RGB565, exactly as the panel would get it. The sound for that
 * frame (735 samples) comes from the same mixer the Mac simulator plays through, then ffmpeg adds
 * it to the picture as AAC. Nothing is edited in afterwards. */
static int record(sim_t *sim, scenario_t sc, const char *out)
{
    char cmd[2048], vtmp[600], atmp[600];
    sound_ctx_t snd;
    sound_init(&snd);
    sim_sound_offline();
    sim_sound_on_event(on_sound);
    if (!out) {                                 /* --timeline: the same clock and logic, nothing drawn */
        uint32_t frames = scenario_length_ms(sc) * FPS / 1000u, now = 0;
        warn_state_t last = WARN_STATE_COUNT;
        fprintf(stderr, "scenario %d: %s (%u s)\n", (int)sc + 1, scenario_name(sc), (unsigned)(scenario_length_ms(sc) / 1000u));
        sim_power_on(sim);
        for (uint32_t f = 0; f < frames; f++) {
            uint32_t t = (uint32_t)((uint64_t)f * 1000u / FPS);
            s_rec_frame = f;
            scenario_apply(sc, t, sim);
            sim_tick(sim, t - now);
            now = t;
            if (sim->out.top != last) {
                last = sim->out.top;
                fprintf(stderr, "screen frame %5u  %6.2f s  %s\n", (unsigned)f, t / 1000.0, warn_state_id(last));
            }
            sound_update(&snd, &sim->out, sim->car.now_ms);
        }
        return 0;
    }
    snprintf(vtmp, sizeof vtmp, "%s.video.mp4", out);
    snprintf(atmp, sizeof atmp, "%s.s16", out);
    FILE *af = fopen(atmp, "wb");
    if (!af) { perror(atmp); return 1; }
    snprintf(cmd, sizeof cmd,
             "ffmpeg -hide_banner -loglevel error -y -f rawvideo -pixel_format rgb565le -video_size %dx%d "
             "-framerate 30 -i - -an -vf scale=out_color_matrix=bt709:flags=accurate_rnd+full_chroma_int "
             "-c:v libx264 -preset slow -crf 16 -pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 "
             "-color_trc bt709 -movflags +faststart '%s'", W, H, vtmp);
    FILE *ff = popen(cmd, "w");
    if (!ff) { perror("ffmpeg"); return 1; }

    uint32_t frames = scenario_length_ms(sc) * FPS / 1000u;
    static int16_t pcm[SAMPLES_PER_FRAME];
    warn_state_t last = WARN_STATE_COUNT;
    sim_power_on(sim);
    for (uint32_t f = 0; f < frames; f++) {
        uint32_t t = (uint32_t)((uint64_t)f * 1000u / FPS), dt = t - s_ticks;
        s_ticks = t;
        s_rec_frame = f;
        scenario_apply(sc, t, sim);
        sim_tick(sim, dt);
        if (sim->out.top != last) {
            last = sim->out.top;
            fprintf(stderr, "screen frame %5u  %6.2f s  %s\n", (unsigned)f, t / 1000.0, warn_state_id(last));
        }
        sound_update(&snd, &sim->out, sim->car.now_ms);     /* same call, same place as the live simulator */
        sim_sound_render(pcm, SAMPLES_PER_FRAME);
        fwrite(pcm, sizeof pcm, 1, af);
        dash_ui_update(&sim->car, &sim->out);
        lv_timer_handler();                     /* runs the animations and redraws what changed */
        if (fwrite(s_fb, sizeof s_fb, 1, ff) != 1) { perror("write to ffmpeg"); pclose(ff); return 1; }
    }
    int rc = pclose(ff);
    fclose(af);
    fprintf(stderr, "sounds fired:");
    for (int i = 0; i < SOUND_SLOT_COUNT; i++) fprintf(stderr, " %s %d,", sound_slot_info((sound_slot_t)i)->name, s_slot_count[i]);
    fprintf(stderr, "\n");
    if (!rc && s_with_file) {
        /* picture copied untouched; 22.05 kHz mono PCM -> AAC (44.1 kHz, the rate every player takes) */
        snprintf(cmd, sizeof cmd,
                 "ffmpeg -hide_banner -loglevel error -y -i '%s' -f s16le -ar %d -ac 1 -i '%s' -map 0:v -map 1:a "
                 "-c:v copy -c:a aac -b:a 192k -ar 44100 -movflags +faststart '%s'", vtmp, SIM_SOUND_RATE, atmp, out);
        rc = system(cmd);
        remove(vtmp);
    } else if (!rc) {
        fprintf(stderr, "no sound file found: the video has no sound track\n");
        rc = rename(vtmp, out);
    }
    remove(atmp);
    fprintf(stderr, "%u frames, %.1f s at 30 fps -> %s%s\n", (unsigned)frames, frames / (double)FPS, out, rc ? " (ffmpeg FAILED)" : "");
    return rc ? 1 : 0;
}

/* Every meaning in the fault-code table must fit its box: one line at 28 px or two at 20 px,
 * measured with the real fonts. Prints the worst cases; returns how many do not fit. */
static int dtc_check(void)
{
    char t[DTC_TEXT_MAX], l1[DTC_TEXT_MAX], l2[DTC_TEXT_MAX], code[6];
    int bad = 0, one = 0, two = 0, widest = 0;
    for (unsigned i = 0; i < dtc_count(); i++) {
        dtc_lookup(dtc_code_at(i), t, sizeof t);
        int lines = dtc_fit(t, l1, l2, sizeof l1);
        if (lines == 1) one++;
        else if (lines == 2) {
            two++;
            int w = LV_MAX(ui_text_width(&font_bc600_20, l1), ui_text_width(&font_bc600_20, l2));
            if (w > widest) widest = w;
        } else {
            car_dtc_to_text(dtc_code_at(i), code);
            fprintf(stderr, "DOES NOT FIT: %s %s\n", code, t);
            bad++;
        }
    }
    printf("fault-code meanings: %u in the table, %d on one line, %d on two (widest line %d of %d px), %d do not fit\n",
           dtc_count(), one, two, widest, DTC_BOX_TEXT_W, bad);
    return bad;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    static sim_t sim;
    bool rec = argc == 4 && strcmp(argv[1], "--record") == 0 && argv[2][0] >= '1' && argv[2][0] < '1' + SCN_COUNT;
    bool tl = argc == 3 && strcmp(argv[1], "--timeline") == 0 && argv[2][0] >= '1' && argv[2][0] < '1' + SCN_COUNT;
    if (tl) return record(&sim, (scenario_t)(argv[2][0] - '1'), NULL);
    if (argc > 1 && argv[1][0] == '-' && !rec) {
        fprintf(stderr, "usage: dash_export <out-dir> | dash_export --record <1-%d> <out.mp4> | dash_export --timeline <1-%d>\n",
                (int)SCN_COUNT, (int)SCN_COUNT);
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
    int bad = dtc_check();

    /* dash_export <dir> --dtc P0C1D P0171 ...: the check-engine screen for each of these codes instead */
    if (argc > 3 && strcmp(argv[2], "--dtc") == 0) {
        for (int a = 3; a < argc; a++) {
            char path[512];
            unsigned v = (unsigned)strtoul(argv[a] + 1, NULL, 16);
            sim_gallery(&sim, WARN_CHECK_ENGINE);
            sim.car.dtc_count = 1;
            sim.car.dtc[0] = (uint16_t)((argv[a][0] == 'U' ? 0xC000u : 0u) | (v & 0x3FFFu));
            dash_ui_update(&sim.car, &sim.out);
            s_ticks += 50;
            lv_obj_invalidate(lv_screen_active());
            lv_refr_now(NULL);
            snprintf(path, sizeof path, "%s/%s.png", dir, argv[a]);
            bad += write_png(path);
        }
        return bad ? 1 : 0;
    }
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
