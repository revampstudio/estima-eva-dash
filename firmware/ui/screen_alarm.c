/* screen_alarm.c - coolant alarm, full screen (mock-up v2 screen 4). The only state that takes
 * the whole screen in red: hazard stripes and heading blink, digits are off-white. */
#include "screens.h"

static struct { lv_obj_t *num, *bar, *summary; } a;

void scr_alarm_create(lv_obj_t *p)
{
    lv_obj_t *top = ui_stripes(p, 0, 0, 800, 28, UI_R, 56);
    lv_obj_t *bot = ui_stripes(p, 0, 452, 800, 28, UI_R, 56);
    ui_blink_add(top, UI_BLINK_SLOW_MS, 0);
    ui_blink_add(bot, UI_BLINK_SLOW_MS, 0);

    lv_obj_t *em = ui_text(p, 177, 76, UI_MIDDLE, &font_bc600_44, UI_WH, "EMERGENCY");
    ui_blink_add(em, UI_BLINK_FAST_MS, 0);
    ui_rect(p, 24, 91, 306, 3, UI_R);
    lv_obj_t *jp = ui_text(p, 24, 126, UI_START, &font_jp_20, UI_R, "冷却水温");
    lv_obj_update_layout(jp);
    ui_text(p, 24 + ui_text_width(&font_jp_20, "冷却水温") + 8, 126, UI_START, &font_bc600_24, UI_R, "COOLANT OVERHEAT");
    a.num = ui_text(p, 252, 266, UI_END, &font_bc600_156, UI_WH, "");
    ui_text(p, 262, 266, UI_START, &font_bc600_44, UI_WH, DEGC);
    ui_rect(p, 24, 289, 306, 3, UI_R);

    char t[64];
    snprintf(t, sizeof t, "LIMIT %.0f " DEGC " EXCEEDED // 過熱", (double)WARN_COOLANT_ALARM_ON_C);
    ui_text(p, 24, 322, UI_START, &font_bc600_22, UI_R, t);
    ui_text(p, 24, 350, UI_START, &font_bc600_22, UI_WH, "REDUCE LOAD // STOP WHEN SAFE");

    a.bar = ui_segbar(p, 24, 366, 306, 20, 20, 3, UI_R, UI_R, 0);
    int mx = 24 + round_i(306.0f * (WARN_COOLANT_ALARM_ON_C - 40.0f) / 80.0f);
    ui_rect(p, mx - 1, 362, 2, 28, UI_WH);
    ui_text(p, 24, 406, UI_START, &font_bc600_14, UI_R, "40");
    snprintf(t, sizeof t, "%.0f", (double)WARN_COOLANT_ALARM_ON_C);
    ui_text(p, mx + 6, 406, UI_END, &font_bc600_14, UI_WH, t);
    ui_text(p, 330, 406, UI_END, &font_bc600_14, UI_R, "120");
    a.summary = ui_text(p, 24, 436, UI_START, &font_bc600_20, UI_WH, "");

    ui_text(p, 572, 222, UI_MIDDLE, &font_jp_190, UI_WH, "非常");
    ui_text(p, 572, 418, UI_MIDDLE, &font_jp_190, UI_WH, "事態");
}

static ui_glide_t g_bar;

void scr_alarm_enter(void)
{
    ui_glide_clear(&g_bar);
}

void scr_alarm_update(const car_data_t *car, const warn_out_t *out)
{
    (void)out;
    float t = car->coolant_c;
    ui_text_fmt(a.num, "%d", round_i(t));
    float f = (t - 40.0f) / 80.0f;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    ui_segbar_set(a.bar, round_i(ui_glide(&g_bar, f * 20, UI_ANIM_GLIDE_SLOW_MS)));
    ui_text_fmt(a.summary, "%d KM/H" GAP5 "%d RPM" GAP5 "%.1f V",
                round_i(car->speed_kmh), round_i(car->rpm / 10.0f) * 10, (double)car->batt_v);
}
