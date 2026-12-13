/* warn_config.h - EVERY number the warning logic uses lives in this one file:
 * thresholds, hysteresis clear-points, hold times, levels, priorities, sound yes/no.
 * The table in README.md ("Warning rules") mirrors this file; change both together
 * (`build/sim/dash_rules` prints the priority, level, hold and sound columns).
 *
 * The 2AZ-FE figures are starting values from docs/RESEARCH-2026-11-10.md and are not
 * verified on the car. Tune here, nowhere else.
 */
#ifndef WARN_CONFIG_H
#define WARN_CONFIG_H

/* ---- engine running / stopped ------------------------------------------------- */
#define WARN_ENGINE_RUN_RPM          500.0f   /* above: engine counts as running            */
#define WARN_ENGINE_OFF_RPM           50.0f   /* below: engine counts as stopped            */

/* ---- coolant -------------------------------------------------------------------- */
#define WARN_COOLANT_ALARM_ON_C      110.0f   /* alarm at or above                          */
#define WARN_COOLANT_ALARM_OFF_C     107.0f   /* alarm clears below                         */
#define WARN_COOLANT_CAUTION_ON_C    105.0f   /* caution at or above                        */
#define WARN_COOLANT_CAUTION_OFF_C   102.0f   /* caution clears below                       */
#define WARN_COLD_BELOW_C             60.0f   /* engine cold below                          */
#define WARN_COLD_CLEAR_C             62.0f   /* cold clears at or above                    */
#define WARN_COLD_REV_ON_RPM        3000.0f   /* cold over-rev above                        */
#define WARN_COLD_REV_OFF_RPM       2800.0f   /* cold over-rev clears below                 */
#define WARN_WARM_C                   70.0f   /* closed-loop checks (trim, O2) need this    */

/* ---- battery / charging ---------------------------------------------------------- */
#define WARN_OVERVOLT_ON_V            15.0f   /* alarm above                                */
#define WARN_OVERVOLT_OFF_V           14.8f   /* clears at or below                         */
/* CHARGING FAULT, the two numbers to tune (from the trip log, tools/triplog_decode.py):
 * with the engine running, the voltage must stay below WARN_CHARGE_ON_V for WARN_CHARGE_HOLD_MS
 * without a break. A working alternator keeps this car above that even at idle with the air
 * conditioning on (12.7 to 12.8 V seen on the adapter, which may read a little low); a dead one
 * leaves the battery at 12.5 V or less and falling. Clears as soon as the voltage is back at or
 * above the limit, or the engine stops. Sounds at most once per drive (firmware/logic/sound.c);
 * after that it only shows on screen while it holds. */
#define WARN_CHARGE_ON_V              12.6f   /* engine running and below: not charging     */
#define WARN_CHARGE_HOLD_MS          60000u   /* ... for this long in a row                 */
#define WARN_CHARGE_OFF_RPM          400.0f   /* clears when the engine has stopped         */
#define WARN_LOWBATT_ON_V             11.8f   /* engine off and below                       */
#define WARN_LOWBATT_OFF_V            12.0f   /* clears at or above (or engine started)     */

/* ---- engine speed ------------------------------------------------------------------ */
#define WARN_OVERREV_ON_RPM         6000.0f   /* alarm above                                */
#define WARN_OVERREV_OFF_RPM        5800.0f   /* clears below                               */
#define WARN_HIGH_REV_ON_RPM        4000.0f   /* high revs: a sound cue when the revs rise
                                                 through this (not a screen, not a level)   */
#define WARN_HIGH_REV_REARM_RPM     3700.0f   /* ... and it can sound again once they have
                                                 been below this                            */

/* ---- intake air --------------------------------------------------------------------- */
#define WARN_IAT_ON_C                 70.0f   /* caution at or above                        */
#define WARN_IAT_OFF_C                65.0f   /* clears below                               */

/* ---- fuel trim (short-term + long-term, bank 1) -------------------------------------- */
#define WARN_TRIM_LEAN_ON_PCT         25.0f   /* lean at or above  (+ = ECU adding fuel)    */
#define WARN_TRIM_LEAN_OFF_PCT        20.0f   /* clears below                               */
#define WARN_TRIM_RICH_ON_PCT        -25.0f   /* rich at or below                           */
#define WARN_TRIM_RICH_OFF_PCT       -20.0f   /* clears above                               */

/* ---- throttle position sensor --------------------------------------------------------- */
#define WARN_TPS_MIN_PCT               1.0f   /* below: open/short circuit                  */
#define WARN_TPS_MAX_PCT              99.0f   /* above: open/short circuit                  */

/* ---- oxygen sensor ---------------------------------------------------------------------- */
#define WARN_O2_MID_V                 0.45f   /* a healthy sensor keeps crossing this       */

/* ---- vehicle speed ------------------------------------------------------------------------ */
#define WARN_IDLE_MOVING_KMH           3.0f   /* long idle clears at or above               */
#define WARN_IDLE_STOPPED_KMH          1.0f   /* long idle counts while below               */

/* ---- misfire codes (4-cylinder engine: P0300 random, P0301..P0304) ------------------------- */
#define WARN_MISFIRE_DTC_FIRST      0x0300
#define WARN_MISFIRE_DTC_LAST       0x0304

/* ---- plausibility window of each value (outside = sensor fault, not a real reading) -------- */
#define WARN_PLAUS_RPM_MAX          8000.0f
#define WARN_PLAUS_SPEED_MAX         220.0f
#define WARN_PLAUS_COOLANT_MIN       -39.0f   /* -40 = open circuit on PID 05               */
#define WARN_PLAUS_COOLANT_MAX       140.0f   /* 215 = short circuit                        */
#define WARN_PLAUS_BATT_MIN            6.0f
#define WARN_PLAUS_BATT_MAX           18.5f
#define WARN_PLAUS_IAT_MIN           -39.0f
#define WARN_PLAUS_IAT_MAX           140.0f
#define WARN_PLAUS_TRIM_ABS           99.0f
#define WARN_PLAUS_O2_MAX             1.25f

/* ---- times ----------------------------------------------------------------------------------- */
#define WARN_LINK_TIMEOUT_MS         3000u    /* no reply for this long = link lost         */
#define WARN_FIELD_DEAD_MS           2000u    /* a value missing this long = sensor fault;
                                                 shorter drop-outs freeze the rules that use it */
#define WARN_BOOT_MIN_MS             3000u    /* boot screen stays at least this long       */
#define WARN_BOOT_DONE_HOLD_MS        800u    /* ... and this long after the last check     */
#define WARN_BOOT_TIMEOUT_MS        20000u    /* self-check gives up; faults take over      */
#define WARN_HIGH_REV_FLASH_MS         400u    /* high revs: the r/min numeral goes off-white
                                                 for this long                              */
#define WARN_DTC_PAGE_MS             4000u    /* check-engine page: time per code           */
#define WARN_DTC_SHOW_MIN_MS        10000u    /* the page stays this long on screen, or one
                                                 turn through every code if that is longer;
                                                 then the driving screen comes back         */

/* ---- sounds (firmware/logic/sound.c) ---------------------------------------------------------- */
#define WARN_SOUND_REANNOUNCE_MS     5000u    /* a state that takes the screen back sounds
                                                 again if it was off screen longer than this */
#define WARN_SOUND_GAP_MS             150u    /* pause between two sounds that are due together */
#define WARN_SOUND_STALE_MS          2000u    /* a sound that has waited this long is dropped */

/* ---- the rule table ------------------------------------------------------------------------------
 * X(id, priority, level, sound, hold_ms, name)
 *   priority  lowest number owns the screen (alarm > caution > info).  LINK_LOST is a layer:
 *             while it is active nothing else is judged and it owns the screen (priority 0).
 *   level     ALARM / CAUTION / INFO
 *   sound     NONE / ONCE (when the state takes the screen, and again if it comes back after being
 *             covered for WARN_SOUND_REANNOUNCE_MS; check engine also for each new code) /
 *             REPEAT (for as long as the state owns the screen)
 *   hold_ms   how long the entry condition must hold before the state starts
 *
 * ENGINE_NOT_STARTED is a calm notice, not a warning: link up, r/min below WARN_ENGINE_OFF_RPM.
 * Its sound column is NONE because it has no state sound; instead it gives one soft chime (slot
 * "notice", warn_out_t.engine_off_chime) the first time it takes the screen after power-on or
 * after the engine was last seen running, never again while it lasts. Under 11.8 V the
 * LOW_BATTERY caution outranks it and shows exactly as before.
 */
#define WARN_RULE_TABLE(X) \
    X(LINK_LOST,        0, CAUTION, ONCE,        0u, "Link lost")               \
    X(COOLANT_ALARM,    1, ALARM,   REPEAT,   2000u, "Coolant alarm")           \
    X(OVER_VOLTAGE,     2, ALARM,   ONCE,     2000u, "Over-voltage")            \
    X(OVER_REV,         3, ALARM,   REPEAT,      0u, "Over-rev")                \
    X(MISFIRE,          4, ALARM,   ONCE,        0u, "Misfire code")            \
    X(COOLANT_CAUTION,  5, CAUTION, ONCE,     2000u, "Coolant caution")         \
    X(CHARGING_FAULT,   6, CAUTION, ONCE, WARN_CHARGE_HOLD_MS, "Charging fault")   \
    X(LOW_BATTERY,      7, CAUTION, ONCE,     2000u, "Low battery, engine off") \
    X(COLD_OVER_REV,    8, CAUTION, ONCE,     1000u, "Cold engine over-rev")    \
    X(IAT_HIGH,         9, CAUTION, ONCE,     5000u, "Intake air hot")          \
    X(TPS_FAULT,       10, CAUTION, ONCE,     2000u, "Throttle sensor fault")   \
    X(O2_SENSOR_FAULT, 11, CAUTION, ONCE,    90000u, "O2 sensor not switching") \
    X(FUEL_TRIM_LEAN,  12, CAUTION, ONCE,    10000u, "Fuel trim lean")          \
    X(FUEL_TRIM_RICH,  13, CAUTION, ONCE,    10000u, "Fuel trim rich")          \
    X(CHECK_ENGINE,    14, CAUTION, ONCE,        0u, "Check engine")            \
    X(SENSOR_FAULT,    15, CAUTION, NONE,        0u, "Sensor fault")            \
    X(ENGINE_NOT_STARTED, 16, INFO, NONE,     1000u, "Engine not started")      \
    X(CODES_STORED,    17, INFO,    NONE,        0u, "Fault codes stored")      \
    X(PENDING_CODES,   18, INFO,    NONE,        0u, "Pending fault codes")     \
    X(ENGINE_COLD,     19, INFO,    NONE,        0u, "Engine cold")             \
    X(LONG_IDLE,       20, INFO,    NONE,   600000u, "Long idle")

#endif
