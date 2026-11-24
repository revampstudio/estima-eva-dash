/* print_rules.c - prints the README's "Warning rules" table straight from warn_config.h,
 * so the two cannot drift apart unnoticed:  build/dash_rules */
#include <stdio.h>
#include "warn.h"

int main(void)
{
    printf("| Priority | State | Level | Hold | Sound |\n|---|---|---|---|---|\n");
    for (int s = WARN_NORMAL + 1; s < WARN_STATE_COUNT; s++) {
        const warn_rule_info_t *r = warn_rule_info((warn_state_t)s);
        printf("| %d | %s (`%s`) | %s | %.1f s | %s |\n", r->priority, r->name, r->id, warn_level_name(r->level),
               r->hold_ms / 1000.0, r->sound == WARN_SOUND_NONE ? "No" : r->sound == WARN_SOUND_ONCE ? "Yes, once" : "Yes, repeats");
    }
    return 0;
}
