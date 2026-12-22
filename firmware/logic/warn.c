/* warn.c - the warning state machine. See warn.h / warn_config.h. */
#include "warn.h"

#include <string.h>

/* ------------------------------------------------------------------ static tables */

static const warn_rule_info_t s_rules[WARN_STATE_COUNT] = {
    [WARN_BOOT]   = { "BOOT",   "Start-up self-check", 0, WARN_LEVEL_NONE, WARN_SOUND_NONE, 0 },
    [WARN_NORMAL] = { "NORMAL", "Normal driving",      0, WARN_LEVEL_NONE, WARN_SOUND_NONE, 0 },
#define X(id, prio, level, sound, hold, name) \
    [WARN_##id] = { #id, name, prio, WARN_LEVEL_##level, WARN_SOUND_##sound, hold },
    WARN_RULE_TABLE(X)
#undef X
};

const warn_rule_info_t *warn_rule_info(warn_state_t s)
{
    if (s <= WARN_NORMAL || s >= WARN_STATE_COUNT) return NULL;
    return &s_rules[s];
}

const char *warn_state_id(warn_state_t s)
{
    return s < WARN_STATE_COUNT ? s_rules[s].id : "?";
}

const char *warn_level_name(warn_level_t l)
{
    switch (l) {
        case WARN_LEVEL_ALARM:   return "Alarm";
        case WARN_LEVEL_CAUTION: return "Caution";
        case WARN_LEVEL_INFO:    return "Info";
        default:                 return "-";
    }
}

void car_dtc_to_text(uint16_t code, char out[6])
{
    static const char sys[4] = { 'P', 'C', 'B', 'U' };
    static const char hex[] = "0123456789ABCDEF";
    out[0] = sys[(code >> 14) & 3];
    out[1] = hex[(code >> 12) & 3];
    out[2] = hex[(code >> 8) & 15];
    out[3] = hex[(code >> 4) & 15];
    out[4] = hex[code & 15];
    out[5] = '\0';
}

/* ------------------------------------------------------------------ field checks */

static bool plausible(const car_data_t *c, unsigned bit)
{
    switch (bit) {
        case CAR_F_RPM:      return c->rpm >= 0.0f && c->rpm <= WARN_PLAUS_RPM_MAX;
        case CAR_F_SPEED:    return c->speed_kmh >= 0.0f && c->speed_kmh <= WARN_PLAUS_SPEED_MAX;
        case CAR_F_COOLANT:  return c->coolant_c >= WARN_PLAUS_COOLANT_MIN && c->coolant_c <= WARN_PLAUS_COOLANT_MAX;
        case CAR_F_BATT:     return c->batt_v >= WARN_PLAUS_BATT_MIN && c->batt_v <= WARN_PLAUS_BATT_MAX;
        case CAR_F_IAT:      return c->iat_c >= WARN_PLAUS_IAT_MIN && c->iat_c <= WARN_PLAUS_IAT_MAX;
        case CAR_F_THROTTLE: return c->throttle_pct >= WARN_TPS_MIN_PCT && c->throttle_pct <= WARN_TPS_MAX_PCT;
        case CAR_F_STFT:     return c->stft_pct >= -WARN_PLAUS_TRIM_ABS && c->stft_pct <= WARN_PLAUS_TRIM_ABS;
        case CAR_F_LTFT:     return c->ltft_pct >= -WARN_PLAUS_TRIM_ABS && c->ltft_pct <= WARN_PLAUS_TRIM_ABS;
        case CAR_F_O2:       return c->o2_v >= 0.0f && c->o2_v <= WARN_PLAUS_O2_MAX;
        default:             return false;
    }
}

bool warn_field_ok(const car_data_t *car, unsigned bit)
{
    return (car->supported & bit) && (car->valid & bit) && plausible(car, bit);
}

/* A value is OK, briefly missing (rules that need it freeze), dead (rules clear, sensor
 * fault shows) or simply not offered by this ECU (rules that need it never fire). */
typedef enum { F_OK, F_GLITCH, F_DEAD, F_ABSENT } fstate_t;

static int bit_index(unsigned bit)
{
    int i = 0;
    while (bit > 1u) { bit >>= 1; i++; }
    return i;
}

static fstate_t fstate(const warn_ctx_t *ctx, const car_data_t *c, unsigned bit)
{
    int i = bit_index(bit);
    if (!(c->supported & bit)) return F_ABSENT;
    if (!ctx->bad[i]) return F_OK;
    return (uint32_t)(c->now_ms - ctx->bad_since[i]) >= WARN_FIELD_DEAD_MS ? F_DEAD : F_GLITCH;
}

/* ------------------------------------------------------------------ rule conditions */

typedef enum { EV_ON, EV_OFF, EV_KEEP, EV_FREEZE } ev_t;

#define NEED(bit) do { \
        fstate_t fs_ = fstate(ctx, c, (bit)); \
        if (fs_ == F_GLITCH) return EV_FREEZE; \
        if (fs_ != F_OK) return EV_OFF; \
    } while (0)

static bool is_misfire(uint16_t code)
{
    return code >= WARN_MISFIRE_DTC_FIRST && code <= WARN_MISFIRE_DTC_LAST;
}

static uint16_t find_misfire(const car_data_t *c)
{
    for (uint8_t i = 0; i < c->dtc_count && i < CAR_DTC_MAX; i++) if (is_misfire(c->dtc[i])) return c->dtc[i];
    for (uint8_t i = 0; i < c->pending_count && i < CAR_DTC_MAX; i++) if (is_misfire(c->pending[i])) return c->pending[i];
    return 0;
}

static bool is_stored(const car_data_t *c, uint16_t code)
{
    for (uint8_t i = 0; i < c->dtc_count && i < CAR_DTC_MAX; i++) if (c->dtc[i] == code) return true;
    return false;
}

/* Pending codes that are not already stored (stored ones belong to check engine). */
static uint8_t count_pending_new(const car_data_t *c, uint16_t *first)
{
    uint8_t n = 0;
    *first = 0;
    for (uint8_t i = 0; i < c->pending_count && i < CAR_DTC_MAX; i++) {
        if (!is_stored(c, c->pending[i])) {
            if (n == 0) *first = c->pending[i];
            n++;
        }
    }
    return n;
}

static ev_t eval(warn_ctx_t *ctx, const car_data_t *c, warn_state_t s)
{
    switch (s) {
        case WARN_COOLANT_ALARM:
            NEED(CAR_F_COOLANT);
            if (c->coolant_c >= WARN_COOLANT_ALARM_ON_C) return EV_ON;
            if (c->coolant_c < WARN_COOLANT_ALARM_OFF_C) return EV_OFF;
            return EV_KEEP;

        case WARN_COOLANT_CAUTION:
            NEED(CAR_F_COOLANT);
            if (c->coolant_c >= WARN_COOLANT_CAUTION_ON_C) return EV_ON;
            if (c->coolant_c < WARN_COOLANT_CAUTION_OFF_C) return EV_OFF;
            return EV_KEEP;

        case WARN_OVER_VOLTAGE:
            NEED(CAR_F_BATT);
            if (c->batt_v > WARN_OVERVOLT_ON_V) return EV_ON;
            if (c->batt_v <= WARN_OVERVOLT_OFF_V) return EV_OFF;
            return EV_KEEP;

        case WARN_OVER_REV:
            NEED(CAR_F_RPM);
            if (c->rpm > WARN_OVERREV_ON_RPM) return EV_ON;
            if (c->rpm < WARN_OVERREV_OFF_RPM) return EV_OFF;
            return EV_KEEP;

        case WARN_MISFIRE:
            return find_misfire(c) ? EV_ON : EV_OFF;

        case WARN_CHARGING_FAULT:
            NEED(CAR_F_RPM); NEED(CAR_F_BATT);
            if (c->batt_v >= WARN_CHARGE_ON_V) return EV_OFF;
            if (c->rpm <= WARN_CHARGE_OFF_RPM) {
                /* engine stopped. If the battery is already under the low-battery limit, hand over
                 * to that state directly instead of showing "all normal" during its hold time. */
                bool handover = c->batt_v < WARN_LOWBATT_ON_V && !ctx->rule[WARN_LOW_BATTERY].active;
                return handover ? EV_KEEP : EV_OFF;
            }
            if (c->rpm > WARN_ENGINE_RUN_RPM && c->batt_v < WARN_CHARGE_ON_V) return EV_ON;
            return EV_KEEP;

        case WARN_LOW_BATTERY:
            NEED(CAR_F_RPM); NEED(CAR_F_BATT);
            if (c->rpm > WARN_ENGINE_RUN_RPM) return EV_OFF;
            if (c->batt_v >= WARN_LOWBATT_OFF_V) return EV_OFF;
            if (c->rpm < WARN_ENGINE_OFF_RPM && c->batt_v < WARN_LOWBATT_ON_V) return EV_ON;
            return EV_KEEP;

        case WARN_COLD_OVER_REV:
            NEED(CAR_F_RPM); NEED(CAR_F_COOLANT);
            if (c->coolant_c >= WARN_COLD_CLEAR_C) return EV_OFF;
            if (c->rpm < WARN_COLD_REV_OFF_RPM) return EV_OFF;
            if (c->coolant_c < WARN_COLD_BELOW_C && c->rpm > WARN_COLD_REV_ON_RPM) return EV_ON;
            return EV_KEEP;

        case WARN_TPS_FAULT:
            /* The throttle value itself is the subject: missing or out of range IS the fault. */
            if (!(c->supported & CAR_F_THROTTLE)) return EV_OFF;
            return warn_field_ok(c, CAR_F_THROTTLE) ? EV_OFF : EV_ON;

        case WARN_O2_SENSOR_FAULT: {
            NEED(CAR_F_RPM); NEED(CAR_F_COOLANT); NEED(CAR_F_O2);
            if (c->rpm < WARN_ENGINE_RUN_RPM || c->coolant_c < WARN_WARM_C) { ctx->o2_side = -1; return EV_OFF; }
            int8_t side = c->o2_v > WARN_O2_MID_V ? 1 : 0;
            if (side != ctx->o2_side) { ctx->o2_side = side; return EV_OFF; }   /* it switched: healthy */
            return EV_ON;                                                        /* still on the same side */
        }

        case WARN_FUEL_TRIM_LEAN:
        case WARN_FUEL_TRIM_RICH: {
            NEED(CAR_F_RPM); NEED(CAR_F_COOLANT); NEED(CAR_F_STFT); NEED(CAR_F_LTFT);
            if (c->rpm < WARN_ENGINE_RUN_RPM || c->coolant_c < WARN_WARM_C) return EV_OFF;
            float total = c->stft_pct + c->ltft_pct;
            if (s == WARN_FUEL_TRIM_LEAN) {
                if (total >= WARN_TRIM_LEAN_ON_PCT) return EV_ON;
                if (total < WARN_TRIM_LEAN_OFF_PCT) return EV_OFF;
            } else {
                if (total <= WARN_TRIM_RICH_ON_PCT) return EV_ON;
                if (total > WARN_TRIM_RICH_OFF_PCT) return EV_OFF;
            }
            return EV_KEEP;
        }

        case WARN_CHECK_ENGINE:     /* the full-screen page: only while it is owed screen time */
            return c->dtc_count > 0 && ctx->codes_left_ms > 0 ? EV_ON : EV_OFF;

        case WARN_CODES_STORED:     /* the reminder on the driving screen: for as long as a code is stored */
            return c->dtc_count > 0 ? EV_ON : EV_OFF;

        case WARN_SENSOR_FAULT: {
            bool glitch = false;
            for (unsigned bit = 1u; bit < (1u << CAR_FIELD_COUNT); bit <<= 1) {
                if (!(bit & CAR_F_TILES)) continue;
                fstate_t fs = fstate(ctx, c, bit);
                if (fs == F_DEAD) return EV_ON;
                if (fs == F_GLITCH) glitch = true;
            }
            return glitch ? EV_KEEP : EV_OFF;
        }

        case WARN_PENDING_CODES: {
            uint16_t first;
            return count_pending_new(c, &first) ? EV_ON : EV_OFF;
        }

        case WARN_ENGINE_COLD:
            NEED(CAR_F_RPM); NEED(CAR_F_COOLANT);
            if (c->rpm < WARN_ENGINE_OFF_RPM) return EV_OFF;
            if (c->coolant_c >= WARN_COLD_CLEAR_C) return EV_OFF;
            if (c->rpm > WARN_ENGINE_RUN_RPM && c->coolant_c < WARN_COLD_BELOW_C) return EV_ON;
            return EV_KEEP;

        case WARN_ENGINE_NOT_STARTED:   /* a notice: link up and the engine is not turning */
            NEED(CAR_F_RPM);
            if (c->rpm > WARN_ENGINE_RUN_RPM) return EV_OFF;
            if (c->rpm < WARN_ENGINE_OFF_RPM) return EV_ON;
            return EV_KEEP;

        case WARN_LONG_IDLE:
            NEED(CAR_F_RPM); NEED(CAR_F_SPEED);
            if (c->rpm < WARN_ENGINE_OFF_RPM) return EV_OFF;
            if (c->speed_kmh >= WARN_IDLE_MOVING_KMH) return EV_OFF;
            if (c->rpm > WARN_ENGINE_RUN_RPM && c->speed_kmh < WARN_IDLE_STOPPED_KMH) return EV_ON;
            return EV_KEEP;

        default:
            return EV_OFF;
    }
}

/* ------------------------------------------------------------------ boot self-check */

static uint8_t boot_checks_ok(const car_data_t *c)
{
    const bool ok[WARN_BOOT_CHECKS] = {
        true,                                   /* display: we are drawing            */
        c->link_stage >= CAR_LINK_BUS,          /* K-line 5-baud init                 */
        c->link_stage >= CAR_LINK_ECU,          /* ECU link                           */
        warn_field_ok(c, CAR_F_COOLANT),
        warn_field_ok(c, CAR_F_RPM),
        warn_field_ok(c, CAR_F_SPEED),
        warn_field_ok(c, CAR_F_BATT),
    };
    uint8_t n = 0;
    while (n < WARN_BOOT_CHECKS && ok[n]) n++;  /* shown in order: count the leading passes */
    return n;
}

/* ------------------------------------------------------------------ public */

void warn_init(warn_ctx_t *ctx)
{
    memset(ctx, 0, sizeof *ctx);
    ctx->o2_side = -1;
    for (int s = WARN_NORMAL + 1; s < WARN_STATE_COUNT; s++)
        if (s_rules[s].level == WARN_LEVEL_CAUTION && s != WARN_CHECK_ENGINE)
            ctx->rule[s].flash_left_ms = WARN_CAUTION_FLASH_MS;
}

static bool seen_before(const warn_ctx_t *ctx, uint16_t code)
{
    for (uint8_t i = 0; i < ctx->seen_count; i++) if (ctx->seen_dtc[i] == code) return true;
    return false;
}

void warn_show_codes(warn_ctx_t *ctx)
{
    ctx->codes_request = true;
}

/* the check-engine page is owed one turn through the codes, and not less than the minimum */
static void codes_show(warn_ctx_t *ctx, const car_data_t *c)
{
    uint32_t turn = (uint32_t)(c->dtc_count > CAR_DTC_MAX ? CAR_DTC_MAX : c->dtc_count) * WARN_DTC_PAGE_MS;
    ctx->codes_left_ms = turn > WARN_DTC_SHOW_MIN_MS ? turn : WARN_DTC_SHOW_MIN_MS;
    ctx->codes_shown_ms = 0;
}

void warn_update(warn_ctx_t *ctx, const car_data_t *c, warn_out_t *out)
{
    const uint32_t now = c->now_ms;
    const uint32_t dt = (uint32_t)(now - ctx->prev_now);
    memset(out, 0, sizeof *out);
    out->sound_loop = WARN_NORMAL;
    ctx->prev_now = now;

    /* Charge only the visible caution. A higher priority alert pauses the intro. */
    uint32_t *left = &ctx->rule[ctx->prev_top].flash_left_ms;
    *left -= dt < *left ? dt : *left;

    /* the check-engine page uses up its time only while it is the screen the driver sees */
    if (ctx->prev_top == WARN_CHECK_ENGINE) {
        ctx->codes_left_ms -= dt < ctx->codes_left_ms ? dt : ctx->codes_left_ms;
        ctx->codes_shown_ms += dt;
    }

    /* --- 1. start-up self-check owns the screen until it passes or times out ---------- */
    out->boot_ok = boot_checks_ok(c);
    if (!ctx->booted) {
        if (out->boot_ok == WARN_BOOT_CHECKS) {
            if (!ctx->boot_all_ok) { ctx->boot_all_ok = true; ctx->boot_all_ok_ms = now; }
        } else {
            ctx->boot_all_ok = false;
        }
        bool passed = ctx->boot_all_ok && now >= WARN_BOOT_MIN_MS &&
                      (uint32_t)(now - ctx->boot_all_ok_ms) >= WARN_BOOT_DONE_HOLD_MS;
        if (passed || now >= WARN_BOOT_TIMEOUT_MS) {
            ctx->booted = true;
        } else {
            out->top = WARN_BOOT;
            out->level = WARN_LEVEL_NONE;
            out->active = 1u << WARN_BOOT;
            ctx->prev_top = WARN_BOOT;
            ctx->codes_request = false;
            return;
        }
    }

    /* --- 2. link: while it is silent nothing else can be judged ------------------------ */
    uint32_t silent = (uint32_t)(now - c->last_rx_ms);
    bool lost = c->link_stage < CAR_LINK_ECU || silent >= WARN_LINK_TIMEOUT_MS;
    bool was_lost = ctx->rule[WARN_LINK_LOST].active;
    ctx->rule[WARN_LINK_LOST].active = lost;

    if (!lost) {
        /* --- 2b. stored fault codes: a code not seen before, or a request, puts the page up ---- */
        for (uint8_t i = 0; i < c->dtc_count && i < CAR_DTC_MAX; i++) {
            if (!seen_before(ctx, c->dtc[i])) {
                if (ctx->seen_count < CAR_DTC_MAX) ctx->seen_dtc[ctx->seen_count++] = c->dtc[i];
                out->new_codes++;
            }
        }
        if (c->dtc_count == 0) { ctx->seen_count = 0; ctx->codes_left_ms = 0; }
        else if (out->new_codes || ctx->codes_request) codes_show(ctx, c);
        ctx->codes_request = false;

        /* --- 3. which values are missing, and for how long ----------------------------- */
        for (int i = 0; i < CAR_FIELD_COUNT; i++) {
            unsigned bit = 1u << i;
            bool bad = (c->supported & bit) && !warn_field_ok(c, bit);
            if (bad && (!ctx->bad[i] || was_lost)) ctx->bad_since[i] = now;
            ctx->bad[i] = bad;
        }

        /* --- 4. every rule: threshold, hysteresis, hold time --------------------------- */
        for (int s = WARN_NORMAL + 1; s < WARN_STATE_COUNT; s++) {
            if (s == WARN_LINK_LOST) continue;
            ev_t ev = eval(ctx, c, (warn_state_t)s);
            switch (ev) {
                case EV_ON:
                    if (!ctx->rule[s].active) {
                        if (!ctx->rule[s].timing) { ctx->rule[s].timing = true; ctx->rule[s].since = now; }
                        uint32_t hold = s_rules[s].hold_ms;
                        /* the self-check has just watched the engine stand still for 3 s or more:
                         * the notice takes over from the boot screen directly */
                        if (s == WARN_ENGINE_NOT_STARTED && ctx->prev_top == WARN_BOOT) hold = 0;
                        if ((uint32_t)(now - ctx->rule[s].since) >= hold) {
                            ctx->rule[s].active = true;
                            ctx->rule[s].timing = false;
                        }
                    }
                    break;
                case EV_OFF:
                    ctx->rule[s].active = false;
                    ctx->rule[s].timing = false;
                    break;
                case EV_KEEP:       /* between the on and off points: no change, entry timer restarts */
                case EV_FREEZE:     /* input briefly missing: no change                               */
                    ctx->rule[s].timing = false;
                    break;
            }
        }

        /* --- 4b. high revs: a sound cue each time the revs rise through the mark. Not a state: it
         * never owns the screen and has no level. A reading that turns up already above the mark
         * (after the self-check, a lost link or a missing value) is not a rise and makes no sound. */
        if (fstate(ctx, c, CAR_F_RPM) == F_OK) {
            if (!ctx->rev_judged) {
                ctx->rev_above = c->rpm >= WARN_HIGH_REV_ON_RPM;
            } else if (!ctx->rev_above && c->rpm >= WARN_HIGH_REV_ON_RPM) {
                ctx->rev_above = true;
                const bool cold_rev = ctx->rule[WARN_COLD_OVER_REV].active || ctx->rule[WARN_COLD_OVER_REV].timing;
                if (!ctx->rule[WARN_OVER_REV].active && !cold_rev) {
                    out->high_rev = true;
                    ctx->rev_flash = true;
                    ctx->rev_fired_ms = now;
                }
            } else if (ctx->rev_above && c->rpm < WARN_HIGH_REV_REARM_RPM) {
                ctx->rev_above = false;
            }
            ctx->rev_judged = true;
        } else {
            ctx->rev_judged = false;
        }
        if (ctx->rev_flash && (uint32_t)(now - ctx->rev_fired_ms) >= WARN_HIGH_REV_FLASH_MS) ctx->rev_flash = false;
        out->high_rev_flash = ctx->rev_flash;

        /* engine-not-started chime: re-armed whenever the engine is seen running */
        if (warn_field_ok(c, CAR_F_RPM) && c->rpm > WARN_ENGINE_RUN_RPM) ctx->chime_spent = false;

        /* idle timer (display only; the rule's own hold time decides when it starts) */
        bool idling = warn_field_ok(c, CAR_F_RPM) && warn_field_ok(c, CAR_F_SPEED) &&
                      c->rpm > WARN_ENGINE_RUN_RPM && c->speed_kmh < WARN_IDLE_STOPPED_KMH;
        if (idling && !ctx->idle_timing) { ctx->idle_timing = true; ctx->idle_since = now; }
        if (!idling && !ctx->rule[WARN_LONG_IDLE].active) ctx->idle_timing = false;
    } else {
        /* frozen: rules keep their flags, entry timers restart when data comes back */
        for (int s = WARN_NORMAL + 1; s < WARN_STATE_COUNT; s++) ctx->rule[s].timing = false;
        ctx->idle_timing = false;
        ctx->rev_judged = false;
        ctx->rev_flash = false;
        out->stale = true;
        out->link_lost_ms = silent;
    }

    /* --- 5. outputs --------------------------------------------------------------------- */
    for (int i = 0; i < CAR_FIELD_COUNT; i++) {
        if (!ctx->bad[i]) continue;
        out->missing |= (uint16_t)(1u << i);
        if (lost || (uint32_t)(now - ctx->bad_since[i]) >= WARN_FIELD_DEAD_MS) out->dead |= (uint16_t)(1u << i);
    }
    out->idle_ms = ctx->idle_timing ? (uint32_t)(now - ctx->idle_since) : 0;
    out->misfire_code = find_misfire(c);
    out->pending_new = count_pending_new(c, &out->pending_code);

    out->top = WARN_NORMAL;
    uint8_t best = 255;
    for (int s = WARN_NORMAL + 1; s < WARN_STATE_COUNT; s++) {
        /* A manual code review is not a new fault. The first code is also
         * shown during the intro, so it still gets the full page interval. */
        if (s_rules[s].level == WARN_LEVEL_CAUTION) {
            if (s == WARN_CHECK_ENGINE) {
                if (out->new_codes) ctx->rule[s].flash_left_ms = WARN_CAUTION_FLASH_MS;
                else if (!ctx->rule[s].active) ctx->rule[s].flash_left_ms = 0;
            } else if (!ctx->rule[s].active) {
                ctx->rule[s].flash_left_ms = WARN_CAUTION_FLASH_MS;
            }
        }
        if (!ctx->rule[s].active) continue;
        out->active |= 1u << s;
        if (lost && s != WARN_LINK_LOST) continue;      /* hidden under the link-lost layer */
        if (s_rules[s].priority < best) { best = s_rules[s].priority; out->top = (warn_state_t)s; }
    }
    if (out->top == WARN_NORMAL) out->active |= 1u << WARN_NORMAL;
    out->level = s_rules[out->top].level;
    out->alarm_screen = out->level == WARN_LEVEL_ALARM || ctx->rule[out->top].flash_left_ms != 0;
    if (s_rules[out->top].sound == WARN_SOUND_REPEAT) out->sound_loop = out->top;
    out->codes_shown_ms = ctx->codes_shown_ms;
    if (out->top == WARN_ENGINE_NOT_STARTED && ctx->prev_top != WARN_ENGINE_NOT_STARTED && !ctx->chime_spent) {
        out->engine_off_chime = true;       /* once; see warn_out_t */
        ctx->chime_spent = true;
    }
    ctx->prev_top = out->top;
}
