/* sound.h - the sound slots. Every sound the dashboard can make is listed once, here.
 * Plain C99; no LVGL, no platform calls. The audio clips themselves are NOT in the repo:
 * each slot is an empty place for a file the owner supplies (see sounds/README.md).
 *
 *   sound_init(&ctx);
 *   every tick:  warn_update(&warn, &car, &out);  sound_update(&ctx, &out, car.now_ms);
 *
 * The rule: a sound belongs to what the driver SEES.
 *   - A state's sound plays when that state takes the screen: the first time, and again when it
 *     comes back after being off screen for more than WARN_SOUND_REANNOUNCE_MS. A rule that is
 *     true underneath a more urgent screen makes no sound until its own screen appears.
 *   - Check engine sounds when its page appears, and again for a new code while the page is up.
 *   - A repeating sound runs exactly as long as its state owns the screen.
 *   - Sounds that are due together are played one after the other, most urgent first, with
 *     WARN_SOUND_GAP_MS between them; one that has waited WARN_SOUND_STALE_MS is dropped rather
 *     than played late. A more urgent sound cuts off a less urgent one that is still playing.
 *   - "high_rev" is the one sound that belongs to no screen: a cue when the revs rise through
 *     WARN_HIGH_REV_ON_RPM. It plays at once or not at all: never over a repeating alarm, never
 *     over a state's own sound, and it does not wait in the queue.
 *   - "notice" is the soft engine-not-started chime (warn_out_t.engine_off_chime): queued once
 *     like confirm, and it stands in for a confirm that is due on the same tick.
 *   - "confirm" plays when the self-check passes on to a healthy screen, and when the last
 *     caution, alarm or stored code is gone. "link_restored" plays on the first reply.
 *   - The charging fault sounds at most once per drive (per sound_init(), i.e. per power-on):
 *     later it shows on screen without a sound, and it never brings a confirm when it clears.
 *
 * sound_update() calls the functions at the bottom, which each platform provides (the Mac
 * simulator, the web page, later the ESP32's speaker driver). With no file in a slot they do nothing.
 */
#ifndef SOUND_H
#define SOUND_H

#include "warn.h"

#ifdef __cplusplus
extern "C" {
#endif

/* X(id, name, mode, suggested length in seconds, when it plays)
 *   name   the slot; the file is sounds/<name>.wav
 *   mode   ONCE = played once from the start;  LOOP = repeated until told to stop */
#define SOUND_SLOT_TABLE(X) \
    X(BOOT,          "boot",          ONCE, 2.0f, "Power-on, as the start-up self-check begins")                              \
    X(CONFIRM,       "confirm",       ONCE, 0.5f, "Self-check passed with nothing wrong; and when the last caution, alarm or stored code is gone") \
    X(CAUTION,       "caution",       ONCE, 1.0f, "A caution takes the screen: coolant caution, charging fault, low battery, cold over-rev, intake air hot, throttle sensor, O2 sensor, fuel trim lean / rich") \
    X(WARNING,       "warning",       ONCE, 1.5f, "An alarm that sounds once takes the screen: over-voltage, misfire code")   \
    X(ALARM,         "alarm",         LOOP, 1.0f, "Coolant alarm or over-rev, repeats while it owns the screen")              \
    X(CHECK_ENGINE,  "check_engine",  ONCE, 1.5f, "The fault-code page appears; and each new stored code while it is up")     \
    X(LINK_LOST,     "link_lost",     ONCE, 1.0f, "The link-lost screen appears (adapter silent for 3 s)")                    \
    X(LINK_RESTORED, "link_restored", ONCE, 0.7f, "First reply after the link was lost")                                      \
    X(HIGH_REV,      "high_rev",      ONCE, 0.4f, "The revs rise through 4000 r/min (again only after dropping below 3700)")  \
    X(NOTICE,        "notice",        ONCE, 0.35f, "Engine not started: one soft chime when the notice first appears (again only after the engine has run)")

/* Master volume: EVERY sound path (board speaker mixer, Mac simulator mixer, web page) scales each
 * sample by SOUND_MASTER_GAIN_PCT / 100 after mixing and before clipping. 40 % amplitude is about
 * -8 dB: halving the amplitude (-6 dB) sounds clearly quieter but not half as loud; about -10 dB
 * is the usual figure for "half as loud". -8 dB sits between the two. Integer maths only:
 * the mixed sample (at most 4 voices x 32767) times 40 stays far inside int32. */
#define SOUND_MASTER_GAIN_PCT  40

static inline int32_t sound_master_gain(int32_t sample)
{
    return sample * SOUND_MASTER_GAIN_PCT / 100;
}

typedef enum {
    SOUND_NONE = -1,
#define X(id, name, mode, len, when) SOUND_##id,
    SOUND_SLOT_TABLE(X)
#undef X
    SOUND_SLOT_COUNT
} sound_slot_t;

typedef struct {
    const char *name;       /* "caution"; file sounds/caution.wav        */
    const char *file;       /* "caution.wav"                             */
    bool        loop;       /* true: repeats until sound_loop(SOUND_NONE) */
    float       seconds;    /* suggested clip length                     */
    const char *when;
} sound_slot_info_t;

const sound_slot_info_t *sound_slot_info(sound_slot_t slot);

/* Which slot a rule uses: from its sound column (NONE / ONCE / REPEAT) and its level.
 * SOUND_NONE for rules marked silent and for BOOT / NORMAL. */
sound_slot_t sound_slot_for_state(warn_state_t s);

#define SOUND_QUEUE_MAX 4

typedef struct {
    bool         started;
    warn_state_t prev_top;
    bool         prev_stale, prev_trouble;
    sound_slot_t loop;                          /* slot repeating now, or SOUND_NONE                 */
    bool         seen[WARN_STATE_COUNT];        /* the state has owned the screen at least once      */
    uint32_t     last_seen[WARN_STATE_COUNT];   /* ... and when it last did                          */
    bool         code_waiting;                  /* a new code arrived while its page was covered     */
    struct { sound_slot_t slot; uint8_t rank; uint32_t at; } queue[SOUND_QUEUE_MAX];
    uint8_t      queued;
    uint32_t     busy_until;                    /* the one-shot now playing ends here (plus the gap) */
    uint8_t      playing_rank;                  /* ... and this is how urgent it is                  */
    bool         charge_sounded;                /* the charging fault has had its one sound this drive */
} sound_ctx_t;

void sound_init(sound_ctx_t *ctx);
void sound_update(sound_ctx_t *ctx, const warn_out_t *out, uint32_t now_ms);

/* ---- provided by the platform ----------------------------------------------------------- */
void     sound_play(sound_slot_t slot);         /* play the slot's clip once, from the start; it replaces a one-shot still playing */
void     sound_loop(sound_slot_t slot);         /* repeat this slot's clip; SOUND_NONE = stop repeating */
uint32_t sound_length_ms(sound_slot_t slot);    /* how long the slot's clip really is; 0 = no clip   */

#ifdef __cplusplus
}
#endif
#endif
