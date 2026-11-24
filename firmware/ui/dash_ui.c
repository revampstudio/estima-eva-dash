/* dash_ui.c - picks which of the five screen layouts shows the current state. */
#include "dash_ui.h"
#include "screens.h"

enum { P_BOOT, P_NORMAL, P_ALARM, P_LOWBATT, P_DTC, P_COUNT };
static lv_obj_t *s_panel[P_COUNT];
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

void dash_ui_init(lv_obj_t *screen)
{
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_color(screen, ui_col(UI_K), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(screen, false);
    for (int i = 0; i < P_COUNT; i++) {
        s_panel[i] = ui_panel(screen);
        lv_obj_set_hidden(s_panel[i], true);
    }
    scr_boot_create(s_panel[P_BOOT]);
    scr_normal_create(s_panel[P_NORMAL]);
    scr_alarm_create(s_panel[P_ALARM]);
    scr_lowbatt_create(s_panel[P_LOWBATT]);
    scr_dtc_create(s_panel[P_DTC]);
}

void dash_ui_set_still(bool still)
{
    s_still = still;
}

void dash_ui_update(const car_data_t *car, const warn_out_t *out)
{
    int show;
    switch (out->top) {
        case WARN_BOOT:          show = P_BOOT;    scr_boot_update(car, out);    break;
        case WARN_COOLANT_ALARM: show = P_ALARM;   scr_alarm_update(car, out);   break;
        case WARN_LOW_BATTERY:   show = P_LOWBATT; scr_lowbatt_update(car, out); break;
        case WARN_CHECK_ENGINE:  show = P_DTC;     scr_dtc_update(car, out);     break;
        default:                 show = P_NORMAL;  scr_normal_update(car, out, s_still); break;
    }
    for (int i = 0; i < P_COUNT; i++) {
        bool hidden = i != show;
        if (lv_obj_is_hidden(s_panel[i]) != hidden) lv_obj_set_hidden(s_panel[i], hidden);
    }
    ui_blink_tick(car->now_ms, s_still);
}
