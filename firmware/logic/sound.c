/* sound.c - see sound.h */
#include "sound.h"

#include <string.h>

static const sound_slot_info_t s_slots[SOUND_SLOT_COUNT] = {
#define X(id, name, mode, len, when) [SOUND_##id] = { name, name ".wav", SOUND_MODE_##mode, len, when },
#define SOUND_MODE_ONCE false
#define SOUND_MODE_LOOP true
    SOUND_SLOT_TABLE(X)
#undef X
};

#define RANK_OTHER 100u         /* boot, confirm, link restored: after any state's own sound */
#define RANK_IDLE  255u

const sound_slot_info_t *sound_slot_info(sound_slot_t slot)
{
    return slot >= 0 && slot < SOUND_SLOT_COUNT ? &s_slots[slot] : 0;
}

sound_slot_t sound_slot_for_state(warn_state_t s)
{
    const warn_rule_info_t *r = warn_rule_info(s);
    if (!r || r->sound == WARN_SOUND_NONE) return SOUND_NONE;
    if (s == WARN_LINK_LOST)    return SOUND_LINK_LOST;
    if (s == WARN_CHECK_ENGINE) return SOUND_CHECK_ENGINE;
    if (r->sound == WARN_SOUND_REPEAT) return SOUND_ALARM;
    return r->level == WARN_LEVEL_ALARM ? SOUND_WARNING : SOUND_CAUTION;
}

void sound_init(sound_ctx_t *ctx)
{
    memset(ctx, 0, sizeof *ctx);
    ctx->prev_top = WARN_BOOT;
    ctx->loop = SOUND_NONE;
    ctx->playing_rank = RANK_IDLE;
}

/* something is wrong: a caution, an alarm or a stored code (link lost has its own "restored" sound;
 * the charging fault sounds once per drive and never brings a confirm when it clears) */
static bool trouble(const warn_out_t *out)
{
    for (int s = WARN_NORMAL + 1; s < WARN_STATE_COUNT; s++) {
        if (s == WARN_LINK_LOST || s == WARN_CHARGING_FAULT || !warn_is_active(out, (warn_state_t)s)) continue;
        if (warn_rule_info((warn_state_t)s)->level >= WARN_LEVEL_CAUTION || s == WARN_CODES_STORED) return true;
    }
    return false;
}

static void due(sound_ctx_t *ctx, sound_slot_t slot, unsigned rank, uint32_t now)
{
    for (int i = 0; i < ctx->queued; i++) if (ctx->queue[i].slot == slot) return;      /* once is enough */
    if (ctx->queued >= SOUND_QUEUE_MAX) return;
    ctx->queue[ctx->queued].slot = slot;
    ctx->queue[ctx->queued].rank = (uint8_t)rank;
    ctx->queue[ctx->queued].at = now;
    ctx->queued++;
}

static void drop(sound_ctx_t *ctx, int i)
{
    for (; i + 1 < ctx->queued; i++) ctx->queue[i] = ctx->queue[i + 1];
    ctx->queued--;
}

void sound_update(sound_ctx_t *ctx, const warn_out_t *out, uint32_t now)
{
    const warn_state_t top = out->top;
    const warn_rule_info_t *r = warn_rule_info(top);
    const bool wrong = trouble(out);
    const bool appeared = !ctx->started || top != ctx->prev_top;

    /* --- what is due on this tick --------------------------------------------------------- */
    if (!ctx->started) {
        if (top == WARN_BOOT) due(ctx, SOUND_BOOT, RANK_OTHER, now);
    } else {
        if (ctx->prev_top == WARN_BOOT && top != WARN_BOOT && !wrong && !out->stale) due(ctx, SOUND_CONFIRM, RANK_OTHER, now);
        if (ctx->prev_trouble && !wrong && !out->stale && top != WARN_BOOT)       due(ctx, SOUND_CONFIRM, RANK_OTHER, now);
        if (ctx->prev_stale && !out->stale)                                      due(ctx, SOUND_LINK_RESTORED, RANK_OTHER, now);
    }
    if (out->engine_off_chime) {            /* one soft chime; it replaces a confirm due now */
        for (int i = 0; i < ctx->queued; i++) if (ctx->queue[i].slot == SOUND_CONFIRM) { drop(ctx, i); break; }
        due(ctx, SOUND_NOTICE, RANK_OTHER, now);
    }
    if (r && r->sound == WARN_SOUND_ONCE) {
        bool fresh = !ctx->seen[top] || (uint32_t)(now - ctx->last_seen[top]) > WARN_SOUND_REANNOUNCE_MS;
        bool code = top == WARN_CHECK_ENGINE && (ctx->code_waiting || out->new_codes);
        if (top == WARN_CHARGING_FAULT && ctx->charge_sounded) fresh = false;      /* once per drive */
        if ((appeared && fresh) || code) {
            due(ctx, sound_slot_for_state(top), r->priority, now);
            if (top == WARN_CHARGING_FAULT) ctx->charge_sounded = true;
        }
    }
    if (top == WARN_CHECK_ENGINE) ctx->code_waiting = false;
    else if (out->new_codes)      ctx->code_waiting = true;

    /* --- the repeating sound follows the screen; when one starts, waiting one-shots give way - */
    sound_slot_t loop = out->sound_loop == WARN_NORMAL ? SOUND_NONE : sound_slot_for_state(out->sound_loop);
    if (loop != ctx->loop) {
        ctx->loop = loop;
        if (loop != SOUND_NONE) ctx->queued = 0;
        sound_loop(loop);
    }

    /* --- play what is due: most urgent first, one at a time, never late ---------------------- */
    if ((int32_t)(now - ctx->busy_until) >= 0) ctx->playing_rank = RANK_IDLE;
    while (ctx->queued) {
        int best = 0;
        for (int i = 1; i < ctx->queued; i++) if (ctx->queue[i].rank < ctx->queue[best].rank) best = i;
        if ((uint32_t)(now - ctx->queue[best].at) > WARN_SOUND_STALE_MS) { drop(ctx, best); continue; }
        if (ctx->playing_rank != RANK_IDLE && ctx->queue[best].rank >= ctx->playing_rank) break;    /* wait its turn */
        sound_slot_t slot = ctx->queue[best].slot;
        uint32_t len = sound_length_ms(slot);
        ctx->playing_rank = len ? ctx->queue[best].rank : RANK_IDLE;       /* an empty slot takes no time */
        ctx->busy_until = now + len + WARN_SOUND_GAP_MS;
        drop(ctx, best);
        sound_play(slot);
    }

    /* --- high revs: a cue, not a state's sound. Now or never: only into silence (or over one of
     * the low-rank sounds: boot, confirm, link restored), and never with the alarm repeating ---- */
    if (out->high_rev && ctx->loop == SOUND_NONE && !ctx->queued &&
        (ctx->playing_rank == RANK_IDLE || ctx->playing_rank == RANK_OTHER)) {
        uint32_t len = sound_length_ms(SOUND_HIGH_REV);
        if (len) {
            ctx->playing_rank = RANK_OTHER;
            ctx->busy_until = now + len + WARN_SOUND_GAP_MS;
        }
        sound_play(SOUND_HIGH_REV);
    }

    ctx->seen[top] = true;
    ctx->last_seen[top] = now;
    ctx->started = true;
    ctx->prev_top = top;
    ctx->prev_stale = out->stale;
    ctx->prev_trouble = wrong;
}
