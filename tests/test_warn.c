/* test_warn.c - unit tests of the warning state machine (firmware/logic/warn.c).
 * No LVGL, no SDL.  Run:  ./run-tests.sh
 */
#include <stdio.h>
#include <string.h>

#include "../sim/sim_data.h"
#include "sound.h"
#include "dtc.h"

static int s_checks, s_fails, s_tests;
static const char *s_test = "";

#define CHECK(cond) do { \
        s_checks++; \
        if (!(cond)) { s_fails++; printf("  FAIL %s (%s:%d): %s\n", s_test, __FILE__, __LINE__, #cond); } \
    } while (0)
#define TOP(sim, st) do { \
        s_checks++; \
        if ((sim).out.top != (st)) { s_fails++; printf("  FAIL %s (%s:%d): top is %s, expected %s\n", s_test, __FILE__, \
                                             __LINE__, warn_state_id((sim).out.top), warn_state_id(st)); } \
    } while (0)
#define TEST(name) do { s_test = name; s_tests++; } while (0)

/* Hold times count from the tick that first sees the condition, so let the machine see the
 * new values (a zero-length tick) before running the clock. */
#define RUN(sim, ms) do { sim_tick(&(sim), 0); sim_run(&(sim), (ms)); } while (0)

#define ON(sim, st) warn_is_active(&(sim).out, (st))

/* booted, link up, warm cruise, nothing wrong */
static void fresh(sim_t *s)
{
    sim_power_on(s);
    sim_healthy(s);
    sim_run(s, 10000);
}

/* ------------------------------------------------------------------ 1. every state reachable */

static void test_reachable(void)
{
    static sim_t s;
    TEST("every state reachable");
    for (int st = 0; st < WARN_STATE_COUNT; st++) {
        sim_gallery(&s, (warn_state_t)st);
        TOP(s, (warn_state_t)st);
        CHECK(ON(s, (warn_state_t)st));
    }
    fresh(&s);
    TOP(s, WARN_NORMAL);
    CHECK(s.out.active == (1u << WARN_NORMAL));
}

/* ------------------------------------------------------------------ 2. thresholds, hysteresis, hold */

static void test_coolant(void)
{
    static sim_t s;
    TEST("coolant caution: on 105, off below 102, 2 s hold");
    fresh(&s);
    s.car.coolant_c = 104.9f; RUN(s, 5000); TOP(s, WARN_NORMAL);
    s.car.coolant_c = 105.0f; RUN(s, 1900); TOP(s, WARN_NORMAL);
    RUN(s, 100); TOP(s, WARN_COOLANT_CAUTION);
    s.car.coolant_c = 102.0f; RUN(s, 5000); TOP(s, WARN_COOLANT_CAUTION);     /* hysteresis band */
    s.car.coolant_c = 101.9f; RUN(s, 100); TOP(s, WARN_NORMAL);

    TEST("coolant alarm: on 110, off below 107, falls back to caution");
    fresh(&s);
    s.car.coolant_c = 109.9f; RUN(s, 5000); TOP(s, WARN_COOLANT_CAUTION);
    s.car.coolant_c = 110.0f; RUN(s, 1900); TOP(s, WARN_COOLANT_CAUTION);
    RUN(s, 100); TOP(s, WARN_COOLANT_ALARM);
    CHECK(s.out.level == WARN_LEVEL_ALARM);
    s.car.coolant_c = 107.0f; RUN(s, 5000); TOP(s, WARN_COOLANT_ALARM);
    s.car.coolant_c = 106.9f; RUN(s, 100); TOP(s, WARN_COOLANT_CAUTION);
    s.car.coolant_c = 101.0f; RUN(s, 100); TOP(s, WARN_NORMAL);

    TEST("hold time restarts if the condition drops out");
    fresh(&s);
    s.car.coolant_c = 111; RUN(s, 1500);
    s.car.coolant_c = 100; RUN(s, 100);
    s.car.coolant_c = 111; RUN(s, 1500);
    CHECK(!ON(s, WARN_COOLANT_ALARM));
    RUN(s, 600); TOP(s, WARN_COOLANT_ALARM);
}

static void test_alarm_screen(void)
{
    static sim_t s;
    TEST("caution flashes for 3500 ms, without changing severity or looping sound");
    fresh(&s);
    CHECK(!s.out.alarm_screen);
    s.car.coolant_c = 105; RUN(s, 2000);
    CHECK(s.out.alarm_screen && s.out.level == WARN_LEVEL_CAUTION && s.out.sound_loop == WARN_NORMAL);
    RUN(s, 3499); CHECK(s.out.alarm_screen);
    RUN(s, 1); TOP(s, WARN_COOLANT_CAUTION); CHECK(!s.out.alarm_screen);
    s.car.rpm = 6100; RUN(s, 9000);
    TOP(s, WARN_OVER_REV); CHECK(s.out.alarm_screen && s.out.sound_loop == WARN_OVER_REV);
    s.car.rpm = 2100; RUN(s, 100);
    TOP(s, WARN_COOLANT_CAUTION); CHECK(!s.out.alarm_screen && s.out.sound_loop == WARN_NORMAL);
    s.car.coolant_c = 100; RUN(s, 100);
    s.car.coolant_c = 105; RUN(s, 2000); CHECK(s.out.alarm_screen);
    s.car.coolant_c = 100; RUN(s, 1); CHECK(!s.out.alarm_screen);

    TEST("alarm persists and interrupted caution gets its remaining visible time");
    fresh(&s);
    s.car.coolant_c = 110; RUN(s, 10000);
    TOP(s, WARN_COOLANT_ALARM); CHECK(s.out.alarm_screen);
    s.car.coolant_c = 106; RUN(s, 1000); CHECK(s.out.alarm_screen);
    s.car.batt_v = 16; RUN(s, 8000);
    TOP(s, WARN_OVER_VOLTAGE); CHECK(s.out.alarm_screen && s.out.sound_loop == WARN_NORMAL);
    s.car.batt_v = 14; RUN(s, 499); CHECK(s.out.alarm_screen);
    RUN(s, 1); CHECK(!s.out.alarm_screen);

    TEST("new fault code flashes, saved code review does not");
    fresh(&s);
    s.car.dtc[0] = 0x0420; s.car.dtc_count = 1; RUN(s, 0); CHECK(s.out.alarm_screen);
    RUN(s, 3500); TOP(s, WARN_CHECK_ENGINE); CHECK(!s.out.alarm_screen);
    s.car.dtc[1] = 0x0123; s.car.dtc_count = 2; RUN(s, 1); CHECK(s.out.alarm_screen);
    RUN(s, 10000); CHECK(!s.out.alarm_screen);
    warn_show_codes(&s.warn); RUN(s, 1); TOP(s, WARN_CHECK_ENGINE); CHECK(!s.out.alarm_screen);
}

static void test_voltage(void)
{
    static sim_t s;
    TEST("over-voltage: above 15.0, clears at 14.8");
    fresh(&s);
    s.car.batt_v = 15.0f; RUN(s, 5000); TOP(s, WARN_NORMAL);
    s.car.batt_v = 15.1f; RUN(s, 1900); TOP(s, WARN_NORMAL);
    RUN(s, 100); TOP(s, WARN_OVER_VOLTAGE);
    s.car.batt_v = 14.9f; RUN(s, 5000); TOP(s, WARN_OVER_VOLTAGE);
    s.car.batt_v = 14.8f; RUN(s, 100); TOP(s, WARN_NORMAL);

    TEST("charging fault: running and under 12.6 V for 60 s in a row, clears at 12.6 V");
    fresh(&s);
    s.car.batt_v = 12.6f; RUN(s, 120000); TOP(s, WARN_NORMAL);
    s.car.batt_v = 12.5f; RUN(s, 59900); TOP(s, WARN_NORMAL);
    RUN(s, 100); TOP(s, WARN_CHARGING_FAULT);
    s.car.batt_v = 12.6f; RUN(s, 100); TOP(s, WARN_NORMAL);
    s.car.rpm = 500; s.car.speed_kmh = 0; s.car.batt_v = 12.0f; RUN(s, 120000);
    CHECK(!ON(s, WARN_CHARGING_FAULT));                                              /* needs rpm ABOVE 500 */

    TEST("charging fault: the owner's idle with the air conditioning on (12.7 to 12.8 V, dips) never warns");
    fresh(&s);
    s.car.rpm = 720; s.car.speed_kmh = 0;
    for (int i = 0; i < 600; i++) {                     /* 10 min: 12.7 / 12.8 V, a 12.5 V dip every 50 s */
        s.car.batt_v = (i % 50) < 20 ? 12.5f : (i % 3) ? 12.7f : 12.8f;
        sim_run(&s, 1000);
        CHECK(!ON(s, WARN_CHARGING_FAULT));
    }
    s.car.batt_v = 13.1f; RUN(s, 600000); CHECK(!ON(s, WARN_CHARGING_FAULT));      /* the old nag: 13.1 V */

    TEST("charging fault: a dead alternator (12.4 V falling) is caught after 60 s");
    fresh(&s);
    for (int i = 0; i < 59; i++) { s.car.batt_v = 12.4f - 0.002f * (float)i; sim_run(&s, 1000); }
    CHECK(!ON(s, WARN_CHARGING_FAULT));
    sim_run(&s, 1100); TOP(s, WARN_CHARGING_FAULT);
    s.car.batt_v = 12.5f; s.car.valid &= (uint16_t)~CAR_F_BATT; sim_run(&s, 500);      /* brief drop-out: holds */
    TOP(s, WARN_CHARGING_FAULT);

    TEST("low battery: engine off and under 11.8 V for 2 s, clears at 12.0 V or on start");
    fresh(&s);
    s.car.rpm = 0; s.car.speed_kmh = 0; s.car.batt_v = 11.8f; RUN(s, 5000); TOP(s, WARN_ENGINE_NOT_STARTED);
    s.car.batt_v = 11.7f; RUN(s, 1900); TOP(s, WARN_ENGINE_NOT_STARTED);
    RUN(s, 100); TOP(s, WARN_LOW_BATTERY);
    CHECK(s.out.level == WARN_LEVEL_CAUTION && ON(s, WARN_ENGINE_NOT_STARTED));     /* the notice waits underneath */
    s.car.batt_v = 11.9f; RUN(s, 5000); TOP(s, WARN_LOW_BATTERY);
    s.car.batt_v = 12.0f; RUN(s, 100); TOP(s, WARN_ENGINE_NOT_STARTED);
    s.car.batt_v = 11.5f; RUN(s, 2500); TOP(s, WARN_LOW_BATTERY);
    s.car.rpm = 900; s.car.batt_v = 13.9f; RUN(s, 100); TOP(s, WARN_NORMAL);

    TEST("charging fault hands over to low battery when the engine stops");
    fresh(&s);
    s.car.batt_v = 11.6f; RUN(s, WARN_CHARGE_HOLD_MS + 1000u); TOP(s, WARN_CHARGING_FAULT);
    s.car.rpm = 0; s.car.speed_kmh = 0;
    RUN(s, 1000); TOP(s, WARN_CHARGING_FAULT);                                  /* no "all normal" gap */
    RUN(s, 1500); TOP(s, WARN_LOW_BATTERY);
    CHECK(!ON(s, WARN_CHARGING_FAULT));
}

static void test_revs(void)
{
    static sim_t s;
    TEST("over-rev: above 6000 at once, clears below 5800");
    fresh(&s);
    s.car.rpm = 6000; RUN(s, 3000); TOP(s, WARN_NORMAL);
    s.car.rpm = 6001; sim_tick(&s, 100); TOP(s, WARN_OVER_REV);
    CHECK(s.out.sound_loop == WARN_OVER_REV);
    s.car.rpm = 5800; RUN(s, 3000); TOP(s, WARN_OVER_REV);
    s.car.rpm = 5799; sim_tick(&s, 100); TOP(s, WARN_NORMAL);
    CHECK(s.out.sound_loop == WARN_NORMAL);

    TEST("engine cold: under 60 C while running, clears at 62 C");
    fresh(&s);
    s.car.coolant_c = 60; s.car.rpm = 900; RUN(s, 1000); TOP(s, WARN_NORMAL);
    s.car.coolant_c = 59; sim_tick(&s, 100); TOP(s, WARN_ENGINE_COLD);
    CHECK(s.out.level == WARN_LEVEL_INFO);
    s.car.coolant_c = 61; RUN(s, 3000); TOP(s, WARN_ENGINE_COLD);
    s.car.coolant_c = 62; sim_tick(&s, 100); TOP(s, WARN_NORMAL);
    s.car.coolant_c = 20; s.car.rpm = 0; s.car.speed_kmh = 0; s.car.batt_v = 12.5f; RUN(s, 3000);
    TOP(s, WARN_ENGINE_NOT_STARTED); CHECK(!ON(s, WARN_ENGINE_COLD));               /* engine off: not "warming up" */

    TEST("cold over-rev: above 3000 while cold for 1 s, clears below 2800");
    fresh(&s);
    s.car.coolant_c = 45; s.car.rpm = 3000; RUN(s, 3000); TOP(s, WARN_ENGINE_COLD);
    s.car.rpm = 3001; RUN(s, 900); TOP(s, WARN_ENGINE_COLD);
    RUN(s, 100); TOP(s, WARN_COLD_OVER_REV);
    s.car.rpm = 2800; RUN(s, 3000); TOP(s, WARN_COLD_OVER_REV);
    s.car.rpm = 2799; sim_tick(&s, 100); TOP(s, WARN_ENGINE_COLD);
    s.car.rpm = 3500; s.car.coolant_c = 80; RUN(s, 3000); TOP(s, WARN_NORMAL);  /* warm engine may rev */
}

static void test_added_sensors(void)
{
    static sim_t s;
    TEST("intake air temperature is not a warning: 80 C for 10 min, nothing on screen, no sound");
    fresh(&s);
    s.car.iat_c = 80; RUN(s, 600000); TOP(s, WARN_NORMAL);
    for (int i = 0; i < WARN_STATE_COUNT; i++) CHECK(!ON(s, i) || i == WARN_NORMAL);

    TEST("fuel trim lean: +25 % total for 10 s, clears below +20 %");
    fresh(&s);
    s.car.stft_pct = 10; s.car.ltft_pct = 14.9f; RUN(s, 15000); TOP(s, WARN_NORMAL);
    s.car.ltft_pct = 15; RUN(s, 9900); TOP(s, WARN_NORMAL);
    RUN(s, 100); TOP(s, WARN_FUEL_TRIM_LEAN);
    s.car.ltft_pct = 10; RUN(s, 3000); TOP(s, WARN_FUEL_TRIM_LEAN);
    s.car.ltft_pct = 9.9f; sim_tick(&s, 100); TOP(s, WARN_NORMAL);

    TEST("fuel trim rich: -25 % total for 10 s, clears above -20 %");
    fresh(&s);
    s.car.stft_pct = -10; s.car.ltft_pct = -15; RUN(s, 10000); TOP(s, WARN_FUEL_TRIM_RICH);
    s.car.ltft_pct = -10; RUN(s, 3000); TOP(s, WARN_FUEL_TRIM_RICH);
    s.car.ltft_pct = -9.9f; sim_tick(&s, 100); TOP(s, WARN_NORMAL);

    TEST("fuel trim is not judged on a cold engine or with the engine off");
    fresh(&s);
    s.car.coolant_c = 65; s.car.stft_pct = 20; s.car.ltft_pct = 20; RUN(s, 20000);
    CHECK(!ON(s, WARN_FUEL_TRIM_LEAN));
    s.car.coolant_c = 90; RUN(s, 10000); CHECK(ON(s, WARN_FUEL_TRIM_LEAN));
    s.car.rpm = 0; s.car.speed_kmh = 0; sim_tick(&s, 100); CHECK(!ON(s, WARN_FUEL_TRIM_LEAN));

    TEST("throttle sensor fault: missing or out of range for 2 s");
    fresh(&s);
    s.car.valid &= (uint16_t)~CAR_F_THROTTLE; RUN(s, 1900); TOP(s, WARN_NORMAL);
    RUN(s, 100); TOP(s, WARN_TPS_FAULT);
    s.car.valid |= CAR_F_THROTTLE; sim_tick(&s, 100); TOP(s, WARN_NORMAL);
    s.car.throttle_pct = 0.5f; RUN(s, 2000); TOP(s, WARN_TPS_FAULT);
    s.car.throttle_pct = 99.5f; RUN(s, 2000); TOP(s, WARN_TPS_FAULT);
    s.car.throttle_pct = 18; sim_tick(&s, 100); TOP(s, WARN_NORMAL);
    s.car.supported &= (uint16_t)~CAR_F_THROTTLE; s.car.valid &= (uint16_t)~CAR_F_THROTTLE;
    RUN(s, 5000); TOP(s, WARN_NORMAL);                                          /* ECU never offered it: no fault */

    TEST("O2 sensor: no rich/lean switch for 90 s, clears on the first switch");
    fresh(&s);
    s.o2_switching = false; s.car.o2_v = 0.05f;
    RUN(s, 89000); TOP(s, WARN_NORMAL);
    RUN(s, 1500); TOP(s, WARN_O2_SENSOR_FAULT);
    s.car.o2_v = 0.8f; sim_tick(&s, 100); TOP(s, WARN_NORMAL);
    RUN(s, 91000); TOP(s, WARN_O2_SENSOR_FAULT);                                /* stuck rich counts too */
    s.o2_switching = true; RUN(s, 1000); TOP(s, WARN_NORMAL);

    TEST("long idle: 10 minutes at a standstill, clears at 3 km/h");
    fresh(&s);
    s.car.speed_kmh = 0; s.car.rpm = 750;
    RUN(s, 599000); TOP(s, WARN_NORMAL);
    RUN(s, 1100); TOP(s, WARN_LONG_IDLE);
    CHECK(s.out.idle_ms >= 600000u);
    s.car.speed_kmh = 2; RUN(s, 2000); TOP(s, WARN_LONG_IDLE);
    s.car.speed_kmh = 3; sim_tick(&s, 100); TOP(s, WARN_NORMAL);
    CHECK(s.out.idle_ms == 0);
}

static void test_codes(void)
{
    static sim_t s;
    TEST("check engine: the page shows for a new code, then the driving screen keeps a reminder");
    fresh(&s);
    s.car.dtc_count = 1; s.car.dtc[0] = 0x0155; sim_tick(&s, 100);
    TOP(s, WARN_CHECK_ENGINE);
    CHECK(s.out.new_codes == 1 && ON(s, WARN_CODES_STORED));
    sim_tick(&s, 100); CHECK(s.out.new_codes == 0);
    RUN(s, 9500); TOP(s, WARN_CHECK_ENGINE);                                    /* 10 s at least */
    RUN(s, 600); TOP(s, WARN_CODES_STORED);
    CHECK(s.out.level == WARN_LEVEL_INFO && !ON(s, WARN_CHECK_ENGINE));
    RUN(s, 60000); TOP(s, WARN_CODES_STORED);                                   /* and it stays away */
    s.car.dtc_count = 2; s.car.dtc[1] = 0x0171; sim_tick(&s, 100);               /* a new code: the page again */
    TOP(s, WARN_CHECK_ENGINE); CHECK(s.out.new_codes == 1 && s.out.codes_shown_ms == 0);
    RUN(s, 10500); TOP(s, WARN_CODES_STORED);
    s.car.dtc_count = 0; sim_tick(&s, 100); TOP(s, WARN_NORMAL);

    TEST("check engine: every code gets its 4 s, and the page can be called back");
    fresh(&s);
    s.car.dtc_count = 4; s.car.dtc[0] = 0x0155; s.car.dtc[1] = 0x0171; s.car.dtc[2] = 0x0420; s.car.dtc[3] = 0x0440;
    sim_tick(&s, 100); TOP(s, WARN_CHECK_ENGINE); CHECK(s.out.new_codes == 4);
    RUN(s, 15500); TOP(s, WARN_CHECK_ENGINE);                                   /* 4 codes x 4 s = 16 s */
    CHECK(s.out.codes_shown_ms / WARN_DTC_PAGE_MS == 3);                         /* the fourth code is up */
    RUN(s, 600); TOP(s, WARN_CODES_STORED);
    warn_show_codes(&s.warn); sim_tick(&s, 100); TOP(s, WARN_CHECK_ENGINE);
    CHECK(s.out.new_codes == 0 && s.out.codes_shown_ms == 0);
    RUN(s, 16500); TOP(s, WARN_CODES_STORED);
    s.car.dtc_count = 0; sim_tick(&s, 100); TOP(s, WARN_NORMAL);
    warn_show_codes(&s.warn); RUN(s, 500); TOP(s, WARN_NORMAL);                  /* no codes: nothing to show */

    TEST("check engine: the page waits under an alarm and then gets its full time");
    fresh(&s);
    s.car.coolant_c = 113; RUN(s, 3000); TOP(s, WARN_COOLANT_ALARM);
    s.car.dtc_count = 1; s.car.dtc[0] = 0x0155; RUN(s, 20000); TOP(s, WARN_COOLANT_ALARM);
    CHECK(ON(s, WARN_CHECK_ENGINE));
    s.car.coolant_c = 90; sim_tick(&s, 100); TOP(s, WARN_CHECK_ENGINE);
    RUN(s, 9500); TOP(s, WARN_CHECK_ENGINE);
    RUN(s, 600); TOP(s, WARN_CODES_STORED);

    TEST("check engine: codes already stored at start-up show the page after the self-check");
    sim_power_on(&s); sim_healthy(&s);
    s.car.dtc_count = 1; s.car.dtc[0] = 0x0420;
    RUN(s, 2900); TOP(s, WARN_BOOT);
    RUN(s, 2000); TOP(s, WARN_CHECK_ENGINE);
    RUN(s, 10000); TOP(s, WARN_CODES_STORED);

    TEST("pending codes are separate from check engine");
    fresh(&s);
    s.car.pending_count = 1; s.car.pending[0] = 0x0171; sim_tick(&s, 100);
    TOP(s, WARN_PENDING_CODES);
    CHECK(!ON(s, WARN_CHECK_ENGINE));
    CHECK(s.out.pending_code == 0x0171 && s.out.pending_new == 1);
    s.car.dtc_count = 1; s.car.dtc[0] = 0x0171; sim_tick(&s, 100);                   /* it matured into a stored code */
    TOP(s, WARN_CHECK_ENGINE);
    CHECK(!ON(s, WARN_PENDING_CODES));

    TEST("misfire codes (stored or pending) raise the alarm");
    fresh(&s);
    s.car.pending_count = 1; s.car.pending[0] = 0x0302; sim_tick(&s, 100);
    TOP(s, WARN_MISFIRE);
    CHECK(s.out.level == WARN_LEVEL_ALARM && s.out.misfire_code == 0x0302);
    s.car.pending_count = 0; s.car.dtc_count = 1; s.car.dtc[0] = 0x0300; sim_tick(&s, 100);
    TOP(s, WARN_MISFIRE);
    s.car.dtc[0] = 0x0420; sim_tick(&s, 100); TOP(s, WARN_CHECK_ENGINE);             /* not a misfire code */
    s.car.dtc[0] = 0x0305; sim_tick(&s, 100); TOP(s, WARN_CHECK_ENGINE);             /* four cylinders only */

    char t[6];
    car_dtc_to_text(0x0155, t); CHECK(strcmp(t, "P0155") == 0);
    car_dtc_to_text(0x4123, t); CHECK(strcmp(t, "C0123") == 0);
    car_dtc_to_text(0xC100, t); CHECK(strcmp(t, "U0100") == 0);
}

/* ------------------------------------------------------------------ 3. priority */

static void test_priority(void)
{
    static sim_t s;
    TEST("rule table: unique priorities, alarm before caution before info");
    for (int a = WARN_NORMAL + 1; a < WARN_STATE_COUNT; a++) {
        const warn_rule_info_t *ra = warn_rule_info((warn_state_t)a);
        for (int b = a + 1; b < WARN_STATE_COUNT; b++) {
            const warn_rule_info_t *rb = warn_rule_info((warn_state_t)b);
            CHECK(ra->priority != rb->priority);
            if (a == WARN_LINK_LOST || b == WARN_LINK_LOST) continue;                /* the layer, see below */
            if (ra->level > rb->level) CHECK(ra->priority < rb->priority);
            if (ra->level < rb->level) CHECK(ra->priority > rb->priority);
        }
    }

    TEST("three alarms at once resolve in priority order");
    fresh(&s);
    s.car.coolant_c = 112; s.car.batt_v = 15.5f; s.car.rpm = 6300; RUN(s, 3000);
    TOP(s, WARN_COOLANT_ALARM);
    CHECK(ON(s, WARN_OVER_VOLTAGE) && ON(s, WARN_OVER_REV) && ON(s, WARN_COOLANT_CAUTION));
    s.car.coolant_c = 90; sim_tick(&s, 100); TOP(s, WARN_OVER_VOLTAGE);
    s.car.batt_v = 14.0f; sim_tick(&s, 100); TOP(s, WARN_OVER_REV);
    s.car.rpm = 3000; sim_tick(&s, 100); TOP(s, WARN_NORMAL);

    TEST("alarm beats caution beats info");
    fresh(&s);
    s.car.pending_count = 1; s.car.pending[0] = 0x0171; sim_tick(&s, 100); TOP(s, WARN_PENDING_CODES);   /* info */
    s.car.batt_v = 12.5f; RUN(s, WARN_CHARGE_HOLD_MS); TOP(s, WARN_CHARGING_FAULT);  /* caution over info */
    CHECK(ON(s, WARN_PENDING_CODES));
    s.car.pending_count = 2; s.car.pending[1] = 0x0301; sim_tick(&s, 100); TOP(s, WARN_MISFIRE);   /* alarm over caution */
    CHECK(ON(s, WARN_CHARGING_FAULT) && ON(s, WARN_PENDING_CODES));
    s.car.pending_count = 1; sim_tick(&s, 100); TOP(s, WARN_CHARGING_FAULT);
    s.car.batt_v = 14.0f; sim_tick(&s, 100); TOP(s, WARN_PENDING_CODES);

    TEST("cautions among themselves");
    fresh(&s);
    s.car.iat_c = 80; s.car.stft_pct = 30;
    RUN(s, 12000);
    TOP(s, WARN_FUEL_TRIM_LEAN);                                              /* intake 80 C: no warning */
    s.car.dtc_count = 1; s.car.dtc[0] = 0x0420; RUN(s, 2000);
    TOP(s, WARN_FUEL_TRIM_LEAN); CHECK(ON(s, WARN_CHECK_ENGINE));            /* check engine waits underneath */
    s.car.stft_pct = 0; sim_tick(&s, 100); TOP(s, WARN_CHECK_ENGINE);
    s.car.coolant_c = 106; RUN(s, 2000); TOP(s, WARN_COOLANT_CAUTION);

    TEST("info states among themselves");
    fresh(&s);
    s.car.coolant_c = 40; s.car.pending_count = 1; s.car.pending[0] = 0x0171; sim_tick(&s, 100);
    TOP(s, WARN_PENDING_CODES);
    CHECK(ON(s, WARN_ENGINE_COLD));
    s.car.pending_count = 0; sim_tick(&s, 100); TOP(s, WARN_ENGINE_COLD);
}

/* ------------------------------------------------------------------ 4. layers: link lost, sensor fault */

static void test_link(void)
{
    static sim_t s;
    TEST("link lost after 3 s of silence, back at the first reply");
    fresh(&s);
    s.link_alive = false;
    RUN(s, 2900); TOP(s, WARN_NORMAL);
    CHECK(!s.out.stale);
    RUN(s, 100); TOP(s, WARN_LINK_LOST);
    CHECK(s.out.stale && s.out.level == WARN_LEVEL_CAUTION);
    RUN(s, 9000); CHECK(s.out.link_lost_ms == 12000u);
    s.link_alive = true; sim_tick(&s, 100); TOP(s, WARN_NORMAL);
    CHECK(!s.out.stale);

    TEST("link lost covers an alarm; the alarm is kept, not judged, and returns with the link");
    fresh(&s);
    s.car.coolant_c = 113; RUN(s, 3000); TOP(s, WARN_COOLANT_ALARM);
    s.link_alive = false; RUN(s, 3000);
    TOP(s, WARN_LINK_LOST);
    CHECK(ON(s, WARN_COOLANT_ALARM));                    /* still remembered underneath */
    CHECK(s.out.sound_loop == WARN_NORMAL);              /* but no alarm sound on stale data */
    s.car.coolant_c = 80; RUN(s, 5000);             /* whatever the struct holds meanwhile is ignored */
    TOP(s, WARN_LINK_LOST); CHECK(ON(s, WARN_COOLANT_ALARM));
    s.car.coolant_c = 113; s.link_alive = true; sim_tick(&s, 100);
    TOP(s, WARN_COOLANT_ALARM);                          /* at once: no second 2 s hold */
    s.link_alive = false; RUN(s, 4000); TOP(s, WARN_LINK_LOST);
    s.car.coolant_c = 90; s.link_alive = true; sim_tick(&s, 100);
    TOP(s, WARN_NORMAL);                                 /* cooled down meanwhile: clears on fresh data */

    TEST("nothing new starts while the link is down");
    fresh(&s);
    s.link_alive = false; RUN(s, 3000);
    s.car.batt_v = 15.8f; s.car.rpm = 6500; RUN(s, 10000);
    TOP(s, WARN_LINK_LOST);
    CHECK(!ON(s, WARN_OVER_VOLTAGE) && !ON(s, WARN_OVER_REV));
    CHECK(s.out.active == (1u << WARN_LINK_LOST));
    s.link_alive = true; sim_tick(&s, 100); TOP(s, WARN_OVER_REV);       /* fresh data: over-rev has no hold */
    CHECK(!ON(s, WARN_OVER_VOLTAGE));                                    /* over-voltage serves its 2 s hold */
    RUN(s, 2000); CHECK(ON(s, WARN_OVER_VOLTAGE));

    TEST("no link by the end of the start-up self-check");
    sim_power_on(&s);
    RUN(s, 19900); TOP(s, WARN_BOOT);
    CHECK(s.out.boot_ok == 1);
    RUN(s, 200); TOP(s, WARN_LINK_LOST);
}

static void test_sensor_fault(void)
{
    static sim_t s;
    TEST("sensor fault: a tile value missing for 2 s");
    fresh(&s);
    s.car.valid &= (uint16_t)~CAR_F_COOLANT;
    RUN(s, 1900); TOP(s, WARN_NORMAL);
    CHECK(s.out.missing & CAR_F_COOLANT);                /* the tile shows --- straight away */
    CHECK(!(s.out.dead & CAR_F_COOLANT));
    RUN(s, 100); TOP(s, WARN_SENSOR_FAULT);
    CHECK(s.out.dead == CAR_F_COOLANT);
    s.car.valid |= CAR_F_COOLANT; sim_tick(&s, 100); TOP(s, WARN_NORMAL);
    CHECK(s.out.missing == 0);

    TEST("an implausible value is a sensor fault, not a real reading");
    fresh(&s);
    s.car.coolant_c = 215; RUN(s, 5000);            /* PID 05 short circuit */
    TOP(s, WARN_SENSOR_FAULT);
    CHECK(!ON(s, WARN_COOLANT_ALARM) && !ON(s, WARN_COOLANT_CAUTION));
    s.car.coolant_c = -40; RUN(s, 1000);            /* open circuit */
    TOP(s, WARN_SENSOR_FAULT);
    CHECK(!ON(s, WARN_ENGINE_COLD));
    s.car.coolant_c = 92; s.car.batt_v = 3.0f; RUN(s, 3000);
    TOP(s, WARN_SENSOR_FAULT); CHECK(s.out.dead == CAR_F_BATT);
    CHECK(!ON(s, WARN_CHARGING_FAULT));

    TEST("a short drop-out freezes the rules that use the value; a long one clears them");
    fresh(&s);
    s.car.coolant_c = 113; RUN(s, 3000); TOP(s, WARN_COOLANT_ALARM);
    s.car.valid &= (uint16_t)~CAR_F_COOLANT;
    RUN(s, 1500); TOP(s, WARN_COOLANT_ALARM);       /* glitch: alarm held */
    s.car.valid |= CAR_F_COOLANT; sim_tick(&s, 100); TOP(s, WARN_COOLANT_ALARM);
    s.car.valid &= (uint16_t)~CAR_F_COOLANT;
    RUN(s, 2000); TOP(s, WARN_SENSOR_FAULT);        /* dead sensor: cannot claim an alarm any more */
    CHECK(!ON(s, WARN_COOLANT_ALARM));

    TEST("sensor fault is layered under a higher state: that state owns the screen, the tile still shows ---");
    fresh(&s);
    s.car.valid &= (uint16_t)~CAR_F_COOLANT; s.car.batt_v = 15.6f; RUN(s, 3000);
    TOP(s, WARN_OVER_VOLTAGE);
    CHECK(ON(s, WARN_SENSOR_FAULT));
    CHECK(s.out.missing & CAR_F_COOLANT);
    s.car.batt_v = 14.0f; sim_tick(&s, 100); TOP(s, WARN_SENSOR_FAULT);

    TEST("a value the ECU never offered is not a fault");
    sim_power_on(&s); sim_healthy(&s);
    s.car.supported = CAR_F_TILES; s.car.valid = CAR_F_TILES;
    RUN(s, 200000);
    TOP(s, WARN_NORMAL);
    CHECK(s.out.missing == 0);
}

/* ------------------------------------------------------------------ 5. boot */

static void test_boot(void)
{
    static sim_t s;
    TEST("start-up self-check: checks tick off in order, stays at least 3 s");
    sim_power_on(&s);
    s.link_alive = true;
    RUN(s, 500); TOP(s, WARN_BOOT); CHECK(s.out.boot_ok == 1);
    s.car.link_stage = CAR_LINK_BUS; sim_tick(&s, 100); CHECK(s.out.boot_ok == 2);
    s.car.valid = CAR_F_RPM | CAR_F_SPEED; sim_tick(&s, 100); CHECK(s.out.boot_ok == 2);     /* out of order: waits */
    s.car.link_stage = CAR_LINK_ECU; sim_tick(&s, 100); CHECK(s.out.boot_ok == 3);
    s.car.valid |= CAR_F_COOLANT; s.car.coolant_c = 20; sim_tick(&s, 100); CHECK(s.out.boot_ok == 6);
    s.car.valid |= CAR_F_BATT; s.car.batt_v = 12.5f; sim_tick(&s, 100); CHECK(s.out.boot_ok == 7);
    RUN(s, 1900); TOP(s, WARN_BOOT);                /* T+ 2.9 s: still the boot screen */
    RUN(s, 200); TOP(s, WARN_ENGINE_NOT_STARTED);   /* r/min 0: straight to the notice, no 1 s hold */

    TEST("no warning is judged during the self-check");
    sim_power_on(&s); sim_healthy(&s);
    s.car.coolant_c = 115; s.car.batt_v = 16;
    RUN(s, 2900); TOP(s, WARN_BOOT);
    CHECK(s.out.active == (1u << WARN_BOOT) && s.out.new_codes == 0);
    RUN(s, 3000); TOP(s, WARN_COOLANT_ALARM);
}

/* ------------------------------------------------------------------ 6. sounds
 * The platform's side is replaced by a recorder: which slot was asked for, and when. */

#define LOG_MAX 64
static struct { sound_slot_t slot; uint32_t at; } s_log[LOG_MAX];
static int s_logged;
static int s_played[SOUND_SLOT_COUNT];
static sound_slot_t s_looping = SOUND_NONE;
static uint32_t s_clip_ms[SOUND_SLOT_COUNT];
static uint32_t s_clock;

void sound_play(sound_slot_t slot)
{
    s_played[slot]++;
    if (s_logged < LOG_MAX) { s_log[s_logged].slot = slot; s_log[s_logged].at = s_clock; s_logged++; }
}
void sound_loop(sound_slot_t slot) { s_looping = slot; }
uint32_t sound_length_ms(sound_slot_t slot) { return s_clip_ms[slot]; }

static void slot_reset(sound_ctx_t *snd)
{
    memset(s_played, 0, sizeof s_played);
    s_logged = 0;
    s_looping = SOUND_NONE;
    for (int i = 0; i < SOUND_SLOT_COUNT; i++) s_clip_ms[i] = 1000;
    sound_init(snd);
}

static void slot_tick(sim_t *s, sound_ctx_t *snd, uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 100) {
        sim_tick(s, 100);
        s_clock = s->car.now_ms;
        sound_update(snd, &s->out, s->car.now_ms);
    }
}

/* booted, healthy, with the sound layer running from power-on */
static void slot_fresh(sim_t *s, sound_ctx_t *snd)
{
    sim_power_on(s); sim_healthy(s);
    slot_reset(snd);
    slot_tick(s, snd, 10000);
}

static int total_played(void)
{
    int n = 0;
    for (int i = 0; i < SOUND_SLOT_COUNT; i++) n += s_played[i];
    return n;
}

static void test_sounds(void)
{
    static sim_t s;
    sound_ctx_t snd;
    TEST("the repeat sound follows the screen owner");
    fresh(&s);
    s.car.coolant_c = 112; RUN(s, 2500);
    CHECK(s.out.sound_loop == WARN_COOLANT_ALARM);
    s.car.coolant_c = 100; sim_tick(&s, 100);
    CHECK(s.out.sound_loop == WARN_NORMAL);

    TEST("sound slots: every rule's slot follows its sound column");
    for (int st = 0; st < WARN_STATE_COUNT; st++) {
        const warn_rule_info_t *r = warn_rule_info((warn_state_t)st);
        sound_slot_t slot = sound_slot_for_state((warn_state_t)st);
        if (!r || r->sound == WARN_SOUND_NONE) CHECK(slot == SOUND_NONE);
        else CHECK(slot != SOUND_NONE && sound_slot_info(slot)->loop == (r->sound == WARN_SOUND_REPEAT));
    }

    TEST("sounds: boot, confirm, caution, alarm loop, link lost and restored");
    slot_fresh(&s, &snd);
    CHECK(s_played[SOUND_BOOT] == 1 && s_played[SOUND_CONFIRM] == 1 && total_played() == 2);
    s.car.coolant_c = 106; slot_tick(&s, &snd, 3000);
    CHECK(s_played[SOUND_CAUTION] == 1 && s_looping == SOUND_NONE);
    s.car.coolant_c = 112; slot_tick(&s, &snd, 3000);
    CHECK(s_looping == SOUND_ALARM);
    s.car.coolant_c = 95; slot_tick(&s, &snd, 1000);
    CHECK(s_looping == SOUND_NONE && s_played[SOUND_CONFIRM] == 2 && s_played[SOUND_CAUTION] == 1);
    s.link_alive = false; slot_tick(&s, &snd, 4000);
    CHECK(s_played[SOUND_LINK_LOST] == 1);
    s.link_alive = true; slot_tick(&s, &snd, 500);
    CHECK(s_played[SOUND_LINK_RESTORED] == 1 && s_played[SOUND_CONFIRM] == 2);
    s.car.rpm = 6500; slot_tick(&s, &snd, 500);
    CHECK(s_looping == SOUND_ALARM);

    TEST("sounds: no sound without its screen; a covered state sounds when it surfaces");
    slot_fresh(&s, &snd);
    s.car.coolant_c = 113; slot_tick(&s, &snd, 3000);
    TOP(s, WARN_COOLANT_ALARM);
    CHECK(s_looping == SOUND_ALARM && s_played[SOUND_CAUTION] == 0);        /* coolant caution is true underneath: silent */
    s.car.batt_v = 12.5f; slot_tick(&s, &snd, WARN_CHARGE_HOLD_MS + 3000u);
    CHECK(ON(s, WARN_CHARGING_FAULT) && s_played[SOUND_CAUTION] == 0);      /* so is the charging fault */
    s.car.coolant_c = 90; slot_tick(&s, &snd, 300);
    TOP(s, WARN_CHARGING_FAULT);
    CHECK(s_looping == SOUND_NONE && s_played[SOUND_CAUTION] == 1);         /* its screen appeared: now it sounds */
    CHECK(s_played[SOUND_CONFIRM] == 1);                                     /* (the one from start-up) nothing has cleared */

    TEST("sounds: once per surfacing, and not again after a short cover");
    slot_tick(&s, &snd, 20000);
    CHECK(s_played[SOUND_CAUTION] == 1);
    s.car.pending_count = 1; s.car.pending[0] = 0x0302; slot_tick(&s, &snd, 2000);      /* misfire covers it for 2 s */
    TOP(s, WARN_MISFIRE); CHECK(s_played[SOUND_WARNING] == 1);
    s.car.pending_count = 0; slot_tick(&s, &snd, 3000);
    TOP(s, WARN_CHARGING_FAULT); CHECK(s_played[SOUND_CAUTION] == 1);        /* back within 5 s: no second caution */
    s.car.pending_count = 1; slot_tick(&s, &snd, 8000);                      /* covered for 8 s this time */
    CHECK(s_played[SOUND_WARNING] == 1);                                     /* the misfire screen itself was away only 3 s */
    s.car.pending_count = 0; slot_tick(&s, &snd, 1000);
    TOP(s, WARN_CHARGING_FAULT); CHECK(s_played[SOUND_CAUTION] == 1);        /* the charging fault: once per drive */
    slot_tick(&s, &snd, 10000);
    TOP(s, WARN_CHARGING_FAULT);
    int confirms = s_played[SOUND_CONFIRM];
    s.car.batt_v = 14.0f; slot_tick(&s, &snd, 10000);
    TOP(s, WARN_NORMAL); CHECK(s_played[SOUND_CONFIRM] == confirms);         /* the charging fault clearing: no confirm */

    TEST("sounds: charging fault sounds once per drive, then shows silently while it holds");
    slot_fresh(&s, &snd);
    for (int k = 0; k < 4; k++) {
        s.car.batt_v = 12.4f; slot_tick(&s, &snd, WARN_CHARGE_HOLD_MS + 500u);
        TOP(s, WARN_CHARGING_FAULT);
        s.car.batt_v = 13.9f; slot_tick(&s, &snd, 30000);
        TOP(s, WARN_NORMAL);
    }
    CHECK(s_played[SOUND_CAUTION] == 1 && s_played[SOUND_CONFIRM] == 1);    /* start-up confirm only */
    slot_fresh(&s, &snd);                                                    /* next drive: it may sound again */
    s.car.batt_v = 12.4f; slot_tick(&s, &snd, WARN_CHARGE_HOLD_MS + 500u);
    CHECK(s_played[SOUND_CAUTION] == 1);

    TEST("sounds: two due together play one after the other, most urgent first");
    slot_fresh(&s, &snd);
    s.car.batt_v = 15.5f; slot_tick(&s, &snd, 3000);
    TOP(s, WARN_OVER_VOLTAGE); CHECK(s_played[SOUND_WARNING] == 1);
    s.link_alive = false; slot_tick(&s, &snd, 10000);                        /* link lost covers it for 7 s */
    CHECK(s_played[SOUND_LINK_LOST] == 1);
    s_logged = 0;
    s.link_alive = true; slot_tick(&s, &snd, 3000);
    TOP(s, WARN_OVER_VOLTAGE);
    CHECK(s_logged == 2 && s_log[0].slot == SOUND_WARNING && s_log[1].slot == SOUND_LINK_RESTORED);
    CHECK(s_logged == 2 && s_log[1].at - s_log[0].at >= 1000 + WARN_SOUND_GAP_MS &&
          s_log[1].at - s_log[0].at <= 1000 + WARN_SOUND_GAP_MS + 100);

    TEST("sounds: one that would play too late is dropped; a more urgent one cuts in");
    slot_fresh(&s, &snd);
    s_clip_ms[SOUND_WARNING] = 5000;                                          /* an over-long clip */
    s.car.batt_v = 15.5f; slot_tick(&s, &snd, 3000);
    s.link_alive = false; slot_tick(&s, &snd, 10000);
    s_logged = 0;
    s.link_alive = true; slot_tick(&s, &snd, 8000);
    CHECK(s_logged == 1 && s_log[0].slot == SOUND_WARNING);                   /* link_restored never plays late */
    slot_fresh(&s, &snd);
    s_clip_ms[SOUND_CONFIRM] = 5000;
    s.car.coolant_c = 106; slot_tick(&s, &snd, 3000);                         /* caution, then it clears: confirm (long) */
    s.car.coolant_c = 92; slot_tick(&s, &snd, 300);
    CHECK(s_played[SOUND_CONFIRM] == 2);
    s_logged = 0;
    s.car.pending_count = 1; s.car.pending[0] = 0x0302; slot_tick(&s, &snd, 200);
    CHECK(s_logged == 1 && s_log[0].slot == SOUND_WARNING);                   /* does not wait for the confirm to end */

    TEST("sounds: the repeat stops when its state leaves the screen and returns with it");
    slot_fresh(&s, &snd);
    s.car.coolant_c = 113; slot_tick(&s, &snd, 3000);
    CHECK(s_looping == SOUND_ALARM);
    s.link_alive = false; slot_tick(&s, &snd, 4000);
    TOP(s, WARN_LINK_LOST); CHECK(s_looping == SOUND_NONE);
    s.link_alive = true; slot_tick(&s, &snd, 200);
    TOP(s, WARN_COOLANT_ALARM); CHECK(s_looping == SOUND_ALARM);
    s.car.coolant_c = 90; slot_tick(&s, &snd, 200);
    CHECK(s_looping == SOUND_NONE);

    TEST("sounds: check engine belongs to its page");
    slot_fresh(&s, &snd);
    s.car.pending_count = 1; s.car.pending[0] = 0x0302;                       /* a misfire and a stored code together */
    s.car.dtc_count = 1; s.car.dtc[0] = 0x0171; slot_tick(&s, &snd, 6000);
    TOP(s, WARN_MISFIRE);
    CHECK(s_played[SOUND_WARNING] == 1 && s_played[SOUND_CHECK_ENGINE] == 0); /* the page is not up: no check-engine sound */
    s.car.pending_count = 0; slot_tick(&s, &snd, 300);
    TOP(s, WARN_CHECK_ENGINE); CHECK(s_played[SOUND_CHECK_ENGINE] == 1);
    s.car.dtc_count = 2; s.car.dtc[1] = 0x0420; slot_tick(&s, &snd, 2000);    /* a second code while the page is up */
    CHECK(s_played[SOUND_CHECK_ENGINE] == 2);
    slot_tick(&s, &snd, 12000);
    TOP(s, WARN_CODES_STORED);                                                /* the reminder is silent, and is not "all clear" */
    CHECK(s_played[SOUND_CHECK_ENGINE] == 2 && s_played[SOUND_CONFIRM] == 1);
    s.car.dtc_count = 0; slot_tick(&s, &snd, 300);
    TOP(s, WARN_NORMAL); CHECK(s_played[SOUND_CONFIRM] == 2);                 /* codes gone: confirm */

    TEST("sounds: codes stored at start-up give check engine, not confirm");
    sim_power_on(&s); sim_healthy(&s);
    s.car.dtc_count = 1; s.car.dtc[0] = 0x0420;
    slot_reset(&snd);
    slot_tick(&s, &snd, 8000);
    TOP(s, WARN_CHECK_ENGINE);
    CHECK(s_played[SOUND_BOOT] == 1 && s_played[SOUND_CHECK_ENGINE] == 1 && s_played[SOUND_CONFIRM] == 0);

    TEST("states marked silent make no sound");
    slot_fresh(&s, &snd);
    int before = total_played();
    s.car.valid &= (uint16_t)~CAR_F_SPEED; slot_tick(&s, &snd, 3000); TOP(s, WARN_SENSOR_FAULT);
    s.car.valid |= CAR_F_SPEED; s.car.coolant_c = 30; slot_tick(&s, &snd, 1000); TOP(s, WARN_ENGINE_COLD);
    s.car.pending_count = 1; s.car.pending[0] = 0x0171; slot_tick(&s, &snd, 1000); TOP(s, WARN_PENDING_CODES);
    CHECK(s_looping == SOUND_NONE && total_played() - before == 1 && s_played[SOUND_CONFIRM] == 2);   /* only the sensor coming back */
}

/* ------------------------------------------------------------------ 6b. high revs: a sound cue, not a state */

static void test_high_rev(void)
{
    static sim_t s;
    sound_ctx_t snd;
#define REV(r, ms) do { s.car.rpm = (r); slot_tick(&s, &snd, (ms)); } while (0)
#define CUES (s_played[SOUND_HIGH_REV])

    TEST("high revs: one cue as the revs rise through 4000, nothing on screen");
    slot_fresh(&s, &snd);
    REV(3999, 500); CHECK(CUES == 0);
    s.car.rpm = 4000; sim_tick(&s, 100);
    CHECK(s.out.high_rev && s.out.high_rev_flash);
    TOP(s, WARN_NORMAL);
    CHECK(s.out.level == WARN_LEVEL_NONE && s.out.active == (1u << WARN_NORMAL) && s.out.sound_loop == WARN_NORMAL);
    sound_update(&snd, &s.out, s.car.now_ms);
    CHECK(CUES == 1);
    sim_tick(&s, 100); CHECK(!s.out.high_rev && s.out.high_rev_flash);       /* the event lasts one tick */
    REV(4600, 2000); CHECK(CUES == 1 && !s.out.high_rev_flash);              /* staying up there: no more */
    TOP(s, WARN_NORMAL);
    CHECK(total_played() == 3);                                              /* boot, confirm, the cue */

    TEST("high revs: no chatter around 4000, sounds again only after dropping below 3700");
    slot_fresh(&s, &snd);
    REV(4050, 300); CHECK(CUES == 1);
    for (int i = 0; i < 20; i++) { REV(3950, 100); REV(4050, 100); }         /* needle bouncing on the mark */
    CHECK(CUES == 1);
    REV(3700, 1000); REV(4100, 300); CHECK(CUES == 1);                       /* 3700 itself is not below */
    REV(3699, 100);  REV(4100, 300); CHECK(CUES == 2);
    REV(2000, 100);  REV(5000, 300); CHECK(CUES == 3);

    TEST("high revs: silent while over-rev is on");
    slot_fresh(&s, &snd);
    REV(6500, 500); CHECK(CUES == 0 && s_looping == SOUND_ALARM);            /* straight past both marks */
    TOP(s, WARN_OVER_REV);
    REV(5900, 500); TOP(s, WARN_OVER_REV); CHECK(CUES == 0);
    REV(4500, 500); TOP(s, WARN_NORMAL); CHECK(CUES == 0);                   /* falling through is not a rise */
    REV(3000, 500); REV(4200, 500); CHECK(CUES == 1);                        /* over-rev gone: the cue is back */
    slot_fresh(&s, &snd);
    REV(4200, 500); REV(6100, 500); REV(5850, 300); REV(6100, 500);          /* up through 4000, then the red line twice */
    CHECK(CUES == 1 && s_played[SOUND_HIGH_REV] == 1);

    TEST("high revs: silent while cold engine over-rev is on or building up");
    slot_fresh(&s, &snd);
    s.car.coolant_c = 45; REV(2500, 1000); TOP(s, WARN_ENGINE_COLD);
    REV(3500, 2000); TOP(s, WARN_COLD_OVER_REV);
    REV(4300, 1000); CHECK(CUES == 0);                                       /* caution on screen: no cue */
    REV(2500, 500);
    REV(4300, 300); CHECK(CUES == 0);                                        /* inside the caution's 1 s hold */
    slot_tick(&s, &snd, 1000); TOP(s, WARN_COLD_OVER_REV); CHECK(CUES == 0);
    REV(2500, 500); s.car.coolant_c = 80; slot_tick(&s, &snd, 500);          /* warmed up */
    REV(4300, 300); CHECK(CUES == 1);

    TEST("high revs: silent with the link lost, during the self-check and without a reading");
    slot_fresh(&s, &snd);
    s.link_alive = false; slot_tick(&s, &snd, 4000); TOP(s, WARN_LINK_LOST);
    REV(4500, 1000); CHECK(CUES == 0 && !s.out.high_rev);
    s.link_alive = true; slot_tick(&s, &snd, 1000); TOP(s, WARN_NORMAL);
    CHECK(CUES == 0);                                                        /* found already up there: not a rise */
    REV(3000, 300); REV(4500, 300); CHECK(CUES == 1);
    sim_power_on(&s); slot_reset(&snd);                                      /* power-on with the engine at 4500 */
    s.link_alive = true; s.car.link_stage = CAR_LINK_ECU; s.car.valid = CAR_F_ALL;
    s.car.coolant_c = 90; s.car.batt_v = 14.1f; s.car.speed_kmh = 60; s.car.throttle_pct = 30;
    REV(3000, 1000); TOP(s, WARN_BOOT);
    REV(4500, 1000); TOP(s, WARN_BOOT); CHECK(CUES == 0);
    slot_tick(&s, &snd, 6000); TOP(s, WARN_NORMAL); CHECK(CUES == 0);
    REV(3000, 300); REV(4500, 300); CHECK(CUES == 1);
    slot_fresh(&s, &snd);                                                    /* the r/min reading drops out */
    s.car.valid &= (uint16_t)~CAR_F_RPM; REV(4500, 500);
    s.car.valid |= CAR_F_RPM; slot_tick(&s, &snd, 500); CHECK(CUES == 0);

    TEST("high revs: never over the repeating alarm or a state's own sound");
    slot_fresh(&s, &snd);
    s.car.coolant_c = 112; slot_tick(&s, &snd, 3000); CHECK(s_looping == SOUND_ALARM);
    REV(4500, 500); CHECK(CUES == 0);                                        /* coolant alarm sounding */
    slot_fresh(&s, &snd);
    s.car.coolant_c = 106; slot_tick(&s, &snd, 2200); CHECK(s_played[SOUND_CAUTION] == 1);
    REV(4500, 300); CHECK(CUES == 0);                                        /* the caution tone is still playing */
    REV(3000, 2000); REV(4500, 300); CHECK(CUES == 1);                       /* later, in silence, it plays */

    TEST("high revs: the demo drive crosses 4000 once");
    slot_reset(&snd);
    sim_power_on(&s);
    float peak = 0;
    for (uint32_t t = 0; t < scenario_length_ms(SCN_DEMO); t += 100) {
        scenario_apply(SCN_DEMO, t, &s);
        slot_tick(&s, &snd, 100);
        if (s.car.rpm > peak) peak = s.car.rpm;
    }
    CHECK(CUES == 1);
    CHECK(peak >= WARN_HIGH_REV_ON_RPM && peak < WARN_OVERREV_ON_RPM);
#undef REV
#undef CUES
}

/* ------------------------------------------------------------------ 6c. engine not started: a notice, one chime */

static void test_engine_not_started(void)
{
    static sim_t s;
    sound_ctx_t snd;
#define CHIMES (s_played[SOUND_NOTICE])

    TEST("thresholds: low battery under 11.8 V engine off, charging fault over 500 r/min under 12.6 V for 60 s");
    CHECK(WARN_LOWBATT_ON_V == 11.8f && WARN_ENGINE_OFF_RPM == 50.0f);
    CHECK(WARN_CHARGE_ON_V == 12.6f && WARN_ENGINE_RUN_RPM == 500.0f);
    CHECK(warn_rule_info(WARN_CHARGING_FAULT)->hold_ms == 60000u);
    CHECK(warn_rule_info(WARN_LOW_BATTERY)->level == WARN_LEVEL_CAUTION);
    CHECK(warn_rule_info(WARN_LOW_BATTERY)->sound == WARN_SOUND_ONCE);

    TEST("engine not started: an info notice, silent rule, no repeat, after 1 s with r/min under 50");
    const warn_rule_info_t *r = warn_rule_info(WARN_ENGINE_NOT_STARTED);
    CHECK(r->level == WARN_LEVEL_INFO && r->sound == WARN_SOUND_NONE && r->hold_ms == 1000u);
    CHECK(r->priority > warn_rule_info(WARN_LOW_BATTERY)->priority);
    CHECK(sound_slot_for_state(WARN_ENGINE_NOT_STARTED) == SOUND_NONE);
    fresh(&s);
    s.car.rpm = 0; s.car.speed_kmh = 0; s.car.batt_v = 12.5f;
    RUN(s, 900); TOP(s, WARN_NORMAL);
    RUN(s, 100); TOP(s, WARN_ENGINE_NOT_STARTED);
    CHECK(s.out.level == WARN_LEVEL_INFO && s.out.sound_loop == WARN_NORMAL);
    RUN(s, 60000); TOP(s, WARN_ENGINE_NOT_STARTED);
    CHECK(s.out.sound_loop == WARN_NORMAL);
    s.car.rpm = 250; RUN(s, 2000); TOP(s, WARN_ENGINE_NOT_STARTED);              /* cranking: still not started */
    s.car.rpm = 500; RUN(s, 2000); TOP(s, WARN_ENGINE_NOT_STARTED);              /* needs ABOVE 500 */
    s.car.rpm = 501; sim_tick(&s, 100); TOP(s, WARN_NORMAL);                     /* started: gone at once */
    s.car.rpm = 49; RUN(s, 1000); TOP(s, WARN_ENGINE_NOT_STARTED);               /* stalled */

    TEST("engine not started: low battery (engine off, under 11.8 V) still takes over as a caution");
    s.car.batt_v = 11.6f; RUN(s, 2000); TOP(s, WARN_LOW_BATTERY);
    CHECK(s.out.level == WARN_LEVEL_CAUTION && ON(s, WARN_ENGINE_NOT_STARTED));
    s.car.batt_v = 12.5f; sim_tick(&s, 100); TOP(s, WARN_ENGINE_NOT_STARTED);

    TEST("engine not started: hidden under link lost, back with the link; needs an r/min reading");
    s.link_alive = false; RUN(s, 3000); TOP(s, WARN_LINK_LOST);
    s.link_alive = true; sim_tick(&s, 100); TOP(s, WARN_ENGINE_NOT_STARTED);
    s.car.valid &= (uint16_t)~CAR_F_RPM; RUN(s, 2000); TOP(s, WARN_SENSOR_FAULT);
    CHECK(!ON(s, WARN_ENGINE_NOT_STARTED));

    TEST("engine not started: the chime flag fires once, and again only after the engine has run");
    fresh(&s);
    int n = 0;
    s.car.rpm = 0; s.car.speed_kmh = 0; s.car.batt_v = 12.5f;
    for (int i = 0; i < 600; i++) { sim_tick(&s, 100); n += s.out.engine_off_chime; }      /* a minute */
    CHECK(n == 1);
    s.car.batt_v = 11.5f; for (int i = 0; i < 50; i++) { sim_tick(&s, 100); n += s.out.engine_off_chime; }
    TOP(s, WARN_LOW_BATTERY);
    s.car.batt_v = 12.5f; for (int i = 0; i < 50; i++) { sim_tick(&s, 100); n += s.out.engine_off_chime; }
    TOP(s, WARN_ENGINE_NOT_STARTED); CHECK(n == 1);                              /* not after being covered */
    s.link_alive = false; for (int i = 0; i < 50; i++) { sim_tick(&s, 100); n += s.out.engine_off_chime; }
    s.link_alive = true;  for (int i = 0; i < 50; i++) { sim_tick(&s, 100); n += s.out.engine_off_chime; }
    TOP(s, WARN_ENGINE_NOT_STARTED); CHECK(n == 1);                              /* not after a lost link */
    s.car.rpm = 300; for (int i = 0; i < 20; i++) { sim_tick(&s, 100); n += s.out.engine_off_chime; }
    s.car.rpm = 0;   for (int i = 0; i < 20; i++) { sim_tick(&s, 100); n += s.out.engine_off_chime; }
    CHECK(n == 1);                                                               /* a crank that did not catch */
    s.car.rpm = 800; for (int i = 0; i < 20; i++) { sim_tick(&s, 100); n += s.out.engine_off_chime; }
    s.car.rpm = 0;   for (int i = 0; i < 20; i++) { sim_tick(&s, 100); n += s.out.engine_off_chime; }
    CHECK(n == 2);                                                               /* it ran, then stopped */

    TEST("engine not started: one soft notice sound, nothing else, never repeated");
    slot_fresh(&s, &snd);
    int before = total_played();
    s.car.rpm = 0; s.car.speed_kmh = 0; s.car.batt_v = 12.5f; slot_tick(&s, &snd, 3000);
    TOP(s, WARN_ENGINE_NOT_STARTED);
    CHECK(CHIMES == 1 && total_played() - before == 1 && s_looping == SOUND_NONE);
    slot_tick(&s, &snd, 120000);
    CHECK(CHIMES == 1 && total_played() - before == 1 && s_looping == SOUND_NONE);
    CHECK(!sound_slot_info(SOUND_NOTICE)->loop);

    TEST("engine not started at power-on: boot, then the notice chime instead of confirm");
    sim_power_on(&s); sim_healthy(&s);
    s.car.rpm = 0; s.car.speed_kmh = 0; s.car.coolant_c = 20; s.car.batt_v = 12.5f;
    slot_reset(&snd);
    slot_tick(&s, &snd, 8000);
    TOP(s, WARN_ENGINE_NOT_STARTED);
    CHECK(s_played[SOUND_BOOT] == 1 && CHIMES == 1 && s_played[SOUND_CONFIRM] == 0 && total_played() == 2);
    s.car.batt_v = 11.5f; slot_tick(&s, &snd, 3000); TOP(s, WARN_LOW_BATTERY);   /* low battery: its caution, as before */
    CHECK(s_played[SOUND_CAUTION] == 1 && CHIMES == 1);
    s.car.batt_v = 12.5f; slot_tick(&s, &snd, 3000); TOP(s, WARN_ENGINE_NOT_STARTED);
    CHECK(CHIMES == 1 && s_looping == SOUND_NONE);
#undef CHIMES
}

/* ------------------------------------------------------------------ 6d. master volume */

static int file_has(const char *rel, const char *what)
{
    char path[1024], buf[65536];
    const char *slash = strrchr(__FILE__, '/');
    snprintf(path, sizeof path, "%.*s/../%s", slash ? (int)(slash - __FILE__) : 1, slash ? __FILE__ : ".", rel);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    return strstr(buf, what) != NULL;
}

static void test_master_gain(void)
{
    TEST("master volume: one constant, 75 % amplitude (about -2.5 dB), integer maths without overflow");
    CHECK(SOUND_MASTER_GAIN_PCT == 75);
    CHECK(sound_master_gain(10000) == 7500 && sound_master_gain(-10000) == -7500);
    CHECK(sound_master_gain(32767) == 24575 && sound_master_gain(-32768) == -24576);
    CHECK(sound_master_gain(4 * 32767) == 98301);                /* four full-scale voices: no int32 overflow */
    CHECK(sound_master_gain(2 * 29162) == 43743);                /* overlapping peaks need the mixer clamp */
    CHECK(file_has("board/main/audio.c", "v > 32767 ? 32767 : v < -32768 ? -32768 : v") == 1);
    CHECK(file_has("sim/sim_sound.c", "v > 32767 ? 32767 : v < -32768 ? -32768 : v") == 1);

    TEST("master volume: applied on every sound path (board mixer, Mac simulator mixer, web page)");
    CHECK(file_has("board/main/audio.c", "v = sound_master_gain(v);") == 1);
    CHECK(file_has("board/main/audio.c", "AUDIO_VOLUME_PCT") == 0);
    CHECK(file_has("board/main/board_config.h", "#define AUDIO_VOLUME_PCT") == 0);
    CHECK(file_has("sim/sim_sound.c", "v = sound_master_gain(v);") == 1);
    CHECK(file_has("sim/main_sdl.c", "return SOUND_MASTER_GAIN_PCT;") == 1);
    CHECK(file_has("sim/web/shell.html", "a.volume = GAIN;") == 1);
}

/* ------------------------------------------------------------------ 6e. fault-code meanings */

static void test_dtc_table(void)
{
    char t[DTC_TEXT_MAX], small[8];
    unsigned n = dtc_count();
    TEST("fault-code table: sorted, no duplicates, every meaning decodes to plain upper-case text");
    CHECK(n > 8000);
    bool sorted = true, clean = true, sized = true;
    for (unsigned i = 0; i < n; i++) {
        if (i && dtc_code_at(i) <= dtc_code_at(i - 1)) sorted = false;
        t[0] = '\0';
        if (!dtc_lookup(dtc_code_at(i), t, sizeof t)) { clean = false; continue; }
        size_t len = strlen(t);
        if (len < 3 || len >= DTC_TEXT_MAX - 1 || t[0] == ' ' || t[len - 1] == ' ') sized = false;
        for (size_t k = 0; k < len; k++) {
            if (t[k] < 0x20 || t[k] > 0x5F) clean = false;               /* the glyphs every UI font has */
            if (t[k] == ' ' && t[k + 1] == ' ') clean = false;
        }
    }
    CHECK(sorted); CHECK(clean); CHECK(sized);
    for (unsigned i = 0; i < n; i++) {                                    /* no body or chassis codes */
        unsigned sys = dtc_code_at(i) >> 14;
        if (sys == 1 || sys == 2) { CHECK(false); break; }
    }

    TEST("fault-code table: first, last, known and missing codes");
    CHECK(dtc_lookup(dtc_code_at(0), t, sizeof t) && dtc_code_at(0) == 0x0001);
    CHECK(dtc_lookup(dtc_code_at(n - 1), t, sizeof t) && (dtc_code_at(n - 1) >> 12) == 0xC);     /* a U0 code */
    CHECK(dtc_lookup(0x0171, t, sizeof t) && strcmp(t, "SYSTEM TOO LEAN // BANK 1") == 0);
    CHECK(dtc_lookup(0x0155, t, sizeof t) && strcmp(t, "OXYGEN SENSOR HEATER // BANK 2 SENSOR 1") == 0);
    CHECK(dtc_lookup(0x1349, t, sizeof t) && strstr(t, "VVT") != NULL);
    CHECK(dtc_lookup(0xC100, t, sizeof t) && strstr(t, "LOST COMMUNICATION") != NULL);              /* U0100 */
    strcpy(t, "untouched");
    CHECK(!dtc_lookup(0x0000, t, sizeof t) && strcmp(t, "untouched") == 0);                          /* P0000 */
    CHECK(!dtc_lookup(0x1999, t, sizeof t));                                                         /* P1999 */
    CHECK(!dtc_lookup(0x4100, t, sizeof t) && !dtc_lookup(0x8100, t, sizeof t));                     /* C0100, B0100 */
    CHECK(!dtc_lookup(0xFFFF, t, sizeof t));
    CHECK(dtc_lookup(0x0171, small, sizeof small) && strlen(small) == sizeof small - 1);              /* a short buffer is safe */
}

/* ------------------------------------------------------------------ 7. scenarios */

static void test_scenarios(void)
{
    static sim_t s;
    for (int sc = 0; sc < SCN_COUNT; sc++) {
        char name[80];
        snprintf(name, sizeof name, "scenario: %s", scenario_name((scenario_t)sc));
        TEST(name);
        const warn_state_t *exp = scenario_expected((scenario_t)sc);
        warn_state_t seen[32];
        int n = 0;
        sim_power_on(&s);
        for (uint32_t t = 0; t < scenario_length_ms((scenario_t)sc); t += SIM_TICK_MS) {
            scenario_apply((scenario_t)sc, t, &s);
            sim_tick(&s, SIM_TICK_MS);
            if (n == 0 || seen[n - 1] != s.out.top) { if (n < 32) seen[n] = s.out.top; n++; }
        }
        int want = 0;
        while (exp[want] != WARN_STATE_COUNT) want++;
        bool same = n == want;
        for (int i = 0; same && i < n; i++) same = seen[i] == exp[i];
        s_checks++;
        if (!same) {
            s_fails++;
            printf("  FAIL %s\n    got:     ", name);
            for (int i = 0; i < n && i < 32; i++) printf(" %s", warn_state_id(seen[i]));
            printf("\n    expected:");
            for (int i = 0; i < want; i++) printf(" %s", warn_state_id(exp[i]));
            printf("\n");
        }
    }
}

int main(void)
{
    test_reachable();
    test_coolant();
    test_alarm_screen();
    test_voltage();
    test_revs();
    test_added_sensors();
    test_codes();
    test_priority();
    test_link();
    test_sensor_fault();
    test_boot();
    test_sounds();
    test_high_rev();
    test_engine_not_started();
    test_master_gain();
    test_dtc_table();
    test_scenarios();
    printf("%d tests, %d checks, %d failed\n", s_tests, s_checks, s_fails);
    return s_fails ? 1 : 0;
}
