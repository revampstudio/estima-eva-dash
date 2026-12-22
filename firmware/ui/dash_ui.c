/* dash_ui.c - picks which of the five screen layouts shows the current state, and opens the
 * new layout over the old one when that changes (ui_reveal, times in anim_config.h). */
#include "dash_ui.h"
#include "screens.h"

enum { P_BOOT, P_NORMAL, P_ALARM, P_LOWBATT, P_DTC, P_COUNT };
static lv_obj_t *s_panel[P_COUNT];
static int s_shown = -1;            /* the layout on top */
static bool s_still;

void fmt_uptime(char *buf, size_t n, uint32_t ms)
{
    uint32_t s = ms / 1000u;
    snprintf(buf, n, "T+ %02u:%02u:%02u", (unsigned)(s / 3600u), (unsigned)((s / 60u) % 60u), (unsigned)(s % 60u));
}

void fmt_mmss(char *buf, size_t n, uint32_t ms)
{
    uint32_t s = ms / 1000u;
    snprintf(buf, n, "%02u:%02u", (unsigned)((s / 60u) % 100u), (unsigned)(s % 60u));
}

int round_i(float v)
{
    return (int)(v < 0 ? v - 0.5f : v + 0.5f);
}

void status_rows(lv_obj_t *row1, lv_obj_t *row2, const char *s, const char *time)
{
    const lv_font_t *f = lv_obj_get_style_text_font(row1, 0);
    int x = lv_obj_get_x_aligned(row1), tw = ui_text_width(f, time);
    char l1[128], l2[128];
    ui_split2(f, s, UI_W - UI_MARGIN - x, UI_W - 2 * UI_MARGIN - tw - x, l1, l2, sizeof l1);
    ui_text_set(row1, l1);
    ui_text_set(row2, l2);
}

void dash_ui_init(lv_obj_t *screen)
{
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_color(screen, ui_col(UI_K), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(screen, false);
    for (int i = 0; i < P_COUNT; i++) {
        s_panel[i] = ui_reveal(screen, 0, 0, UI_W, UI_H, UI_REVEAL_OPEN, true);
        ui_reveal_edge(s_panel[i], i == P_ALARM ? UI_R : UI_O);
    }
    s_shown = -1;
    scr_boot_create(s_panel[P_BOOT]);
    scr_normal_create(s_panel[P_NORMAL]);
    scr_alarm_create(s_panel[P_ALARM]);
    scr_lowbatt_create(s_panel[P_LOWBATT]);
    scr_dtc_create(s_panel[P_DTC]);
}

void dash_ui_set_still(bool still)
{
    s_still = still;
    ui_anim_still(still);
}

void dash_ui_update(const car_data_t *car, const warn_out_t *out)
{
    int show = out->top == WARN_BOOT ? P_BOOT : out->alarm_screen ? P_ALARM :
               out->top == WARN_LOW_BATTERY ? P_LOWBATT : out->top == WARN_CHECK_ENGINE ? P_DTC : P_NORMAL;
    static warn_state_t previous;
    if (show == P_ALARM && s_shown == P_ALARM && previous != out->top) {
        ui_blink_restart(car->now_ms);
        scr_alarm_enter();
    }
    previous = out->top;
    bool entered = show != s_shown;
    if (entered) {
        ui_blink_restart(car->now_ms);  /* a new screen arrives with everything lit, then starts to blink */
        /* tell the layout it is about to appear, before it is filled in */
        switch (show) {
            case P_BOOT:    scr_boot_enter(); break;
            case P_NORMAL:  scr_normal_enter(s_shown == P_BOOT); break;
            case P_ALARM:   scr_alarm_enter(); break;
            case P_LOWBATT: scr_lowbatt_enter(); break;
            default: break;
        }
    }
    switch (show) {
        case P_BOOT:    scr_boot_update(car, out, s_still);    break;
        case P_ALARM:   scr_alarm_update(car, out);   break;
        case P_LOWBATT: scr_lowbatt_update(car, out); break;
        case P_DTC:     scr_dtc_update(car, out);     break;
        default:        scr_normal_update(car, out, s_still); break;
    }
    if (entered) {
        /* the new layout, already complete, opens over the old one; the very first appears at once */
        ui_reveal_to_front(s_panel[show]);
        ui_reveal_show(s_panel[show], true, s_shown < 0 ? 0 : show == P_ALARM ? UI_ANIM_SCREEN_ALARM_MS : UI_ANIM_SCREEN_MS);
        s_shown = show;
    }
    if (!ui_reveal_busy(s_panel[show]))
        for (int i = 0; i < P_COUNT; i++) if (i != show) ui_reveal_show(s_panel[i], false, 0);
    ui_blink_tick(car->now_ms, s_still);
}
