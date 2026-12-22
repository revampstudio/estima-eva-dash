/* Full-screen alarms and caution introductions share hazard stripes and typography. */
#include "screens.h"

static struct { lv_obj_t *coolant, *other, *title, *reading, *detail, *severity, *num, *bar, *summary, *sum[3]; } a;     /* sum: portrait, one value per row */

/* heading "冷却水温 COOLANT OVERHEAT" at (x, y) */
static void heading(lv_obj_t *p, int x, int y)
{
    ui_text(p, x, y, UI_START, &font_jp_20, UI_R, "冷却水温");
    ui_text(p, x + ui_text_width(&font_jp_20, "冷却水温") + 8, y, UI_START, &font_bc600_24, UI_R, "COOLANT OVERHEAT");
}

/* "LIMIT 110 C EXCEEDED", "REDUCE LOAD", then the 40..120 bar with the limit marked, from y */
static void limit_block(lv_obj_t *p, int x, int w, int y)
{
    char t[64];
    snprintf(t, sizeof t, "LIMIT %.0f " DEGC " EXCEEDED // 過熱", (double)WARN_COOLANT_ALARM_ON_C);
    ui_text(p, x, y, UI_START, &font_bc600_22, UI_R, t);
    ui_text(p, x, y + 28, UI_START, &font_bc600_22, UI_WH, "REDUCE LOAD // STOP WHEN SAFE");

    a.bar = ui_segbar(p, x, y + 44, w, 20, 20, 3, UI_R, UI_R, 0);
    int mx = x + round_i((float)w * (WARN_COOLANT_ALARM_ON_C - 40.0f) / 80.0f);
    ui_rect(p, mx - 1, y + 40, 2, 28, UI_WH);
    ui_text(p, x, y + 84, UI_START, &font_bc600_14, UI_R, "40");
    snprintf(t, sizeof t, "%.0f", (double)WARN_COOLANT_ALARM_ON_C);
    ui_text(p, mx + 6, y + 84, UI_END, &font_bc600_14, UI_WH, t);
    ui_text(p, x + w, y + 84, UI_END, &font_bc600_14, UI_R, "120");
}

/* Portrait, 480x800: the four kanji as a 2x2 block on top, the reading and what to do below. */
static void create_portrait(lv_obj_t *p)
{
    enum { X = 24, R = UI_W - 24, ST = 28 };
    lv_obj_t *top = ui_stripes(p, 0, 0, UI_W, ST, UI_R, 56);
    lv_obj_t *bot = ui_stripes(p, 0, UI_H - ST, UI_W, ST, UI_R, 56);
    ui_blink_add(top, UI_BLINK_SLOW_MS, 0);
    ui_blink_add(bot, UI_BLINK_SLOW_MS, 0);

    lv_obj_t *em = ui_text(p, UI_W / 2, 72, UI_MIDDLE, &font_bc600_44, UI_WH, "EMERGENCY");
    a.severity = em;
    ui_blink_add(em, UI_BLINK_FAST_MS, 0);
    ui_text(p, UI_W / 2, 250, UI_MIDDLE, &font_jp_190, UI_WH, "非常");
    ui_text(p, UI_W / 2, 438, UI_MIDDLE, &font_jp_190, UI_WH, "事態");

    ui_rect(p, X, 470, R - X, 3, UI_R);
    p = a.coolant = ui_panel(p);
    heading(p, X, 502);
    a.num = ui_text(p, X + 228, 626, UI_END, &font_bc600_156, UI_WH, "");
    ui_text(p, X + 238, 626, UI_START, &font_bc600_44, UI_WH, DEGC);
    for (int i = 0; i < 3; i++) a.sum[i] = ui_text(p, R, 558 + 32 * i, UI_END, &font_bc600_22, UI_WH, "");
    ui_rect(p, X, 642, R - X, 3, UI_R);
    limit_block(p, X, R - X, 672);
}

static void create_landscape(lv_obj_t *p)
{
    lv_obj_t *top = ui_stripes(p, 0, 0, 800, 28, UI_R, 56);
    lv_obj_t *bot = ui_stripes(p, 0, 452, 800, 28, UI_R, 56);
    ui_blink_add(top, UI_BLINK_SLOW_MS, 0);
    ui_blink_add(bot, UI_BLINK_SLOW_MS, 0);

    lv_obj_t *em = ui_text(p, 177, 76, UI_MIDDLE, &font_bc600_44, UI_WH, "EMERGENCY");
    a.severity = em;
    ui_blink_add(em, UI_BLINK_FAST_MS, 0);
    ui_rect(p, 24, 91, 306, 3, UI_R);
    lv_obj_t *base = p;
    p = a.coolant = ui_panel(p);
    heading(p, 24, 126);
    a.num = ui_text(p, 252, 266, UI_END, &font_bc600_156, UI_WH, "");
    ui_text(p, 262, 266, UI_START, &font_bc600_44, UI_WH, DEGC);
    ui_rect(p, 24, 289, 306, 3, UI_R);

    limit_block(p, 24, 306, 322);
    a.summary = ui_text(p, 24, 436, UI_START, &font_bc600_20, UI_WH, "");

    ui_text(base, 572, 222, UI_MIDDLE, &font_jp_190, UI_WH, "非常");
    ui_text(base, 572, 418, UI_MIDDLE, &font_jp_190, UI_WH, "事態");
}

void scr_alarm_create(lv_obj_t *p)
{
    if (DASH_PORTRAIT) create_portrait(p);
    else               create_landscape(p);
    a.other = ui_panel(p);
    const int x = DASH_PORTRAIT ? UI_W / 2 : 177;
    const int y = DASH_PORTRAIT ? 470 : 91;
    a.title = ui_text(a.other, x, y + 56, UI_MIDDLE, &font_bc600_36, UI_R, "");
    a.reading = ui_text(a.other, x, y + 150, UI_MIDDLE, &font_bc600_64, UI_WH, "");
    ui_rect(a.other, 24, y + 174, 2 * (x - 24), 3, UI_R);
    a.detail = ui_text(a.other, x, y + 222, UI_MIDDLE, &font_bc600_24, UI_WH, "");
    ui_stripes(a.other, 24, y + 246, 2 * (x - 24), 20, UI_R, 48);
}

static ui_glide_t g_bar;

void scr_alarm_enter(void)
{
    ui_glide_clear(&g_bar);
}

static void update_warning(const car_data_t *c, const warn_out_t *out)
{
    const char *title = "CAUTION", *detail = "";
    char value[32] = "--";
    switch (out->top) {
        case WARN_LINK_LOST:
            title = "LINK LOST"; detail = "RECONNECTING";
            snprintf(value, sizeof value, "%u S", (unsigned)(out->link_lost_ms / 1000u));
            break;
        case WARN_COOLANT_CAUTION:
            title = "COOLANT HOT"; detail = "EASE OFF";
            if (warn_field_ok(c, CAR_F_COOLANT)) snprintf(value, sizeof value, "%.0f " DEGC, (double)c->coolant_c);
            break;
        case WARN_OVER_VOLTAGE:
        case WARN_LOW_BATTERY:
        case WARN_CHARGING_FAULT:
            title = out->top == WARN_OVER_VOLTAGE ? "OVER-VOLTAGE" :
                    out->top == WARN_LOW_BATTERY ? "LOW BATTERY" : "CHARGING FAULT";
            detail = out->top == WARN_LOW_BATTERY ? "ENGINE OFF" : "CHECK CHARGING SYSTEM";
            if (warn_field_ok(c, CAR_F_BATT)) snprintf(value, sizeof value, "%.1f V", (double)c->batt_v);
            break;
        case WARN_COLD_OVER_REV:
        case WARN_OVER_REV:
            title = out->top == WARN_OVER_REV ? "OVER-REV" : "COLD OVER-REV";
            detail = "REDUCE REVS";
            if (warn_field_ok(c, CAR_F_RPM)) snprintf(value, sizeof value, "%d RPM", round_i(c->rpm));
            break;
        case WARN_CHECK_ENGINE:
        case WARN_MISFIRE:
            title = out->top == WARN_MISFIRE ? "MISFIRE" : "CHECK ENGINE";
            detail = "FAULT CODE";
            car_dtc_to_text(out->top == WARN_MISFIRE ? out->misfire_code : c->dtc[0], value);
            break;
        case WARN_TPS_FAULT:
            title = "THROTTLE SENSOR"; detail = "SIGNAL FAULT";
            if ((c->valid & CAR_F_THROTTLE) && c->throttle_pct >= 0 && c->throttle_pct <= 100)
                snprintf(value, sizeof value, "%.1f %%", (double)c->throttle_pct);
            break;
        case WARN_O2_SENSOR_FAULT:
            title = "O2 SENSOR"; detail = "NOT SWITCHING";
            if (warn_field_ok(c, CAR_F_O2)) snprintf(value, sizeof value, "%.2f V", (double)c->o2_v);
            break;
        case WARN_FUEL_TRIM_LEAN:
        case WARN_FUEL_TRIM_RICH:
            title = out->top == WARN_FUEL_TRIM_LEAN ? "LEAN FUEL TRIM" : "RICH FUEL TRIM";
            detail = "BANK 1";
            if (warn_field_ok(c, CAR_F_STFT) && warn_field_ok(c, CAR_F_LTFT))
                snprintf(value, sizeof value, "%+.1f %%", (double)(c->stft_pct + c->ltft_pct));
            break;
        case WARN_SENSOR_FAULT: {
            unsigned dead = out->dead & CAR_F_TILES;
            title = "SENSOR FAULT"; detail = "NO SIGNAL";
            snprintf(value, sizeof value, "%s", dead == CAR_F_COOLANT ? "COOLANT" :
                     dead == CAR_F_SPEED ? "SPEED" : dead == CAR_F_RPM ? "RPM" :
                     dead == CAR_F_BATT ? "BATTERY" : "MULTIPLE");
            break;
        }
        default: break;
    }
    static const lv_font_t *const fonts[] = { &font_bc600_64, &font_bc600_44, &font_bc600_36,
                                             &font_bc600_30, &font_bc600_24, &font_bc600_20 };
    const int width = DASH_PORTRAIT ? UI_W - 48 : 306;
    ui_text_fit(a.title, title, fonts + 2, 4, width);
    ui_text_fit(a.reading, value, fonts, 6, width);
    ui_text_fit(a.detail, detail, fonts + 4, 2, width);
}

void scr_alarm_update(const car_data_t *car, const warn_out_t *out)
{
    bool coolant = out->top == WARN_COOLANT_ALARM;
    ui_show(a.coolant, coolant);
    ui_show(a.other, !coolant);
    ui_text_set(a.severity, out->level == WARN_LEVEL_ALARM ? "EMERGENCY" : "CAUTION");
    if (!coolant) {
        update_warning(car, out);
        return;
    }
    float t = car->coolant_c;
    ui_text_fmt(a.num, "%d", round_i(t));
    float f = (t - 40.0f) / 80.0f;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    ui_segbar_set(a.bar, round_i(ui_glide(&g_bar, f * 20, UI_ANIM_GLIDE_SLOW_MS)));
    if (a.summary) {
        ui_text_fmt(a.summary, "%d KM/H" GAP5 "%d RPM" GAP5 "%.1f V",
                    round_i(car->speed_kmh), round_i(car->rpm / 10.0f) * 10, (double)car->batt_v);
    } else {
        ui_text_fmt(a.sum[0], "%d KM/H", round_i(car->speed_kmh));
        ui_text_fmt(a.sum[1], "%d RPM", round_i(car->rpm / 10.0f) * 10);
        ui_text_fmt(a.sum[2], "%.1f V", (double)car->batt_v);
    }
}
