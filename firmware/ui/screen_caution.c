/* screen_caution.c - the two full-screen caution pages (mock-up v2 screens 6 and 9):
 * low battery with the engine off, and the check-engine fault-code page. Both are an orange
 * band, a blinking hexagon sign on the left and the detail on the right. */
#include "screens.h"

#include <string.h>

/* Portrait, 480x800: band, the sign with its caption beside it, heading, the detail (each page's
 * own builder), two summary lines, the two-row status line. The detail goes between PAGE_DETAIL_Y
 * and y 650. */
#define PAGE_DETAIL_Y 316
static void page_portrait(lv_obj_t *p, caution_page_t *c, ui_col_t status_col)
{
    enum { M = UI_MARGIN, R = UI_W - UI_MARGIN, SIGN_Y = 152, ST_Y = 720 };
    ui_rect(p, 0, 0, UI_W, 44, UI_O);
    ui_text(p, M, 32, UI_START, &font_bc600_28, UI_K, "CAUTION // 注意");
    ui_text(p, R, 32, UI_END, &font_bc600_28, UI_K, "ESTIMA // SYSTEM");

    /* sign and caption, centred as one group: hexagon ~174 wide, 28 gap, caption 128 wide */
    const int hx = UI_W / 2 - 165 + 87, tx = hx + 87 + 28;
    lv_obj_t *hex = ui_hex(p, hx, SIGN_Y, 84, 6, UI_O);
    c->big = ui_text(p, hx, SIGN_Y + 46, UI_MIDDLE, &font_bc600_130, UI_O, "!");
    ui_blink_add(hex, UI_BLINK_SLOW_MS, 0);
    ui_blink_add(c->big, UI_BLINK_SLOW_MS, 0);
    c->jp = ui_text(p, tx, SIGN_Y + 4, UI_START, &font_jp_32, UI_O, "");
    c->sub = ui_text(p, tx, SIGN_Y + 38, UI_START, &font_bc600_22, UI_O, "");

    c->heading = ui_text(p, M, PAGE_DETAIL_Y - 13, UI_START, &font_bc600_36, UI_R, "");
    ui_rect(p, M, PAGE_DETAIL_Y, R - M, 3, UI_R);
    c->line1 = ui_text(p, M, 670, UI_START, &font_bc600_22, UI_WH, "");
    c->line2 = ui_text(p, M, 698, UI_START, &font_bc600_20, UI_O, "");

    c->rule = ui_rect(p, M, ST_Y, R - M, 1, status_col);
    c->square = ui_rect(p, M, ST_Y + 16, 12, 12, status_col);
    ui_blink_add(c->square, UI_BLINK_SLOW_MS, 0);
    c->status = ui_text(p, 38, ST_Y + 28, UI_START, &font_bc600_20, status_col, "");
    c->status2 = ui_text(p, 38, ST_Y + 54, UI_START, &font_bc600_20, status_col, "");
    c->time = ui_text(p, R, ST_Y + 54, UI_END, &font_bc600_20, UI_O, "");
}

static void page_heading(caution_page_t *c, const char *s)
{
    static const lv_font_t *const fonts[] = { &font_bc600_36, &font_bc600_30 };
    if (DASH_PORTRAIT) ui_text_fit(c->heading, s, fonts, 2, UI_W - 2 * UI_MARGIN);
    else               ui_text_set(c->heading, s);
}

/* status text and time, on one line (landscape) or two rows (portrait) */
static void page_status(caution_page_t *c, const char *s, uint32_t now_ms)
{
    char t[24];
    fmt_uptime(t, sizeof t, now_ms);
    ui_text_set(c->time, t);
    if (c->status2) status_rows(c->status, c->status2, s, t);
    else            ui_text_set(c->status, s);
}

void caution_page_create(lv_obj_t *p, caution_page_t *c, ui_col_t status_col)
{
    if (DASH_PORTRAIT) { page_portrait(p, c, status_col); return; }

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
    page_heading(&lb.c, "BATTERY VOLTAGE LOW");
    /* the reading, then 10..16 V in 24 segments; the ones below the limit are red */
    const int x = DASH_PORTRAIT ? UI_MARGIN : 240, w = DASH_PORTRAIT ? UI_W - 2 * UI_MARGIN : 536;
    const int num_x = DASH_PORTRAIT ? 363 : 610, bar_y = DASH_PORTRAIT ? PAGE_DETAIL_Y + 224 : 300;
    lb.num = ui_text(p, num_x, bar_y - 28, UI_END, &font_bc600_176, UI_WH, "");
    ui_text(p, num_x + 14, bar_y - 28, UI_START, &font_bc600_64, UI_WH, "V");
    int red = (int)((WARN_LOWBATT_ON_V - 10.0f) / 6.0f * 24.0f);
    lb.bar = ui_segbar(p, x, bar_y, w, 28, 24, 4, UI_R, UI_O, red);
    int mx = x + round_i((float)w * (WARN_LOWBATT_ON_V - 10.0f) / 6.0f);
    ui_rect(p, mx - 1, bar_y - 8, 2, 44, UI_WH);
    ui_text(p, x, bar_y + 54, UI_START, &font_bc600_16, UI_O, "10");
    snprintf(t, sizeof t, "MIN %.1f", (double)WARN_LOWBATT_ON_V);
    ui_text(p, mx, bar_y + 54, UI_MIDDLE, &font_bc600_16, UI_WH, t);
    ui_text(p, x + w, bar_y + 54, UI_END, &font_bc600_16, UI_O, "16");
    ui_text_set(lb.c.line1, "BATTERY LOW // START ENGINE OR SWITCH OFF LOADS");
}

static ui_glide_t g_lb;

void scr_lowbatt_enter(void)
{
    ui_glide_clear(&g_lb);
}

void scr_lowbatt_update(const car_data_t *car, const warn_out_t *out)
{
    (void)out;
    char t[64];
    float v = car->batt_v, f = (v - 10.0f) / 6.0f;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    ui_text_fmt(lb.num, "%.1f", (double)v);
    ui_segbar_set(lb.bar, round_i(ui_glide(&g_lb, f * 24, UI_ANIM_GLIDE_MS)));
    ui_text_fmt(lb.c.line2, "COOLANT %d " DEGC GAP5 "%d RPM" GAP5 "%d KM/H",
                round_i(car->coolant_c), round_i(car->rpm / 10.0f) * 10, round_i(car->speed_kmh));
    snprintf(t, sizeof t, "STATUS: LOW VOLTAGE // %.1f V BELOW %.1f V", (double)v, (double)WARN_LOWBATT_ON_V);
    page_status(&lb.c, t, car->now_ms);
}

/* ------------------------------------------------------------------ check engine */

static struct { caution_page_t c; lv_obj_t *code, *of, *next_lbl, *next, *meaning, *mline[3]; } ce;
static int s_mline_y0;                  /* baseline of the first small meaning line */

/* a line may not start with "//" (portrait only: landscape keeps its original breaks) */
static bool bad_start(const char *s) { return DASH_PORTRAIT && s[0] == '/' && s[1] == '/'; }

int dtc_fit(const char *text, char *line1, char *line2, char *line3, size_t n)
{
    snprintf(line1, n, "%s", text);
    line2[0] = line3[0] = '\0';
    if (ui_text_width(&font_bc600_28, text) <= DTC_BOX_TEXT_W) return 1;
    /* two lines: of the breaks where both halves fit, take the most even one. A break that would
     * start line 2 with a lone letter or digit ("... SENSOR / 1") is only used if there is no other. */
    size_t len = strlen(text), best = 0;
    int best_w = 0;
    for (int pass = 0; pass < 2 && !best; pass++) {
        for (size_t i = 1; i + 1 < len; i++) {
            if (text[i] != ' ' || bad_start(text + i + 1)) continue;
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
    /* three lines (portrait's narrower box only): the pair of breaks with the narrowest widest line */
    size_t b1 = 0, b2 = 0;
    for (size_t i = 1; DTC_BOX_LINES > 2 && i + 1 < len; i++) {
        if (text[i] != ' ' || bad_start(text + i + 1)) continue;
        snprintf(line1, n, "%.*s", (int)i, text);
        int w1 = ui_text_width(&font_bc600_20, line1);
        if (w1 > DTC_BOX_TEXT_W) break;
        for (size_t k = i + 2; k + 1 < len; k++) {
            if (text[k] != ' ' || bad_start(text + k + 1)) continue;
            snprintf(line2, n, "%.*s", (int)(k - i - 1), text + i + 1);
            int w2 = ui_text_width(&font_bc600_20, line2), w3 = ui_text_width(&font_bc600_20, text + k + 1);
            int w = LV_MAX(w1, LV_MAX(w2, w3));
            if (w2 > DTC_BOX_TEXT_W) break;
            if (w <= DTC_BOX_TEXT_W && (!b1 || w < best_w)) { b1 = i; b2 = k; best_w = w; }
        }
    }
    if (b1) {
        snprintf(line1, n, "%.*s", (int)b1, text);
        snprintf(line2, n, "%.*s", (int)(b2 - b1 - 1), text + b1 + 1);
        snprintf(line3, n, "%s", text + b2 + 1);
        return 3;
    }
    snprintf(line1, n, "%s", text);
    line2[0] = '\0';
    return 0;
}

void scr_dtc_create(lv_obj_t *p)
{
    caution_page_create(p, &ce.c, UI_O);
    ui_text_set(ce.c.jp, "故障記録");
    ui_text_set(ce.c.sub, "FAULT CODES");
    int x = 240, w = 536, box_y = 308;
    if (DASH_PORTRAIT) {
        /* the code across the page, "CODE 1 OF 2" and "NEXT P0171" on one row under it */
        enum { M = UI_MARGIN, R = UI_W - UI_MARGIN, ROW = PAGE_DETAIL_Y + 200 };
        x = M; w = R - M; box_y = ROW + 44;
        ce.code = ui_text(p, M, PAGE_DETAIL_Y + 154, UI_START, &font_bc600_160, UI_WH, "");
        ce.of = ui_text(p, M, ROW, UI_START, &font_bc600_30, UI_O, "");
        ce.next_lbl = ui_text(p, R - ui_text_width(&font_bc600_36, "P0000") - 10, ROW, UI_END, &font_bc600_30, UI_O, "NEXT");
        ce.next = ui_text(p, R, ROW, UI_END, &font_bc600_36, UI_O, "");
    } else {
        ce.code = ui_text(p, 240, 262, UI_START, &font_bc600_160, UI_WH, "");
        ce.of = ui_text(p, 776, 176, UI_END, &font_bc600_30, UI_O, "");
        ce.next_lbl = ui_text(p, 776, 226, UI_END, &font_bc600_30, UI_O, "NEXT");
        ce.next = ui_text(p, 776, 262, UI_END, &font_bc600_36, UI_O, "");
    }
    ui_text(p, x, box_y - 8, UI_START, &font_bc600_18, UI_O, "MEANING // 内容");
    /* the box: one line at 28 px, or two (portrait: up to three) at 20 px, centred in it */
    const int box_h = DTC_BOX_LINES > 2 ? 73 : 51, pad = (box_h - 51) / 2;
    ui_frame(p, x, box_y, w, box_h, UI_O);
    ce.meaning = ui_text(p, x + 14, box_y + pad + 35, UI_START, &font_bc600_28, UI_WH, "");
    s_mline_y0 = box_y + pad + 21 - (DTC_BOX_LINES > 2 ? 11 : 0);
    for (int k = 0; k < DTC_BOX_LINES; k++)
        ce.mline[k] = ui_text(p, x + 14, s_mline_y0 + 22 * k, UI_START, &font_bc600_20, UI_WH, "");
    ui_text_set(ce.c.line1, "SAFE TO DRIVE // HAVE IT CHECKED SOON");
}

void scr_dtc_update(const car_data_t *car, const warn_out_t *out)
{
    char code[6], t[96];
    int count = car->dtc_count > CAR_DTC_MAX ? CAR_DTC_MAX : car->dtc_count;
    if (count < 1) return;
    /* one code at a time, starting with the first each time the page comes up */
    int i = (int)((out->codes_shown_ms / WARN_DTC_PAGE_MS) % (uint32_t)count);

    ui_text_fmt(ce.c.big, "%d", count > 9 ? 9 : count);
    snprintf(t, sizeof t, "CHECK ENGINE // %d CODE%s STORED", count, count == 1 ? "" : "S");
    page_heading(&ce.c, t);
    car_dtc_to_text(car->dtc[i], code);
    ui_text_set(ce.code, code);
    ui_text_fmt(ce.of, "CODE %d OF %d", i + 1, count);
    ui_show(ce.next_lbl, count > 1);
    ui_show(ce.next, count > 1);
    car_dtc_to_text(car->dtc[(i + 1) % count], code);
    ui_text_set(ce.next, code);
    char text[DTC_TEXT_MAX], l[3][DTC_TEXT_MAX];
    if (!dtc_lookup(car->dtc[i], text, sizeof text)) strcpy(text, "CODE NOT IN TABLE // LOOK IT UP");
    int lines = dtc_fit(text, l[0], l[1], l[2], sizeof l[0]);
    ui_show(ce.meaning, lines == 1);
    if (lines == 1) ui_text_set(ce.meaning, l[0]);
    /* the smaller lines, centred: two lines in a three-line box sit half a line lower */
    int shift = lines == 2 && DTC_BOX_LINES > 2 ? 11 : 0;
    for (int k = 0; k < DTC_BOX_LINES; k++) {
        ui_show(ce.mline[k], lines != 1 && l[k][0]);
        ui_text_set(ce.mline[k], l[k]);
        if (DTC_BOX_LINES > 2) ui_text_y(ce.mline[k], s_mline_y0 + 22 * k + shift);
    }
    ui_text_fmt(ce.c.line2, "%d KM/H" GAP5 "%d RPM" GAP5 "%d " DEGC GAP5 "%.1f V",
                round_i(car->speed_kmh), round_i(car->rpm / 10.0f) * 10, round_i(car->coolant_c), (double)car->batt_v);
    snprintf(t, sizeof t, "STATUS: CHECK ENGINE // %d FAULT CODE%s // 故障記録", count, count == 1 ? "" : "S");
    page_status(&ce.c, t, car->now_ms);
}
