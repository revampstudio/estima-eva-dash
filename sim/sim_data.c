/* sim_data.c - see sim_data.h */
#include "sim_data.h"

#include <math.h>
#include <string.h>

void sim_power_on(sim_t *s)
{
    memset(s, 0, sizeof *s);
    warn_init(&s->warn);
    s->car.supported = CAR_F_ALL;
    s->o2_switching = true;
}

void sim_healthy(sim_t *s)
{
    car_data_t *c = &s->car;
    c->link_stage = CAR_LINK_ECU;
    c->supported = CAR_F_ALL;
    c->valid = CAR_F_ALL;
    c->rpm = 2150; c->speed_kmh = 64; c->coolant_c = 92; c->batt_v = 14.1f;
    c->iat_c = 34; c->throttle_pct = 18; c->stft_pct = 2; c->ltft_pct = 3; c->o2_v = 0.2f;
    c->mil = false; c->dtc_count = 0; c->pending_count = 0; c->reconnect_try = 0;
    s->link_alive = true;
    s->o2_switching = true;
}

void sim_tick(sim_t *s, uint32_t ms)
{
    s->car.now_ms += ms;
    if (s->link_alive) s->car.last_rx_ms = s->car.now_ms;
    if (s->o2_switching) s->car.o2_v = ((s->car.now_ms / 500u) & 1u) ? 0.72f : 0.18f;
    warn_update(&s->warn, &s->car, &s->out);
    s->sound_once |= s->out.sound_once;
}

void sim_run(sim_t *s, uint32_t ms)
{
    while (ms >= SIM_TICK_MS) { sim_tick(s, SIM_TICK_MS); ms -= SIM_TICK_MS; }
    if (ms) sim_tick(s, ms);
}

void sim_run_until(sim_t *s, uint32_t now_ms)
{
    if (now_ms > s->car.now_ms) sim_run(s, now_ms - s->car.now_ms);
}

/* ------------------------------------------------------------------ gallery */

#define T(h, m, sec) ((uint32_t)(((h) * 3600u + (m) * 60u + (sec)) * 1000u))

static void set4(sim_t *s, float rpm, float speed, float coolant, float volt)
{
    s->car.rpm = rpm; s->car.speed_kmh = speed; s->car.coolant_c = coolant; s->car.batt_v = volt;
}

/* healthy warm cruise from power-on until `lead` ms before `at`, so a fault can be set up to
 * land exactly on the mock-up's clock reading */
static void cruise_until(sim_t *s, uint32_t at, uint32_t lead)
{
    sim_power_on(s);
    sim_healthy(s);
    sim_run_until(s, at - lead);
}

void sim_gallery(sim_t *s, warn_state_t st)
{
    car_data_t *c = &s->car;
    switch (st) {
        case WARN_BOOT:                 /* v2 screen 1: five of seven checks done at T+ 4 s */
            sim_power_on(s);
            s->link_alive = true;
            c->link_stage = CAR_LINK_ECU;
            c->valid = CAR_F_COOLANT | CAR_F_RPM;
            c->coolant_c = 21; c->rpm = 0;
            sim_run_until(s, T(0, 0, 4));
            break;

        case WARN_NORMAL:               /* v2 screen 2, first frame */
            cruise_until(s, T(0, 14, 32), 0);
            set4(s, 2204, 62, 91, 14.1f);
            sim_tick(s, 0);
            break;

        case WARN_COOLANT_CAUTION:      /* v2 screen 3 */
            cruise_until(s, T(0, 41, 7), 5000);
            set4(s, 2380, 71, 106, 14.0f);
            sim_run_until(s, T(0, 41, 7));
            break;

        case WARN_COOLANT_ALARM:        /* v2 screen 4 */
            cruise_until(s, T(0, 41, 30), 5000);
            set4(s, 2150, 64, 112, 13.9f);
            sim_run_until(s, T(0, 41, 30));
            break;

        case WARN_ENGINE_COLD:          /* v2 screen 5 */
            sim_power_on(s);
            sim_healthy(s);
            set4(s, 1480, 22, 48, 14.3f);
            sim_run_until(s, T(0, 1, 26));
            break;

        case WARN_LOW_BATTERY:          /* v2 screen 6 */
            sim_power_on(s);
            sim_healthy(s);
            set4(s, 0, 0, 41, 11.6f);
            sim_run_until(s, T(0, 0, 41));
            break;

        case WARN_CHARGING_FAULT:       /* v2 screen 7 */
            cruise_until(s, T(0, 14, 32), 8000);
            set4(s, 2150, 64, 92, 12.3f);
            sim_run_until(s, T(0, 14, 32));
            break;

        case WARN_OVER_VOLTAGE:         /* v2 screen 8 */
            cruise_until(s, T(0, 14, 32), 5000);
            set4(s, 2150, 64, 92, 15.4f);
            sim_run_until(s, T(0, 14, 32));
            break;

        case WARN_CHECK_ENGINE:         /* v2 screen 9 */
            cruise_until(s, T(0, 14, 32), 5000);
            c->mil = true; c->dtc_count = 2; c->dtc[0] = 0x0155; c->dtc[1] = 0x0171;
            sim_run_until(s, T(0, 14, 32));
            break;

        case WARN_OVER_REV:             /* v2 screen 10 */
            cruise_until(s, T(0, 22, 10), 3000);
            set4(s, 6240, 88, 94, 14.2f);
            sim_run_until(s, T(0, 22, 10));
            break;

        case WARN_LINK_LOST:            /* v2 screen 11: silent for 12 s, third reconnect try */
            cruise_until(s, T(0, 14, 32), 12000);
            s->link_alive = false;
            c->reconnect_try = 3;
            sim_run_until(s, T(0, 14, 32));
            break;

        case WARN_SENSOR_FAULT:         /* v2 screen 12: coolant value missing */
            cruise_until(s, T(0, 14, 32), 5000);
            c->valid &= (uint16_t)~CAR_F_COOLANT;
            sim_run_until(s, T(0, 14, 32));
            break;

        /* ---- states added after v2 ---- */
        case WARN_MISFIRE:
            cruise_until(s, T(0, 27, 45), 3000);
            set4(s, 1850, 48, 93, 14.0f);
            c->pending_count = 1; c->pending[0] = 0x0302;
            sim_run_until(s, T(0, 27, 45));
            break;

        case WARN_COLD_OVER_REV:
            sim_power_on(s);
            sim_healthy(s);
            set4(s, 1600, 30, 44, 14.3f);
            sim_run_until(s, T(0, 2, 2));
            set4(s, 3420, 46, 44, 14.3f);
            sim_run_until(s, T(0, 2, 5));
            break;

        case WARN_IAT_HIGH:
            cruise_until(s, T(0, 52, 18), 10000);
            set4(s, 780, 8, 97, 13.9f);
            c->iat_c = 74;
            sim_run_until(s, T(0, 52, 18));
            break;

        case WARN_TPS_FAULT:
            cruise_until(s, T(0, 14, 32), 5000);
            c->valid &= (uint16_t)~CAR_F_THROTTLE;
            sim_run_until(s, T(0, 14, 32));
            break;

        case WARN_O2_SENSOR_FAULT:
            cruise_until(s, T(0, 18, 20), 100000);
            s->o2_switching = false;
            c->o2_v = 0.02f;
            sim_run_until(s, T(0, 18, 20));
            break;

        case WARN_FUEL_TRIM_LEAN:
            cruise_until(s, T(0, 14, 32), 15000);
            c->stft_pct = 8; c->ltft_pct = 19;
            sim_run_until(s, T(0, 14, 32));
            break;

        case WARN_FUEL_TRIM_RICH:
            cruise_until(s, T(0, 14, 32), 15000);
            c->stft_pct = -9; c->ltft_pct = -18;
            sim_run_until(s, T(0, 14, 32));
            break;

        case WARN_SPEED_LIMIT:
            cruise_until(s, T(0, 36, 12), 3000);
            set4(s, 2920, 108, 93, 14.2f);
            sim_run_until(s, T(0, 36, 12));
            break;

        case WARN_PENDING_CODES:
            cruise_until(s, T(0, 14, 32), 3000);
            c->pending_count = 1; c->pending[0] = 0x0171;
            sim_run_until(s, T(0, 14, 32));
            break;

        case WARN_LONG_IDLE:
            cruise_until(s, T(0, 21, 0), 0);
            set4(s, 720, 0, 93, 13.9f);
            sim_run_until(s, T(0, 31, 25));
            break;

        default:
            sim_power_on(s);
            break;
    }
}

/* ------------------------------------------------------------------ scenarios */

static const char *const s_scn_name[SCN_COUNT] = {
    "cold start", "normal drive", "overheat climb and recovery", "alternator failure",
    "link loss and reconnect", "several faults at once" };
static const uint32_t s_scn_len[SCN_COUNT] = { 70000, 60000, 100000, 80000, 45000, 100000 };

#define END WARN_STATE_COUNT
static const warn_state_t s_exp_cold[]  = { WARN_BOOT, WARN_NORMAL, WARN_ENGINE_COLD, WARN_NORMAL, END };
static const warn_state_t s_exp_drive[] = { WARN_BOOT, WARN_NORMAL, END };
static const warn_state_t s_exp_heat[]  = { WARN_BOOT, WARN_NORMAL, WARN_COOLANT_CAUTION, WARN_COOLANT_ALARM,
                                            WARN_COOLANT_CAUTION, WARN_NORMAL, END };
static const warn_state_t s_exp_alt[]   = { WARN_BOOT, WARN_NORMAL, WARN_CHARGING_FAULT, WARN_LOW_BATTERY, END };
static const warn_state_t s_exp_link[]  = { WARN_BOOT, WARN_NORMAL, WARN_LINK_LOST, WARN_NORMAL, END };
static const warn_state_t s_exp_multi[] = { WARN_BOOT, WARN_NORMAL, WARN_MISFIRE, WARN_CHECK_ENGINE, WARN_OVER_VOLTAGE,
                                            WARN_LINK_LOST, WARN_OVER_VOLTAGE, WARN_CHECK_ENGINE, WARN_SENSOR_FAULT,
                                            WARN_NORMAL, END };
static const warn_state_t *const s_scn_exp[SCN_COUNT] = {
    s_exp_cold, s_exp_drive, s_exp_heat, s_exp_alt, s_exp_link, s_exp_multi };

const char *scenario_name(scenario_t sc) { return s_scn_name[sc]; }
uint32_t scenario_length_ms(scenario_t sc) { return s_scn_len[sc]; }
const warn_state_t *scenario_expected(scenario_t sc) { return s_scn_exp[sc]; }

/* linear ramp of a value between two times */
static float ramp(float t, float t0, float t1, float v0, float v1)
{
    if (t <= t0) return v0;
    if (t >= t1) return v1;
    return v0 + (v1 - v0) * (t - t0) / (t1 - t0);
}

/* a gentle made-up drive: speed wanders 40..80 km/h, revs follow */
static void drive(car_data_t *c, float t)
{
    c->speed_kmh = 62.0f + 13.0f * sinf(t / 7.0f) + 4.0f * sinf(t / 2.3f);
    c->rpm = 1150.0f + c->speed_kmh * 17.0f + 140.0f * sinf(t / 1.3f);
    c->throttle_pct = 16.0f + 6.0f * (1.0f + sinf(t / 3.1f));
}

void scenario_apply(scenario_t sc, uint32_t t_ms, sim_t *s)
{
    car_data_t *c = &s->car;
    const car_data_t held = *c;
    float t = t_ms / 1000.0f;

    /* every scenario starts with a quick link-up; the boot screen ticks its checks off from this */
    c->supported = CAR_F_ALL;
    c->link_stage = t < 0.5f ? CAR_LINK_DOWN : t < 1.5f ? CAR_LINK_ADAPTER : t < 2.2f ? CAR_LINK_BUS : CAR_LINK_ECU;
    c->valid = 0;
    if (t >= 2.6f) c->valid |= CAR_F_COOLANT | CAR_F_IAT;
    if (t >= 3.0f) c->valid |= CAR_F_RPM | CAR_F_THROTTLE;
    if (t >= 3.4f) c->valid |= CAR_F_SPEED | CAR_F_STFT | CAR_F_LTFT | CAR_F_O2;
    if (t >= 3.8f) c->valid |= CAR_F_BATT;
    s->link_alive = t >= 0.5f;
    s->o2_switching = true;
    c->reconnect_try = 0;
    c->iat_c = 34; c->stft_pct = 2; c->ltft_pct = 3; c->throttle_pct = 18;
    c->coolant_c = 91.0f + 2.0f * sinf(t / 11.0f);
    c->batt_v = 14.1f + 0.1f * sinf(t / 5.0f);
    c->mil = false; c->dtc_count = 0; c->pending_count = 0;
    drive(c, t);

    switch (sc) {
        case SCN_COLD_START:            /* key on, engine off until 8 s, then a cold engine warming up */
            c->coolant_c = ramp(t, 8, 60, 18, 70);
            if (t < 8) { c->rpm = 0; c->speed_kmh = 0; c->batt_v = 12.4f; }
            else       { c->rpm = ramp(t, 8, 60, 1500, 800); c->speed_kmh = t < 20 ? 0 : ramp(t, 20, 40, 0, 40); c->batt_v = 14.3f; }
            c->iat_c = 16;
            break;

        case SCN_NORMAL_DRIVE:
            break;

        case SCN_OVERHEAT:              /* long climb: 92 -> 113 C, ease off, back down to 95 C */
            c->coolant_c = t < 50 ? ramp(t, 10, 45, 92, 113) : ramp(t, 55, 90, 113, 95);
            if (t > 10 && t < 50) { c->rpm = 3400 + 120 * sinf(t); c->speed_kmh = 58; c->throttle_pct = 62; }
            break;

        case SCN_ALTERNATOR:            /* belt goes at 12 s; battery drains; engine dies at 55 s */
            if (t >= 12) c->batt_v = ramp(t, 12, 55, 12.6f, 11.9f);
            if (t >= 55) { c->rpm = 0; c->speed_kmh = ramp(t, 55, 62, 40, 0); c->batt_v = 11.5f; }
            break;

        case SCN_LINK_LOSS:             /* adapter silent from 15 s to 30 s */
            if (t >= 15 && t < 30) {
                s->link_alive = false;
                c->reconnect_try = (uint8_t)(1 + (t - 15) / 4);
            }
            break;

        case SCN_MULTI_FAULT:
            if (t >= 8 && t < 80)  { c->mil = true; c->dtc_count = 1; c->dtc[0] = 0x0171; }
            if (t >= 8 && t < 30)  { c->pending_count = 1; c->pending[0] = 0x0302; }
            if (t >= 20 && t < 90) c->valid &= (uint16_t)~CAR_F_COOLANT;
            if (t >= 40 && t < 70) c->batt_v = 15.6f;
            if (t >= 50 && t < 60) { s->link_alive = false; c->reconnect_try = (uint8_t)(1 + (t - 50) / 4); }
            break;

        default:
            break;
    }

    /* a silent adapter delivers nothing: the struct keeps the last values it was given */
    if (!s->link_alive && t >= 4.0f) {
        uint8_t tries = c->reconnect_try;
        *c = held;
        c->reconnect_try = tries;
    }
}
