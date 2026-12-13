/* main.c - firmware for the "Eva" dashboard on the GUITION ESP32-8048S050.
 * NOT TESTED ON HARDWARE (7 Dec 2026): it compiles, and the logic it runs is the simulator's,
 * but no board has run it yet.
 *
 * The dashboard itself is not here. This file only does what sim/main_sdl.c does on the Mac:
 * once dash_ui_init(), then every tick warn_update(), sound_update() and dash_ui_update().
 *
 * Where the numbers come from (board_config.h, DASH_MODE):
 *   demo   sim/sim_data.c, the simulator's made-up scenarios, the 79 s demo drive first;
 *   car    car_link.c, the WiFi ELM327 adapter.
 *   AUTO (the default) starts on the self-check screen, looks for the adapter's WiFi name for a
 *   couple of seconds, and carries on as car or demo. A running demo gives way to the car link
 *   as soon as the adapter's WiFi appears.
 *
 * BOOT button:  short press  show the fault-code page again (warn_show_codes)
 *               long press   demo only: next scenario
 */
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include "board_config.h"
#include "platform.h"
#include "dash_fonts.h"
#include "dash_ui.h"
#include "sim_data.h"
#include "sound.h"

static const char *TAG = "dash";

typedef enum { RUN_WAIT, RUN_DEMO, RUN_CAR } run_t;

static sim_t s_sim;                     /* warn context, car data and warn output in one (sim_data.h) */
static sound_ctx_t s_snd;
static volatile run_t s_run;
static scenario_t s_scn = DEMO_SCENARIO_DEFAULT;
static uint32_t s_scn_t;                /* demo: scenario clock, ms */
static uint32_t s_last_ms;
static uint32_t s_epoch_ms;
static lv_obj_t *s_badge;
static volatile warn_state_t s_top_for_log;

/* ------------------------------------------------------------------ the dashboard's clock */

static uint32_t raw_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
uint32_t dash_now_ms(void) { return raw_ms() - s_epoch_ms; }
void dash_clock_reset(void) { s_epoch_ms = raw_ms(); }

/* ------------------------------------------------------------------ modes */

/* the dashboard's own power-on: clock 0, self-check screen, boot sound */
static void power_on(run_t run)
{
    if (s_snd.loop != SOUND_NONE) sound_loop(SOUND_NONE);
    sim_power_on(&s_sim);
    sound_init(&s_snd);
    dash_clock_reset();
    s_last_ms = 0;
    s_scn_t = 0;
    s_run = run;
}

static void show_badge(bool on)
{
    if (!s_badge) return;
    lv_obj_set_hidden(s_badge, !on);
}

/* ------------------------------------------------------------------ BOOT button */

static void button_short(void)
{
    ESP_LOGI(TAG, "button: show the fault-code page (%u stored)", (unsigned)s_sim.car.dtc_count);
    warn_show_codes(&s_sim.warn);
}

static void button_long(void)
{
    if (s_run != RUN_DEMO) { ESP_LOGI(TAG, "button: long press does nothing outside the demo"); return; }
    s_scn = (scenario_t)((s_scn + 1) % SCN_COUNT);
    ESP_LOGI(TAG, "button: demo scenario %d, %s (%u s)", (int)s_scn + 1, scenario_name(s_scn),
             (unsigned)(scenario_length_ms(s_scn) / 1000u));
    power_on(RUN_DEMO);
}

static void button_poll(uint32_t raw_now)
{
    static bool down, long_done, seen_up;
    static uint8_t agree;
    static uint32_t since;
    bool p = audio_button_pressed();
    /* a pin that has read "pressed" ever since power-on is not a finger: ignore it until it lets go */
    if (!p) seen_up = true;
    if (!seen_up) p = false;
    if (p == down) { agree = 0; }
    else if (++agree >= 2) {            /* two readings in a row, 20 ms apart: a real change */
        agree = 0;
        down = p;
        if (down) { since = raw_now; long_done = false; }
        else if (!long_done) button_short();
    }
    if (down && !long_done && (uint32_t)(raw_now - since) >= BUTTON_LONG_MS) {
        long_done = true;
        button_long();
    }
}

/* ------------------------------------------------------------------ trip log */

/* Car mode, once a second: what was read and which warnings are on, to the trip log (trip_log.c).
 * Time is seconds since the board powered on. Nothing is logged until the ECU has answered once,
 * so power-ups without the car do not start a session. */
static void log_second(void)
{
    static uint32_t last = UINT32_MAX;
    static bool seen_car;
    static tlog_snap_t snap;
    const uint32_t sec = raw_ms() / 1000u;
    if (sec == last) return;
    last = sec;
    snap.link_ok = s_sim.car.link_stage == CAR_LINK_ECU && !warn_is_active(&s_sim.out, WARN_LINK_LOST);
    if (snap.link_ok) seen_car = true;
    if (!seen_car) return;
    snap.t = sec;
    snap.warn_active = s_sim.out.active;
    snap.car = s_sim.car;
    trip_log_second(&snap);
}

/* ------------------------------------------------------------------ the tick (LVGL task, every 20 ms) */

static void tick(lv_timer_t *t)
{
    (void)t;
    button_poll(raw_ms());

    const uint32_t now = dash_now_ms();
    uint32_t dt = now - s_last_ms;
    s_last_ms = now;
    if (dt > 200) dt = 200;
    const car_link_presence_t adapter = car_link_presence();

    if (s_run == RUN_WAIT) {
        if (!DEMO_WITHOUT_ADAPTER) {
            /* dark and silent until the adapter's WiFi is seen; then the dashboard's own power-on */
            if (adapter != CAR_LINK_PRESENT) return;
            ESP_LOGI(TAG, "the adapter's WiFi has appeared: screen on, car link");
            power_on(RUN_CAR);
            display_backlight(true);
            return;
        }
        /* the self-check screen is up with no link yet; the first look for the adapter decides */
        if (adapter == CAR_LINK_PRESENT) s_run = RUN_CAR;
        else if (adapter != CAR_LINK_SEARCHING || now >= 6000u) {
            s_run = RUN_DEMO;
            s_scn_t = s_sim.car.now_ms;         /* the demo carries on from the same self-check */
            ESP_LOGI(TAG, "demo: %s (%u s, repeats)", scenario_name(s_scn), (unsigned)(scenario_length_ms(s_scn) / 1000u));
        }
    } else if (s_run == RUN_DEMO && DASH_MODE == DASH_MODE_AUTO && adapter == CAR_LINK_PRESENT) {
        ESP_LOGI(TAG, "the adapter's WiFi has appeared: leaving the demo for the car link");
        power_on(RUN_CAR);
    }

    switch (s_run) {
        case RUN_WAIT:
            sim_tick(&s_sim, dt);
            break;
        case RUN_DEMO:
            s_scn_t += dt;
            if (s_scn_t >= scenario_length_ms(s_scn)) { power_on(RUN_DEMO); dt = 0; }      /* again from the top */
            scenario_apply(s_scn, s_scn_t, &s_sim);
            sim_tick(&s_sim, dt);
            break;
        case RUN_CAR:
            car_link_snapshot(&s_sim.car);
            s_sim.car.now_ms = now;
            warn_update(&s_sim.warn, &s_sim.car, &s_sim.out);
            log_second();
            break;
    }

    sound_update(&s_snd, &s_sim.out, s_sim.car.now_ms);
    dash_ui_update(&s_sim.car, &s_sim.out);
    show_badge(DEMO_BADGE && s_run == RUN_DEMO);
    s_top_for_log = s_sim.out.top;
}

/* ------------------------------------------------------------------ start-up */

void app_main(void)
{
    audio_quiet_early();        /* before anything else: the amplifier's inputs at rest (audio.c) */
    ESP_LOGI(TAG, "Estima Eva dashboard, board firmware (untested on hardware). Mode: %s",
             DASH_MODE == DASH_MODE_DEMO ? "demo only" : DASH_MODE == DASH_MODE_CAR ? "car only" : "auto");

    esp_err_t err = nvs_flash_init();           /* WiFi keeps its radio calibration there */
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "NVS: %s", esp_err_to_name(err));

    if (audio_init() != ESP_OK) ESP_LOGW(TAG, "no sound: the audio output did not start");
    trip_log_start();

    if (!display_init()) {
        ESP_LOGE(TAG, "no display: stopping here. The log above says why.");
        return;
    }

    sim_power_on(&s_sim);
    sound_init(&s_snd);
    dash_clock_reset();

    if (DASH_MODE == DASH_MODE_DEMO) {
        s_run = RUN_DEMO;
    } else if (car_link_start() == ESP_OK) {
        s_run = DASH_MODE == DASH_MODE_CAR ? RUN_CAR : RUN_WAIT;
    } else {
        ESP_LOGE(TAG, "the car link did not start: demo");
        s_run = RUN_DEMO;
    }

    lvgl_port_lock(0);
    dash_ui_init(lv_screen_active());
    if (DEMO_BADGE) {
        s_badge = lv_label_create(lv_layer_top());
        lv_label_set_text(s_badge, "DEMO DATA");
        lv_obj_set_style_text_font(s_badge, &font_bc600_14, 0);
        lv_obj_set_style_text_color(s_badge, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_color(s_badge, lv_color_hex(0xFF8800), 0);
        lv_obj_set_style_bg_opa(s_badge, LV_OPA_COVER, 0);
        lv_obj_set_style_pad_hor(s_badge, 6, 0);
        lv_obj_set_style_pad_ver(s_badge, 1, 0);
        lv_obj_align(s_badge, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_set_hidden(s_badge, true);
    }
    lv_timer_create(tick, 20, NULL);
    lvgl_port_unlock();
    if (s_run == RUN_WAIT && !DEMO_WITHOUT_ADAPTER) display_backlight(false);

    /* a line every 10 s for whoever is watching the serial port */
    uint32_t frames = display_frames();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        const uint32_t f = display_frames();
        ESP_LOGI(TAG, "%s, screen %s, %.1f frames/s drawn, free RAM %u kB internal / %u kB PSRAM",
                 s_run == RUN_DEMO ? "demo" : s_run == RUN_CAR ? "car" : "waiting for the adapter",
                 warn_state_id(s_top_for_log), (double)(f - frames) / 10.0,
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
        frames = f;
    }
}
