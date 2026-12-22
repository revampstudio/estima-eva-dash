/* warn.h - the warning state machine. Written once, used by the simulator, the unit
 * tests and (later) the ESP32 firmware. Plain C99; no LVGL, no platform calls.
 *
 *   warn_init(&ctx);
 *   every tick:  warn_update(&ctx, &car, &out);   then draw from `out`.
 */
#ifndef WARN_H
#define WARN_H

#include "car_data.h"
#include "warn_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { WARN_LEVEL_NONE = 0, WARN_LEVEL_INFO, WARN_LEVEL_CAUTION, WARN_LEVEL_ALARM } warn_level_t;
typedef enum { WARN_SOUND_NONE = 0, WARN_SOUND_ONCE, WARN_SOUND_REPEAT } warn_sound_t;

typedef enum {
    WARN_BOOT = 0,          /* start-up self-check                         */
    WARN_NORMAL,            /* nothing to report                           */
#define X(id, prio, level, sound, hold, name) WARN_##id,
    WARN_RULE_TABLE(X)
#undef X
    WARN_STATE_COUNT
} warn_state_t;

#define WARN_BOOT_CHECKS 7  /* display, K-line init, ECU link, coolant, rpm, speed, battery */

typedef struct {
    const char  *id;        /* "COOLANT_ALARM"                             */
    const char  *name;      /* "Coolant alarm"                             */
    uint8_t      priority;
    warn_level_t level;
    warn_sound_t sound;
    uint32_t     hold_ms;
} warn_rule_info_t;

typedef struct {
    warn_state_t top;           /* the state that owns the screen                                  */
    warn_level_t level;         /* its level                                                       */
    bool         alarm_screen;  /* full red layout, independent of severity and sound */
    uint32_t     active;        /* bit (1 << warn_state_t) for every state that is active          */
    uint8_t      new_codes;     /* stored fault codes seen for the first time on this tick         */
    uint32_t     codes_shown_ms;/* how long the check-engine page has been on screen this showing   */
    warn_state_t sound_loop;    /* state whose sound should be repeating now, or WARN_NORMAL       */
    bool         stale;         /* link lost: every value on screen is the last known one          */
    uint16_t     missing;       /* CAR_F_*: supported but no valid, plausible reading right now    */
    uint16_t     dead;          /* CAR_F_*: missing for WARN_FIELD_DEAD_MS or longer               */
    uint32_t     link_lost_ms;  /* how long the link has been silent                               */
    uint32_t     idle_ms;       /* how long the car has been idling at a standstill                */
    uint8_t      boot_ok;       /* 0..WARN_BOOT_CHECKS start-up checks passed, in order            */
    uint16_t     misfire_code;  /* first misfire code found, 0 if none                             */
    uint16_t     pending_code;  /* first pending code that is not also stored, 0 if none           */
    uint8_t      pending_new;   /* how many such codes                                             */
    bool         high_rev;      /* this tick the revs rose through WARN_HIGH_REV_ON_RPM: a sound
                                   cue only. Never set during the self-check, with the link lost,
                                   or while over-rev or cold engine over-rev is on or building up   */
    bool         high_rev_flash;/* ... and for WARN_HIGH_REV_FLASH_MS after it (r/min numeral accent) */
    bool         engine_off_chime;/* this tick ENGINE_NOT_STARTED took the screen and the chime is
                                   armed: one soft "notice" sound. Armed at power-on and again each
                                   time the engine is seen running; spent when it fires, so it never
                                   repeats while the engine stays off (not after a lost link, not
                                   after another screen covered the notice)                         */
} warn_out_t;

typedef struct {
    bool     booted;
    uint32_t boot_all_ok_ms;    /* when the last boot check passed; 0 = not yet                    */
    bool     boot_all_ok;
    bool     bad[CAR_FIELD_COUNT];
    uint32_t bad_since[CAR_FIELD_COUNT];
    struct { bool active, timing; uint32_t since, flash_left_ms; } rule[WARN_STATE_COUNT];
    int8_t   o2_side;           /* -1 unknown, 0 lean side, 1 rich side                            */
    uint16_t seen_dtc[CAR_DTC_MAX];
    uint8_t  seen_count;
    bool     idle_timing;
    uint32_t idle_since;
    uint32_t codes_left_ms;     /* check-engine page: screen time still owed                       */
    uint32_t codes_shown_ms;    /* ... and screen time had in this showing                         */
    bool     codes_request;     /* warn_show_codes() was called                                    */
    warn_state_t prev_top;
    uint32_t prev_now;
    bool     rev_judged;        /* high revs: the last tick had a usable r/min reading             */
    bool     rev_above;         /* ... and the revs are above the mark (not yet back under re-arm) */
    bool     rev_flash;
    uint32_t rev_fired_ms;
    bool     chime_spent;       /* engine-not-started chime has played since the engine last ran   */
} warn_ctx_t;

void warn_init(warn_ctx_t *ctx);
void warn_update(warn_ctx_t *ctx, const car_data_t *car, warn_out_t *out);

/* Bring the full-screen fault-code page back (a touch, a button, a key). It shows as after a new
 * code: one turn through the codes, at least WARN_DTC_SHOW_MIN_MS. Does nothing with no codes stored. */
void warn_show_codes(warn_ctx_t *ctx);

/* Static facts about a state (NULL for BOOT / NORMAL, which are not rules). */
const warn_rule_info_t *warn_rule_info(warn_state_t s);
const char *warn_state_id(warn_state_t s);      /* "BOOT", "NORMAL", "COOLANT_ALARM", ... */
const char *warn_level_name(warn_level_t l);

/* True when the value is supported, fresh and inside its plausibility window. */
bool warn_field_ok(const car_data_t *car, unsigned field_bit);

static inline bool warn_is_active(const warn_out_t *o, warn_state_t s) { return (o->active >> s) & 1u; }

#ifdef __cplusplus
}
#endif
#endif
