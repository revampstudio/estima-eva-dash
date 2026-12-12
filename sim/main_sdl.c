/* main_sdl.c - Mac simulator and, built with Emscripten, the browser simulator. The thin
 * platform layer: an 800x480 window (480x800 with DASH_PORTRAIT) from LVGL's official SDL driver, the keyboard, and a clock.
 * Everything on screen comes from firmware/ui and firmware/logic, the same code the ESP32 will run.
 *
 * Keys are listed in README.md and on screen (press H). The web page's buttons call sim_key()
 * and sim_goto_state() below, which feed the same key queue and the same gallery call.
 *
 *   dash_sim [1-7] [--state NAME] [--still]
 *     1-7            start in that scenario (7 = demo drive)
 *     --state NAME   start in the gallery at that state (e.g. COOLANT_ALARM)
 *     --still        every blinking part shown and the blink clock stopped (for screenshots)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

#include <SDL2/SDL.h>
#include "lvgl.h"
#include "../firmware/ui/dash_ui.h"
#include "../firmware/ui/ui_kit.h"          /* UI_W, UI_H */
#include "../firmware/logic/sound.h"
#include "sim_data.h"

typedef enum { MODE_GALLERY, MODE_SCENARIO, MODE_MANUAL } sim_mode_t;

static sim_t s_sim;
static sound_ctx_t s_snd;
static sim_mode_t s_mode = MODE_GALLERY;
static int s_gallery = WARN_NORMAL;
static scenario_t s_scn;
static uint32_t s_scn_t;            /* scenario clock, ms */
static int s_speed = 1;             /* time multiplier */
static bool s_paused;
static bool s_still;                /* --still: nothing blinks, gallery frames are exact */
static lv_display_t *s_disp;
static lv_obj_t *s_help;

/* ------------------------------------------------------------------ keyboard (SDL event watch) */

#define KEYQ 32
static SDL_Keycode s_keys[KEYQ];
static bool s_shift[KEYQ];
static int s_key_w, s_key_r;

static void push_key(SDL_Keycode k, bool shift)
{
    s_keys[s_key_w % KEYQ] = k;
    s_shift[s_key_w % KEYQ] = shift;
    s_key_w++;
}

static int key_watch(void *user, SDL_Event *ev)
{
    (void)user;
    if (ev->type == SDL_KEYDOWN) {
        push_key(ev->key.keysym.sym, (ev->key.keysym.mod & KMOD_SHIFT) != 0);
    }
    return 1;
}

/* ------------------------------------------------------------------ helpers */

static const char *const HELP =
    "ESTIMA DASH SIMULATOR\n"
    "\n"
    "LEFT / RIGHT   previous / next state (gallery)\n"
    "1 cold start   2 normal drive   3 overheat climb\n"
    "4 alternator failure   5 link loss   6 several faults\n"
    "7   demo drive: one 79 s drive through the main screens, fed like a real OBD adapter\n"
    "0   manual mode with healthy values\n"
    "\n"
    "Raw values (switches to manual mode; hold SHIFT for 10x)\n"
    "Q / A  rpm +-100        W / S  speed +-5\n"
    "E / D  coolant +-1      R / F  battery +-0.1 V\n"
    "T / G  intake air +-5   Y / U  fuel trim +-2 (lean / rich)\n"
    "I      engine off / on\n"
    "L  link on/off    X  coolant sensor on/off    Z  throttle sensor on/off\n"
    "O  O2 sensor stuck / switching\n"
    "C  stored fault codes 0 > 1 > 2    P  pending code    M  misfire code\n"
    "V  show the fault-code page again\n"
    "\n"
    "SPACE pause   + / -  time x1 x4 x16   B  reboot (power cycle)\n"
    "H  this help   ESC  quit";

static void set_title(void)
{
    char t[160];
    const char *mode = s_mode == MODE_GALLERY ? "gallery" : s_mode == MODE_SCENARIO ? scenario_name(s_scn) : "manual";
    snprintf(t, sizeof t, "Estima dash - %s - %s%s%s  (H = keys)", mode, warn_state_id(s_sim.out.top),
             s_speed > 1 ? (s_speed == 4 ? "  x4" : "  x16") : "", s_paused ? "  PAUSED" : "");
    lv_sdl_window_set_title(s_disp, t);
}

static void go_manual(void)
{
    if (s_mode == MODE_MANUAL) return;
    if (s_sim.out.top == WARN_BOOT || s_sim.car.link_stage != CAR_LINK_ECU) {
        uint32_t now = s_sim.car.now_ms;
        sim_healthy(&s_sim);
        s_sim.car.last_rx_ms = now;
    }
    s_mode = MODE_MANUAL;
}

static void start_gallery(int st)
{
    s_mode = MODE_GALLERY;
    s_gallery = (st + WARN_STATE_COUNT) % WARN_STATE_COUNT;
    sim_gallery(&s_sim, (warn_state_t)s_gallery);
    if (s_snd.loop != SOUND_NONE) sound_loop(SOUND_NONE);
    sound_init(&s_snd);
    printf("gallery: %s\n", warn_state_id((warn_state_t)s_gallery));
}

static void start_scenario(scenario_t sc)
{
    s_mode = MODE_SCENARIO;
    s_scn = sc;
    s_scn_t = 0;
    sim_power_on(&s_sim);
    if (s_snd.loop != SOUND_NONE) sound_loop(SOUND_NONE);
    sound_init(&s_snd);
    printf("scenario %d: %s (%u s)\n", (int)sc + 1, scenario_name(sc), (unsigned)(scenario_length_ms(sc) / 1000u));
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static void handle_key(SDL_Keycode k, bool shift)
{
    car_data_t *c = &s_sim.car;
    float m = shift ? 10.0f : 1.0f;
    switch (k) {
#ifndef __EMSCRIPTEN__
        case SDLK_ESCAPE: lv_sdl_quit(); exit(0);
#endif
        case SDLK_RIGHT: start_gallery(s_mode == MODE_GALLERY ? s_gallery + 1 : s_gallery); break;
        case SDLK_LEFT:  start_gallery(s_mode == MODE_GALLERY ? s_gallery - 1 : s_gallery); break;
        case SDLK_1: case SDLK_2: case SDLK_3: case SDLK_4: case SDLK_5: case SDLK_6: case SDLK_7:
            start_scenario((scenario_t)(k - SDLK_1)); break;
        case SDLK_0: sim_healthy(&s_sim); c->last_rx_ms = c->now_ms; s_mode = MODE_MANUAL; break;
        case SDLK_b: sim_power_on(&s_sim); sim_healthy(&s_sim); s_mode = MODE_MANUAL;
                     if (s_snd.loop != SOUND_NONE) sound_loop(SOUND_NONE);
                     sound_init(&s_snd); break;
        case SDLK_SPACE: s_paused = !s_paused; break;
        case SDLK_EQUALS: case SDLK_PLUS: case SDLK_KP_PLUS: s_speed = s_speed == 1 ? 4 : 16; break;
        case SDLK_MINUS: case SDLK_KP_MINUS: s_speed = s_speed == 16 ? 4 : 1; break;
        case SDLK_h: lv_obj_set_hidden(s_help, !lv_obj_is_hidden(s_help)); break;

        case SDLK_q: go_manual(); c->rpm = clampf(c->rpm + 100 * m, 0, 7500); break;
        case SDLK_a: go_manual(); c->rpm = clampf(c->rpm - 100 * m, 0, 7500); break;
        case SDLK_w: go_manual(); c->speed_kmh = clampf(c->speed_kmh + 5 * m, 0, 180); break;
        case SDLK_s: go_manual(); c->speed_kmh = clampf(c->speed_kmh - 5 * m, 0, 180); break;
        case SDLK_e: go_manual(); c->coolant_c = clampf(c->coolant_c + 1 * m, -30, 130); break;
        case SDLK_d: go_manual(); c->coolant_c = clampf(c->coolant_c - 1 * m, -30, 130); break;
        case SDLK_r: go_manual(); c->batt_v = clampf(c->batt_v + 0.1f * m, 8, 17); break;
        case SDLK_f: go_manual(); c->batt_v = clampf(c->batt_v - 0.1f * m, 8, 17); break;
        case SDLK_t: go_manual(); c->iat_c = clampf(c->iat_c + 5 * m, -30, 120); break;
        case SDLK_g: go_manual(); c->iat_c = clampf(c->iat_c - 5 * m, -30, 120); break;
        case SDLK_y: go_manual(); c->ltft_pct = clampf(c->ltft_pct + 2 * m, -45, 45); break;
        case SDLK_u: go_manual(); c->ltft_pct = clampf(c->ltft_pct - 2 * m, -45, 45); break;
        case SDLK_i: go_manual(); if (c->rpm > 0) { c->rpm = 0; c->speed_kmh = 0; c->batt_v = 12.4f; }
                                  else { c->rpm = 800; c->batt_v = 14.1f; } break;
        case SDLK_l: go_manual(); s_sim.link_alive = !s_sim.link_alive;
                     c->reconnect_try = 0; break;
        case SDLK_x: go_manual(); c->valid ^= CAR_F_COOLANT; break;
        case SDLK_z: go_manual(); c->valid ^= CAR_F_THROTTLE; break;
        case SDLK_o: go_manual(); s_sim.o2_switching = !s_sim.o2_switching; if (!s_sim.o2_switching) c->o2_v = 0.02f; break;
        case SDLK_c: go_manual(); c->dtc_count = (uint8_t)((c->dtc_count + 1) % 3); c->dtc[0] = 0x0155; c->dtc[1] = 0x0171;
                     c->mil = c->dtc_count > 0; break;
        case SDLK_p: go_manual(); if (c->pending_count) c->pending_count = 0; else { c->pending_count = 1; c->pending[0] = 0x0420; } break;
        case SDLK_v: warn_show_codes(&s_sim.warn); break;      /* what a touch or a button will do on the device */
        case SDLK_m: go_manual(); if (c->pending_count) c->pending_count = 0; else { c->pending_count = 1; c->pending[0] = 0x0302; } break;
        default: return;
    }
    printf("rpm %.0f  speed %.0f  coolant %.0f  batt %.1f  iat %.0f  trim %+.0f  link %s\n", (double)c->rpm,
           (double)c->speed_kmh, (double)c->coolant_c, (double)c->batt_v, (double)c->iat_c,
           (double)(c->stft_pct + c->ltft_pct), s_sim.link_alive ? "up" : "DOWN");
}

/* advance the simulation by dt of simulated time */
static void advance(uint32_t dt)
{
    static warn_state_t last_top = WARN_STATE_COUNT;
    if (s_mode == MODE_SCENARIO) {
        s_scn_t += dt;
        if (s_scn_t >= scenario_length_ms(s_scn)) { start_scenario(s_scn); return; }   /* loop */
        scenario_apply(s_scn, s_scn_t, &s_sim);
    } else if (!s_sim.link_alive && s_mode == MODE_MANUAL) {
        s_sim.car.reconnect_try = (uint8_t)(1 + s_sim.out.link_lost_ms / 4000u);
    }
    sim_tick(&s_sim, dt);

    if (s_sim.out.top != last_top) {
        printf("[%7.1f s] screen: %s\n", s_sim.car.now_ms / 1000.0, warn_state_id(s_sim.out.top));
        last_top = s_sim.out.top;
        set_title();
    }
    /* sounds: the portable layer picks the slot, sim_sound.c prints it and plays the file if there is one */
    sound_update(&s_snd, &s_sim.out, s_sim.car.now_ms);
}

/* one pass of the main loop; returns how long LVGL can wait, ms */
static uint32_t frame(void)
{
    static uint32_t last;
    while (s_key_r != s_key_w) {
        handle_key(s_keys[s_key_r % KEYQ], s_shift[s_key_r % KEYQ]);
        s_key_r++;
        set_title();
    }
    uint32_t now = SDL_GetTicks(), dt = now - last;
    last = now;
    if (dt > 200) dt = 200;
    if (s_mode == MODE_GALLERY) {
        /* a gallery frame is held still; only the blink clock runs */
        car_data_t fr = s_sim.car;
        if (!s_still) fr.now_ms += now % 1000u;
        dash_ui_update(&fr, &s_sim.out);
    } else {
        if (!s_paused) advance(dt * (uint32_t)s_speed);
        dash_ui_update(&s_sim.car, &s_sim.out);
    }
    return lv_timer_handler();
}

/* ------------------------------------------------------------------ entry points for the web page
 * (plain C, also compiled on the Mac; nothing here draws or decides anything) */

/* The same as pressing a key: k is the SDL keycode (ASCII for letters and digits). */
EMSCRIPTEN_KEEPALIVE void sim_key(int k, int shift) { push_key((SDL_Keycode)k, shift != 0); }

/* Gallery: jump straight to a state. */
EMSCRIPTEN_KEEPALIVE void sim_goto_state(int st)
{
    if (st < 0 || st >= WARN_STATE_COUNT) return;
    start_gallery(st);
    set_title();
}

EMSCRIPTEN_KEEPALIVE int sim_state_count(void) { return WARN_STATE_COUNT; }
EMSCRIPTEN_KEEPALIVE const char *sim_state_id(int st)
{
    return st >= 0 && st < WARN_STATE_COUNT ? warn_state_id((warn_state_t)st) : "";
}
EMSCRIPTEN_KEEPALIVE int sim_scenario_count(void) { return SCN_COUNT; }
EMSCRIPTEN_KEEPALIVE const char *sim_scenario_name(int sc)
{
    return sc >= 0 && sc < SCN_COUNT ? scenario_name((scenario_t)sc) : "";
}

EMSCRIPTEN_KEEPALIVE int sim_sound_count(void) { return SOUND_SLOT_COUNT; }
EMSCRIPTEN_KEEPALIVE int sim_sound_gain_pct(void) { return SOUND_MASTER_GAIN_PCT; }
EMSCRIPTEN_KEEPALIVE const char *sim_sound_name(int slot)
{
    const sound_slot_info_t *i = sound_slot_info((sound_slot_t)slot);
    return i ? i->name : "";
}

static int state_by_id(const char *id)
{
    for (int st = 0; st < WARN_STATE_COUNT; st++)
        if (strcmp(id, warn_state_id((warn_state_t)st)) == 0) return st;
    return -1;
}

/* What is on screen and why, as tab-separated "key\tvalue" lines for the page to print. */
EMSCRIPTEN_KEEPALIVE const char *sim_status(void)
{
    static char b[1024];
    const car_data_t *c = &s_sim.car;
    const warn_out_t *o = &s_sim.out;
    const warn_rule_info_t *r = warn_rule_info(o->top);
    int n = 0;
#define ADD(...) do { if (n < (int)sizeof b) n += snprintf(b + n, sizeof b - (size_t)n, __VA_ARGS__); } while (0)
    ADD("mode\t%s%s%s\n", s_mode == MODE_GALLERY ? "gallery" : s_mode == MODE_SCENARIO ? scenario_name(s_scn) : "manual",
        s_speed > 1 ? (s_speed == 4 ? ", time x4" : ", time x16") : "", s_paused ? ", PAUSED" : "");
    ADD("index\t%d\n", (int)o->top);
    ADD("state\t%s\n", warn_state_id(o->top));
    ADD("level\t%s\n", warn_level_name(o->level));
    if (r) {
        ADD("rule\t%s - priority %u, hold %.1f s, sound %s\n", r->name, (unsigned)r->priority, r->hold_ms / 1000.0,
            r->sound == WARN_SOUND_REPEAT ? "repeats" : r->sound == WARN_SOUND_ONCE ? "once" : "none");
    } else {
        ADD("rule\t%s\n", o->top == WARN_BOOT ? "none (start-up self-check)" : "none (no rule is active)");
    }
    ADD("active\t");
    int k = 0;
    for (int st = 0; st < WARN_STATE_COUNT; st++)
        if (warn_rule_info((warn_state_t)st) && warn_is_active(o, (warn_state_t)st))
            ADD("%s%s", k++ ? ", " : "", warn_state_id((warn_state_t)st));
    ADD("%s\n", k ? "" : "none");
    ADD("values\trpm %.0f, speed %.0f km/h, coolant %.0f C, battery %.1f V, intake %.0f C, trim %+.0f %%, link %s\n",
        (double)c->rpm, (double)c->speed_kmh, (double)c->coolant_c, (double)c->batt_v, (double)c->iat_c,
        (double)(c->stft_pct + c->ltft_pct), s_sim.link_alive ? "up" : "DOWN");
    ADD("codes\t%u stored, %u pending\n", (unsigned)c->dtc_count, (unsigned)c->pending_count);
#undef ADD
    return b;
}

#ifdef __EMSCRIPTEN__
static void web_frame(void) { frame(); }
#endif

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    lv_init();
    lv_tick_set_cb(SDL_GetTicks);
    s_disp = lv_sdl_window_create(UI_W, UI_H);
    SDL_AddEventWatch(key_watch, NULL);

    sound_init(&s_snd);
    dash_ui_init(lv_screen_active());

    s_help = lv_label_create(lv_layer_top());
    lv_label_set_text(s_help, HELP);
    lv_obj_set_style_bg_color(s_help, lv_color_hex(0x202020), 0);
    lv_obj_set_style_bg_opa(s_help, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(s_help, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_pad_all(s_help, 14, 0);
    lv_obj_center(s_help);
    lv_obj_set_hidden(s_help, true);

    int scn = -1, st = WARN_NORMAL;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] >= '1' && argv[i][0] <= '7' && !argv[i][1]) scn = argv[i][0] - '1';
        else if (strcmp(argv[i], "--still") == 0) s_still = true;
        else if (strcmp(argv[i], "--state") == 0 && i + 1 < argc) {
            st = state_by_id(argv[++i]);
            if (st < 0) { printf("unknown state %s\n", argv[i]); st = WARN_NORMAL; }
        }
    }
    dash_ui_set_still(s_still);
    if (scn >= 0) start_scenario((scenario_t)scn);
    else start_gallery(st);
    set_title();

#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(web_frame, 0, 1);      /* the browser calls web_frame once per display frame */
#else
    for (;;) {
        uint32_t wait = frame();
        SDL_Delay(wait < 5 ? 5 : wait > 20 ? 20 : wait);
    }
#endif
    return 0;
}
