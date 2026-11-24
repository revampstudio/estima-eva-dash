/* main_sdl.c - Mac simulator. The thin platform layer: an 800x480 window from LVGL's official
 * SDL driver, the keyboard, and a clock. Everything on screen comes from firmware/ui and
 * firmware/logic, the same code the ESP32 will run.
 *
 * Keys are listed in README.md and on screen (press H).
 */
#include <stdio.h>
#include <string.h>

#include <SDL2/SDL.h>
#include "lvgl.h"
#include "../firmware/ui/dash_ui.h"
#include "sim_data.h"

typedef enum { MODE_GALLERY, MODE_SCENARIO, MODE_MANUAL } sim_mode_t;

static sim_t s_sim;
static sim_mode_t s_mode = MODE_GALLERY;
static int s_gallery = WARN_NORMAL;
static scenario_t s_scn;
static uint32_t s_scn_t;            /* scenario clock, ms */
static int s_speed = 1;             /* time multiplier */
static bool s_paused;
static lv_display_t *s_disp;
static lv_obj_t *s_help;

/* ------------------------------------------------------------------ keyboard (SDL event watch) */

#define KEYQ 32
static SDL_Keycode s_keys[KEYQ];
static bool s_shift[KEYQ];
static int s_key_w, s_key_r;

static int key_watch(void *user, SDL_Event *ev)
{
    (void)user;
    if (ev->type == SDL_KEYDOWN) {
        s_keys[s_key_w % KEYQ] = ev->key.keysym.sym;
        s_shift[s_key_w % KEYQ] = (ev->key.keysym.mod & KMOD_SHIFT) != 0;
        s_key_w++;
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
    s_sim.sound_once = 0;
    printf("gallery: %s\n", warn_state_id((warn_state_t)s_gallery));
}

static void start_scenario(scenario_t sc)
{
    s_mode = MODE_SCENARIO;
    s_scn = sc;
    s_scn_t = 0;
    sim_power_on(&s_sim);
    printf("scenario %d: %s (%u s)\n", (int)sc + 1, scenario_name(sc), (unsigned)(scenario_length_ms(sc) / 1000u));
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static void handle_key(SDL_Keycode k, bool shift)
{
    car_data_t *c = &s_sim.car;
    float m = shift ? 10.0f : 1.0f;
    switch (k) {
        case SDLK_ESCAPE: lv_sdl_quit(); exit(0);
        case SDLK_RIGHT: start_gallery(s_mode == MODE_GALLERY ? s_gallery + 1 : s_gallery); break;
        case SDLK_LEFT:  start_gallery(s_mode == MODE_GALLERY ? s_gallery - 1 : s_gallery); break;
        case SDLK_1: case SDLK_2: case SDLK_3: case SDLK_4: case SDLK_5: case SDLK_6:
            start_scenario((scenario_t)(k - SDLK_1)); break;
        case SDLK_0: sim_healthy(&s_sim); c->last_rx_ms = c->now_ms; s_mode = MODE_MANUAL; break;
        case SDLK_b: sim_power_on(&s_sim); sim_healthy(&s_sim); s_mode = MODE_MANUAL; break;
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
    static warn_state_t last_loop = WARN_NORMAL;
    if (s_mode == MODE_SCENARIO) {
        s_scn_t += dt;
        if (s_scn_t >= scenario_length_ms(s_scn)) { start_scenario(s_scn); return; }   /* loop */
        scenario_apply(s_scn, s_scn_t, &s_sim);
    } else if (!s_sim.link_alive && s_mode == MODE_MANUAL) {
        s_sim.car.reconnect_try = (uint8_t)(1 + s_sim.out.link_lost_ms / 4000u);
    }
    sim_tick(&s_sim, dt);

    /* the simulator has no audio: say on the terminal what the device would play */
    if (s_sim.out.top != last_top) {
        printf("[%7.1f s] screen: %s\n", s_sim.car.now_ms / 1000.0, warn_state_id(s_sim.out.top));
        last_top = s_sim.out.top;
        set_title();
    }
    for (int st = 0; st < WARN_STATE_COUNT; st++) {
        if (s_sim.sound_once & (1u << st))
            printf("[%7.1f s] SOUND once: %s (%s)\n", s_sim.car.now_ms / 1000.0, warn_state_id((warn_state_t)st),
                   warn_level_name(warn_rule_info((warn_state_t)st)->level));
    }
    s_sim.sound_once = 0;
    if (s_sim.out.sound_loop != last_loop) {
        if (s_sim.out.sound_loop != WARN_NORMAL) printf("[%7.1f s] SOUND repeat start: %s\n", s_sim.car.now_ms / 1000.0, warn_state_id(s_sim.out.sound_loop));
        else printf("[%7.1f s] SOUND repeat stop\n", s_sim.car.now_ms / 1000.0);
        last_loop = s_sim.out.sound_loop;
    }
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    lv_init();
    lv_tick_set_cb(SDL_GetTicks);
    s_disp = lv_sdl_window_create(800, 480);
    SDL_AddEventWatch(key_watch, NULL);

    dash_ui_init(lv_screen_active());

    s_help = lv_label_create(lv_layer_top());
    lv_label_set_text(s_help, HELP);
    lv_obj_set_style_bg_color(s_help, lv_color_hex(0x202020), 0);
    lv_obj_set_style_bg_opa(s_help, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(s_help, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_pad_all(s_help, 14, 0);
    lv_obj_center(s_help);
    lv_obj_set_hidden(s_help, true);

    if (argc > 1 && argv[1][0] >= '1' && argv[1][0] <= '6') start_scenario((scenario_t)(argv[1][0] - '1'));
    else start_gallery(WARN_NORMAL);
    set_title();

    uint32_t last = SDL_GetTicks();
    for (;;) {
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
            car_data_t frame = s_sim.car;
            frame.now_ms += now % 1000u;
            dash_ui_update(&frame, &s_sim.out);
        } else {
            if (!s_paused) advance(dt * (uint32_t)s_speed);
            dash_ui_update(&s_sim.car, &s_sim.out);
        }
        uint32_t wait = lv_timer_handler();
        SDL_Delay(wait < 5 ? 5 : wait > 20 ? 20 : wait);
    }
    return 0;
}
