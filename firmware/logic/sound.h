/* sound.h - the sound slots. Every sound the dashboard can make is listed once, here.
 * Plain C99; no LVGL, no platform calls. The audio clips themselves are NOT in the repo:
 * each slot is an empty place for a file the owner supplies (see sounds/README.md).
 *
 *   sound_init(&ctx);
 *   every tick:  warn_update(&warn, &car, &out);  sound_update(&ctx, &out);
 *
 * sound_update() decides WHAT should sound from the rule table's sound column (warn_config.h)
 * and calls the two functions at the bottom, which each platform provides (the Mac simulator,
 * the web page, later the ESP32's speaker driver). With no file in a slot they do nothing.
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
    X(CONFIRM,       "confirm",       ONCE, 0.5f, "Self-check passed; and when a caution or alarm clears back to normal")     \
    X(SPEED_CHIME,   "speed_chime",   LOOP, 1.0f, "Speed chime (105 km/h or more), repeats while it owns the screen")         \
    X(CAUTION,       "caution",       ONCE, 1.0f, "A caution starts: coolant caution, charging fault, low battery, cold over-rev, intake air hot, throttle sensor, O2 sensor, fuel trim lean / rich") \
    X(WARNING,       "warning",       ONCE, 1.5f, "An alarm that sounds once starts: over-voltage, misfire code")             \
    X(ALARM,         "alarm",         LOOP, 1.0f, "Coolant alarm or over-rev, repeats while it owns the screen")              \
    X(CHECK_ENGINE,  "check_engine",  ONCE, 1.5f, "Each stored fault code not seen before")                                   \
    X(LINK_LOST,     "link_lost",     ONCE, 1.0f, "The OBD adapter has been silent for 3 s")                                  \
    X(LINK_RESTORED, "link_restored", ONCE, 0.7f, "First reply after the link was lost")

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

typedef struct {
    bool         started;
    warn_state_t prev_top;
    bool         prev_stale;
    sound_slot_t loop;      /* slot repeating now, or SOUND_NONE */
} sound_ctx_t;

void sound_init(sound_ctx_t *ctx);
void sound_update(sound_ctx_t *ctx, const warn_out_t *out);

/* ---- provided by the platform ----------------------------------------------------------- */
void sound_play(sound_slot_t slot);     /* play the slot's clip once, from the start             */
void sound_loop(sound_slot_t slot);     /* repeat this slot's clip; SOUND_NONE = stop repeating  */

#ifdef __cplusplus
}
#endif
#endif
