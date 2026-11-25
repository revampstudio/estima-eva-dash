/* screen_caution.c - the two full-screen caution pages (mock-up v2 screens 6 and 9):
 * low battery with the engine off, and the check-engine fault-code page. Both are an orange
 * band, a blinking hexagon sign on the left and the detail on the right. */
#include "screens.h"

#include <string.h>

void caution_page_create(lv_obj_t *p, caution_page_t *c, ui_col_t status_col)
{
    ui_rect(p, 0, 0, 800, 44, UI_O);
    ui_text(p, 16, 32, UI_START, &font_bc600_28, UI_K, "CAUTION // 注意");
    ui_text(p, 784, 32, UI_END, &font_bc600_28, UI_K, "ESTIMA // SYSTEM");

    lv_obj_t *hex = ui_hex(p, 120, 236, 84, 6, UI_O);
    c->big = ui_text(p, 120, 282, UI_MIDDLE, &font_bc600_130, UI_O, "!");
    ui_blink_add(hex, UI_BLINK_SLOW_MS, 0);
    ui_blink_add(c->big, UI_BLINK_SLOW_MS, 0);
    c->jp = ui_text(p, 120, 372, UI_MIDDLE, &font_jp_32, UI_O, "");
    c->sub = ui_text(p, 120, 402, UI_MIDDLE, &font_bc600_22, UI_O, "");

    c->heading = ui_text(p, 240, 100, UI_START, &font_bc600_36, UI_R, "");
    ui_rect(p, 240, 113, 536, 3, UI_R);
    c->line1 = ui_text(p, 240, 390, UI_START, &font_bc600_22, UI_WH, "");
    c->line2 = ui_text(p, 240, 418, UI_START, &font_bc600_20, UI_O, "");

    c->rule = ui_rect(p, 16, 436, 768, 1, status_col);
    c->square = ui_rect(p, 16, 452, 12, 12, status_col);
    ui_blink_add(c->square, UI_BLINK_SLOW_MS, 0);
    c->status = ui_text(p, 38, 464, UI_START, &font_bc600_20, status_col, "");
    c->time = ui_text(p, 784, 464, UI_END, &font_bc600_20, UI_O, "");
}

/* ------------------------------------------------------------------ low battery */

static struct { caution_page_t c; lv_obj_t *num, *bar; } lb;

void scr_lowbatt_create(lv_obj_t *p)
{
    char t[32];
    caution_page_create(p, &lb.c, UI_R);
    ui_text_set(lb.c.jp, "電圧低下");
    ui_text_set(lb.c.sub, "VOLTAGE LOW");
    ui_text_set(lb.c.heading, "BATTERY VOLTAGE LOW");
    lb.num = ui_text(p, 610, 272, UI_END, &font_bc600_176, UI_WH, "");
    ui_text(p, 624, 272, UI_START, &font_bc600_64, UI_WH, "V");

    /* 10..16 V in 24 segments; the ones below the limit are red */
    int red = (int)((WARN_LOWBATT_ON_V - 10.0f) / 6.0f * 24.0f);
    lb.bar = ui_segbar(p, 240, 300, 536, 28, 24, 4, UI_R, UI_O, red);
    int mx = 240 + round_i(536.0f * (WARN_LOWBATT_ON_V - 10.0f) / 6.0f);
    ui_rect(p, mx - 1, 292, 2, 44, UI_WH);
    ui_text(p, 240, 354, UI_START, &font_bc600_16, UI_O, "10");
    snprintf(t, sizeof t, "MIN %.1f", (double)WARN_LOWBATT_ON_V);
    ui_text(p, mx, 354, UI_MIDDLE, &font_bc600_16, UI_WH, t);
    ui_text(p, 776, 354, UI_END, &font_bc600_16, UI_O, "16");
    ui_text_set(lb.c.line1, "ENGINE OFF // START ENGINE OR SWITCH OFF LOADS");
}

static ui_glide_t g_lb;

void scr_lowbatt_enter(void)
{
    ui_glide_clear(&g_lb);
}

void scr_lowbatt_update(const car_data_t *car, const warn_out_t *out)
{
    (void)out;
    char t[24];
    float v = car->batt_v, f = (v - 10.0f) / 6.0f;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    ui_text_fmt(lb.num, "%.1f", (double)v);
    ui_segbar_set(lb.bar, round_i(ui_glide(&g_lb, f * 24, UI_ANIM_GLIDE_MS)));
    ui_text_fmt(lb.c.line2, "COOLANT %d " DEGC GAP5 "%d RPM" GAP5 "%d KM/H",
                round_i(car->coolant_c), round_i(car->rpm / 10.0f) * 10, round_i(car->speed_kmh));
    ui_text_fmt(lb.c.status, "STATUS: LOW VOLTAGE // %.1f V BELOW %.1f V", (double)v, (double)WARN_LOWBATT_ON_V);
    fmt_uptime(t, sizeof t, car->now_ms);
    ui_text_set(lb.c.time, t);
}

/* ------------------------------------------------------------------ check engine */

static struct { caution_page_t c; lv_obj_t *code, *of, *next_lbl, *next, *meaning, *mline[2]; } ce;

int dtc_fit(const char *text, char *line1, char *line2, size_t n)
{
    snprintf(line1, n, "%s", text);
    line2[0] = '\0';
    if (ui_text_width(&font_bc600_28, text) <= DTC_BOX_TEXT_W) return 1;
    /* two lines: of the breaks where both halves fit, take the most even one. A break that would
     * start line 2 with a lone letter or digit ("... SENSOR / 1") is only used if there is no other. */
    size_t len = strlen(text), best = 0;
    int best_w = 0;
    for (int pass = 0; pass < 2 && !best; pass++) {
        for (size_t i = 1; i + 1 < len; i++) {
            if (text[i] != ' ') continue;
            if (pass == 0 && (text[i + 2] == ' ' || text[i + 2] == '\0')) continue;
            snprintf(line1, n, "%.*s", (int)i, text);
            int w1 = ui_text_width(&font_bc600_20, line1), w2 = ui_text_width(&font_bc600_20, text + i + 1);
            int w = w1 > w2 ? w1 : w2;
            if (w <= DTC_BOX_TEXT_W && (!best || w < best_w)) { best = i; best_w = w; }
        }
    }
    if (best) {
        snprintf(line1, n, "%.*s", (int)best, text);
        snprintf(line2, n, "%s", text + best + 1);
        return 2;
    }
    snprintf(line1, n, "%s", text);
    return 0;
}

void scr_dtc_create(lv_obj_t *p)
{
    caution_page_create(p, &ce.c, UI_O);
    ui_text_set(ce.c.jp, "故障記録");
    ui_text_set(ce.c.sub, "FAULT CODES");
    ce.code = ui_text(p, 240, 262, UI_START, &font_bc600_160, UI_WH, "");
    ce.of = ui_text(p, 776, 176, UI_END, &font_bc600_30, UI_O, "");
    ce.next_lbl = ui_text(p, 776, 226, UI_END, &font_bc600_30, UI_O, "NEXT");
    ce.next = ui_text(p, 776, 262, UI_END, &font_bc600_36, UI_O, "");
    ui_text(p, 240, 300, UI_START, &font_bc600_18, UI_O, "MEANING // 内容");
    ui_frame(p, 240, 308, 536, 51, UI_O);
    ce.meaning = ui_text(p, 254, 343, UI_START, &font_bc600_28, UI_WH, "");
    ce.mline[0] = ui_text(p, 254, 329, UI_START, &font_bc600_20, UI_WH, "");     /* long meanings: two smaller lines */
    ce.mline[1] = ui_text(p, 254, 351, UI_START, &font_bc600_20, UI_WH, "");
    ui_text_set(ce.c.line1, "SAFE TO DRIVE // HAVE IT CHECKED SOON");
}

void scr_dtc_update(const car_data_t *car, const warn_out_t *out)
{
    char code[6], t[24];
    int count = car->dtc_count > CAR_DTC_MAX ? CAR_DTC_MAX : car->dtc_count;
    if (count < 1) return;
    /* one code at a time, starting with the first each time the page comes up */
    int i = (int)((out->codes_shown_ms / WARN_DTC_PAGE_MS) % (uint32_t)count);

    ui_text_fmt(ce.c.big, "%d", count > 9 ? 9 : count);
    ui_text_fmt(ce.c.heading, "CHECK ENGINE // %d CODE%s STORED", count, count == 1 ? "" : "S");
    car_dtc_to_text(car->dtc[i], code);
    ui_text_set(ce.code, code);
    ui_text_fmt(ce.of, "CODE %d OF %d", i + 1, count);
    ui_show(ce.next_lbl, count > 1);
    ui_show(ce.next, count > 1);
    car_dtc_to_text(car->dtc[(i + 1) % count], code);
    ui_text_set(ce.next, code);
    char text[DTC_TEXT_MAX], l1[DTC_TEXT_MAX], l2[DTC_TEXT_MAX];
    if (!dtc_lookup(car->dtc[i], text, sizeof text)) strcpy(text, "CODE NOT IN TABLE // LOOK IT UP");
    int lines = dtc_fit(text, l1, l2, sizeof l1);
    ui_show(ce.meaning, lines == 1);
    ui_show(ce.mline[0], lines != 1);
    ui_show(ce.mline[1], lines != 1);
    if (lines == 1) ui_text_set(ce.meaning, l1);
    else { ui_text_set(ce.mline[0], l1); ui_text_set(ce.mline[1], l2); }
    ui_text_fmt(ce.c.line2, "%d KM/H" GAP5 "%d RPM" GAP5 "%d " DEGC GAP5 "%.1f V",
                round_i(car->speed_kmh), round_i(car->rpm / 10.0f) * 10, round_i(car->coolant_c), (double)car->batt_v);
    ui_text_fmt(ce.c.status, "STATUS: CHECK ENGINE // %d FAULT CODE%s // 故障記録", count, count == 1 ? "" : "S");
    fmt_uptime(t, sizeof t, car->now_ms);
    ui_text_set(ce.c.time, t);
}
