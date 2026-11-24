/* sound.c - see sound.h */
#include "sound.h"

static const sound_slot_info_t s_slots[SOUND_SLOT_COUNT] = {
#define X(id, name, mode, len, when) [SOUND_##id] = { name, name ".wav", SOUND_MODE_##mode, len, when },
#define SOUND_MODE_ONCE false
#define SOUND_MODE_LOOP true
    SOUND_SLOT_TABLE(X)
#undef X
};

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
    if (s == WARN_SPEED_LIMIT)  return SOUND_SPEED_CHIME;
    if (r->sound == WARN_SOUND_REPEAT) return SOUND_ALARM;
    return r->level == WARN_LEVEL_ALARM ? SOUND_WARNING : SOUND_CAUTION;
}

void sound_init(sound_ctx_t *ctx)
{
    ctx->started = false;
    ctx->prev_top = WARN_BOOT;
    ctx->prev_stale = false;
    ctx->loop = SOUND_NONE;
}

void sound_update(sound_ctx_t *ctx, const warn_out_t *out)
{
    uint32_t play = 0;                                  /* one bit per slot: no slot twice in a tick */

    if (!ctx->started) {
        ctx->started = true;
        if (out->top == WARN_BOOT) play |= 1u << SOUND_BOOT;
    } else {
        bool was_warning = ctx->prev_top != WARN_BOOT && ctx->prev_top != WARN_NORMAL && ctx->prev_top != WARN_LINK_LOST;
        const warn_rule_info_t *pr = warn_rule_info(ctx->prev_top);
        if (ctx->prev_top == WARN_BOOT && out->top != WARN_BOOT) play |= 1u << SOUND_CONFIRM;
        if (was_warning && pr && pr->level >= WARN_LEVEL_CAUTION && out->top == WARN_NORMAL) play |= 1u << SOUND_CONFIRM;
        if (ctx->prev_stale && !out->stale) play |= 1u << SOUND_LINK_RESTORED;
    }
    for (int s = 0; s < WARN_STATE_COUNT; s++) {
        if (!(out->sound_once & (1u << s))) continue;
        sound_slot_t slot = sound_slot_for_state((warn_state_t)s);
        if (slot != SOUND_NONE) play |= 1u << slot;
    }
    for (int i = 0; i < SOUND_SLOT_COUNT; i++)
        if (play & (1u << i)) sound_play((sound_slot_t)i);

    sound_slot_t loop = out->sound_loop == WARN_NORMAL ? SOUND_NONE : sound_slot_for_state(out->sound_loop);
    if (loop != ctx->loop) { ctx->loop = loop; sound_loop(loop); }

    ctx->prev_top = out->top;
    ctx->prev_stale = out->stale;
}
