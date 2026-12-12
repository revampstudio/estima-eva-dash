/* screen_normal.c - the normal driving layout (mock-up v2 screen 2) and every state that is
 * drawn on top of it: band cautions / alarms, info states, link lost, sensor fault.
 *
 * As in the mock-up, a warning changes only: the header line (text, or a solid band), the
 * colour of one tile's digits, that tile's two caption lines, and the status line.
 * States about a value that has no tile of its own (intake air, fuel trim, throttle, O2)
 * borrow the lower-right tile; the battery voltage then moves to that tile's second caption.
 */
#include "screens.h"

#include <stdarg.h>
#include <string.h>

#define CX 136
#define CY 268
#define CR 96
#define A0 135.0f
#define SWEEP 270.0f
#define T_MIN 40.0f
#define T_MAX 120.0f
#define RPM_N 35
#define RPM_MAX 7000.0f
#define RPM_RED_FROM 29          /* segment 29 starts at 5800 r/min */
#define AUX_N 24
#define AUX_X 544
#define AUX_W 240

static struct {
    lv_obj_t *band_win, *band, *band_txt, *head, *head_right;
    lv_obj_t *head_lbl, *band_txt2;     /* portrait only: the header's second row (NULL in landscape) */
    lv_obj_t *st_txt2;                  /* portrait only: the status line's second row */
    lv_obj_t *rpmbar, *rpm_mark, *div1, *div2;
    lv_obj_t *c_val, *c_num, *c_sub1, *c_sub2;
    lv_obj_t *frame, *spd_lbl, *spd, *kmh, *rpm;
    lv_obj_t *aux_title, *aux_jp, *aux_num, *aux_unit, *aux_bar, *aux_mark[2], *aux_lab[4], *aux_sub1, *aux_sub2;
    lv_obj_t *underline[4];
    lv_obj_t *st_line, *st_sq[5], *st_txt, *time;
    lv_obj_t *ll[20], *ll_time;         /* link lost: the big notice that covers the gauges */
    int ll_n;
} n;

/* where the builder put the parts the update moves or measures */
static struct {
    int rpm_x, rpm_w;                   /* RPM strip */
    int aux_x, aux_w;                   /* lower-right (portrait: right column, lower) tile */
    int st_x, st_x_stale;               /* status text: after one square, after five */
    int head_w;                         /* portrait: room for the header's second row */
} G;

/* gauges glide between readings (ui_glide); numerals do not */
static ui_glide_t g_rpm, g_temp, g_aux;
static uint32_t g_ms = UI_ANIM_GLIDE_MS, g_temp_ms = UI_ANIM_GLIDE_SLOW_MS;
static bool s_band_snap;

/* what the layout should show this tick */
typedef struct {
    int      band;                      /* 0 = header text, 1 = caution band, 2 = alarm band */
    char     head[120];
    int      head_cut;                  /* band: length of the "CAUTION // 注意" part, body starts 4 later */
    ui_col_t c_col, r_col;
    char     c_sub1[48], c_sub2[48];
    ui_col_t c_sub1_col, c_sub2_col;
    int      rpm_mark;                  /* r/min of the off-white marker, 0 = none */
    bool     rpm_blink;
    const char *aux_title, *aux_jp, *aux_unit;
    char     aux_val[12];
    ui_col_t aux_col;
    float    aux_min, aux_max, aux_v;
    bool     aux_has;                   /* false = "---", empty bar */
    bool     aux_hide;                  /* the whole lower-right tile is left empty */
    int      aux_marks;
    float    aux_mark[2];
    char     aux_lab[4][8];             /* scale: min, mark 1, mark 2, max */
    char     aux_sub1[48], aux_sub2[48];
    ui_col_t aux_sub1_col, aux_sub2_col;
    ui_col_t st_col;
    char     st[120];
    char     time[24];
} vm_t;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float temp_angle(float t) { return A0 + SWEEP * (clampf(t, T_MIN, T_MAX) - T_MIN) / (T_MAX - T_MIN); }

static int title_gap(const char *latin)
{
    return ui_text_width(&font_bc600_22, latin) + ui_space_width(&font_bc600_22) + 6;
}

/* "COOLANT" + kanji caption 6 px after the trailing space, as the mock-up's <tspan dx="6"> */
static lv_obj_t *title(lv_obj_t *p, int x, int y, const char *latin, const char *kanji, lv_obj_t **jp_out)
{
    lv_obj_t *l = ui_text(p, x, y, UI_START, &font_bc600_22, UI_O, latin);
    lv_obj_t *j = ui_text(p, x + title_gap(latin), y, UI_START, &font_jp_18, UI_O, kanji);
    if (jp_out) *jp_out = j;
    return l;
}

static lv_obj_t *hline(lv_obj_t *p, int x0, int x1, int y, int width, ui_col_t c)
{
    lv_point_t pts[2] = { { x0, y }, { x1, y } };
    return ui_path(p, pts, 2, width, c);
}

static void create_landscape(lv_obj_t *p)
{
    G.rpm_x = 16; G.rpm_w = 768; G.aux_x = AUX_X; G.aux_w = AUX_W; G.st_x = 38; G.st_x_stale = 112;

    /* header: plain text line, or a solid band */
    n.head = ui_text(p, 16, 28, UI_START, &font_bc600_22, UI_O, "");
    n.head_right = ui_text(p, 784, 28, UI_END, &font_bc600_22, UI_WH, "ESTIMA // SYSTEM");
    n.band_win = ui_reveal(p, 0, 0, 800, 36, UI_REVEAL_WIPE, false);
    n.band = ui_rect(n.band_win, 0, 0, 800, 36, UI_O);
    n.band_txt = ui_text(n.band_win, 16, 27, UI_START, &font_bc600_26, UI_K, "");

    /* RPM strip: 35 segments of 200 r/min, red from 5800, scale underneath */
    n.rpmbar = ui_segbar(p, 16, 40, 768, 28, RPM_N, 4, UI_O, UI_R, RPM_RED_FROM);
    for (int k = 0; k <= 7; k++) {
        float x = 16.0f + 768.0f * k / 7.0f;
        int lx = round_i(x) + (k == 7 ? -1 : k == 0 ? 1 : 0);
        ui_col_t c = k >= 6 ? UI_R : UI_O;
        char t[16];
        ui_rect(p, lx - 1, 71, 2, 6, c);
        snprintf(t, sizeof t, k == 7 ? "7 x1000 r/min" : "%d", k);
        if (k == 7) ui_text(p, 778, 90, UI_END, &font_bc600_14, c, t);
        else        ui_text(p, k == 0 ? 22 : round_i(x + 6), 90, UI_START, &font_bc600_14, c, t);
    }
    n.rpm_mark = ui_rect(p, 0, 36, 2, 36, UI_WH);
    n.div1 = hline(p, 16, 783, 96, 1, UI_O);

    /* left: coolant arc gauge 40..120 C; outer zone orange 105..110, red 110..120 */
    title(p, 16, 124, "COOLANT", "冷却水温", NULL);
    ui_arc(p, CX, CY, CR, 2, UI_O, A0, A0 + SWEEP);
    ui_arc(p, CX, CY, CR + 12, 4, UI_O, temp_angle(WARN_COOLANT_CAUTION_ON_C), temp_angle(WARN_COOLANT_ALARM_ON_C));
    ui_arc(p, CX, CY, CR + 12, 4, UI_R, temp_angle(WARN_COOLANT_ALARM_ON_C), A0 + SWEEP);
    n.c_val = ui_arc(p, CX, CY, CR, 14, UI_O, A0, A0);
    n.c_num = ui_text(p, 136, 298, UI_MIDDLE, &font_bc600_92, UI_O, "");
    ui_text(p, 136, 346, UI_MIDDLE, &font_bc600_24, UI_O, DEGC);
    ui_text(p, 50, 364, UI_MIDDLE, &font_bc600_14, UI_O, "40");
    ui_text(p, 222, 364, UI_MIDDLE, &font_bc600_14, UI_R, "120");
    n.c_sub1 = ui_text(p, 16, 398, UI_START, &font_bc600_18, UI_G, "");
    n.c_sub2 = ui_text(p, 16, 420, UI_START, &font_bc600_18, UI_R, "");

    /* centre: speed frame with corner brackets */
    static const lv_point_t frame[5] = { { 276, 108 }, { 523, 108 }, { 523, 424 }, { 276, 424 }, { 276, 108 } };
    n.frame = ui_path(p, frame, 5, 1, UI_O);
    /* corner brackets, 3 px: { x, y, w, h } of the horizontal and the vertical arm */
    static const int16_t br[8][4] = {
        { 269, 101, 21, 3 }, { 269, 101, 3, 21 },   { 510, 101, 21, 3 }, { 528, 101, 3, 21 },
        { 269, 428, 21, 3 }, { 269, 410, 3, 21 },   { 510, 428, 21, 3 }, { 528, 410, 3, 21 } };
    for (int i = 0; i < 8; i++) ui_rect(p, br[i][0], br[i][1], br[i][2], br[i][3], UI_O);
    n.spd_lbl = ui_text(p, 290, 136, UI_START, &font_bc600_20, UI_O, "CURRENT SPEED");
    ui_text(p, 290, 160, UI_START, &font_jp_18, UI_O, "速度");
    n.spd = ui_text(p, 400, 332, UI_MIDDLE, &font_bc600_168, UI_WH, "");
    n.kmh = ui_text(p, 400, 372, UI_MIDDLE, &font_bc600_26, UI_WH, "km/h");
    ui_text(p, 290, 412, UI_START, &font_bc600_16, UI_O, "ESTIMA ACR30W");
    ui_text(p, 510, 412, UI_END, &font_bc600_16, UI_O, "2AZ-FE");

    /* right, top: RPM digits */
    title(p, 544, 124, "ENGINE", "回転数", NULL);
    n.rpm = ui_text(p, 724, 194, UI_END, &font_bc600_72, UI_O, "");
    ui_text(p, 732, 194, UI_START, &font_bc600_20, UI_O, "r/min");
    n.div2 = hline(p, 544, 783, 214, 1, UI_O);

    /* right, bottom: battery (or the value a caution is about) */
    n.aux_title = title(p, AUX_X, 244, "BATTERY", "電圧", &n.aux_jp);
    n.aux_num = ui_text(p, 724, 314, UI_END, &font_bc600_72, UI_O, "");
    n.aux_unit = ui_text(p, 732, 314, UI_START, &font_bc600_28, UI_O, "V");
    n.aux_bar = ui_segbar(p, AUX_X, 330, AUX_W, 18, AUX_N, 3, UI_O, UI_O, 0);
    for (int i = 0; i < 2; i++) n.aux_mark[i] = ui_rect(p, 0, 326, 2, 28, UI_R);
    n.aux_lab[0] = ui_text(p, AUX_X, 370, UI_START, &font_bc600_14, UI_O, "");
    n.aux_lab[1] = ui_text(p, AUX_X, 370, UI_MIDDLE, &font_bc600_14, UI_R, "");
    n.aux_lab[2] = ui_text(p, AUX_X, 370, UI_MIDDLE, &font_bc600_14, UI_R, "");
    n.aux_lab[3] = ui_text(p, AUX_X + AUX_W, 370, UI_END, &font_bc600_14, UI_O, "");
    n.aux_sub1 = ui_text(p, AUX_X, 398, UI_START, &font_bc600_18, UI_G, "");
    n.aux_sub2 = ui_text(p, AUX_X, 420, UI_START, &font_bc600_18, UI_O, "");

    /* link lost: dashed underline under each held value */
    static const int16_t ul[4][3] = { { 76, 196, 312 }, { 320, 480, 346 }, { 604, 724, 204 }, { 604, 724, 322 } };
    for (int i = 0; i < 4; i++) {
        n.underline[i] = hline(p, ul[i][0], ul[i][1], ul[i][2], 3, UI_O);
        ui_path_dashed(n.underline[i], true);
    }

    /* status line */
    n.st_line = hline(p, 16, 783, 436, 1, UI_G);
    for (int q = 0; q < 5; q++) {
        n.st_sq[q] = ui_rect(p, 16 + q * 18, 452, 12, 12, UI_G);
        ui_blink_add(n.st_sq[q], UI_BLINK_SLOW_MS, (uint16_t)((UI_BLINK_SLOW_MS - 200 * q) % UI_BLINK_SLOW_MS));     /* blink in turn */
    }
    n.st_txt = ui_text(p, 38, 464, UI_START, &font_bc600_20, UI_G, "");
    n.time = ui_text(p, 784, 464, UI_END, &font_bc600_20, UI_O, "");
}

/* Portrait, 480x800. Top to bottom: a two-row header (or band), the RPM strip across the full
 * width, the speed as the hero in its bracketed frame, then two columns: the coolant arc on the
 * left, engine speed over battery on the right; the status line (two rows) at the bottom. */
static void create_portrait(lv_obj_t *p)
{
    enum {
        M = UI_MARGIN, R = UI_W - UI_MARGIN,            /* 16 .. 464 */
        HEAD_H = 72, HEAD_Y1 = 28, HEAD_Y2 = 61,        /* header rows (baselines) and band height */
        RPM_Y = 80, RPM_H = 32,
        FR_X0 = M, FR_X1 = R, FR_Y0 = 151, FR_Y1 = 389, /* speed frame: outer edge of the brackets */
        COL_Y = 420,                                    /* tile titles */
        PCX = 120, PCY = 546, PCR = 88,                    /* coolant arc */
        RX = 236,                                       /* right column */
        SUB_Y = 674,                                    /* the two caption rows of both columns */
        ST_Y = 720,                                     /* status rule */
    };
    G.rpm_x = M; G.rpm_w = R - M; G.aux_x = RX; G.aux_w = R - RX; G.st_x = 38; G.st_x_stale = 112;
    G.head_w = R - M;

    /* header: row 1 "SYSTEM STATUS" + name, row 2 the message; the band covers both rows */
    n.head_lbl = ui_text(p, M, HEAD_Y1, UI_START, &font_bc600_22, UI_O, "");
    n.head_right = ui_text(p, R, HEAD_Y1, UI_END, &font_bc600_22, UI_WH, "ESTIMA // SYSTEM");
    n.head = ui_text(p, M, HEAD_Y2, UI_START, &font_bc600_26, UI_O, "");
    n.band_win = ui_reveal(p, 0, 0, UI_W, HEAD_H, UI_REVEAL_WIPE, false);
    n.band = ui_rect(n.band_win, 0, 0, UI_W, HEAD_H, UI_O);
    n.band_txt = ui_text(n.band_win, M, HEAD_Y1, UI_START, &font_bc600_26, UI_K, "");
    ui_text(n.band_win, R, HEAD_Y1, UI_END, &font_bc600_26, UI_K, "ESTIMA // SYSTEM");
    n.band_txt2 = ui_text(n.band_win, M, HEAD_Y2, UI_START, &font_bc600_26, UI_K, "");

    /* RPM strip: the same 35 segments of 200 r/min, scale underneath. There is no room for both
     * "6" and "7 x1000 r/min" at this width, so the red "6" gives way: its tick stays. */
    n.rpmbar = ui_segbar(p, M, RPM_Y, R - M, RPM_H, RPM_N, 3, UI_O, UI_R, RPM_RED_FROM);
    for (int k = 0; k <= 7; k++) {
        float x = (float)M + (float)(R - M) * k / 7.0f;
        int lx = round_i(x) + (k == 7 ? -1 : k == 0 ? 1 : 0);
        ui_col_t c = k >= 6 ? UI_R : UI_O;
        ui_rect(p, lx - 1, RPM_Y + RPM_H + 3, 2, 6, c);
        if (k == 7)     ui_text(p, R - 6, RPM_Y + RPM_H + 24, UI_END, &font_bc600_14, c, "7 x1000 r/min");
        else if (k < 6) {
            char t[4];
            snprintf(t, sizeof t, "%d", k);
            ui_text(p, k == 0 ? M + 6 : round_i(x + 6), RPM_Y + RPM_H + 24, UI_START, &font_bc600_14, c, t);
        }
    }
    n.rpm_mark = ui_rect(p, 0, RPM_Y - 4, 2, RPM_H + 8, UI_WH);
    n.div1 = hline(p, M, R - 1, RPM_Y + RPM_H + 31, 1, UI_O);

    /* speed: the hero, in the bracketed frame */
    const lv_point_t frame[5] = { { FR_X0 + 7, FR_Y0 + 7 }, { FR_X1 - 8, FR_Y0 + 7 }, { FR_X1 - 8, FR_Y1 - 7 },
                                  { FR_X0 + 7, FR_Y1 - 7 }, { FR_X0 + 7, FR_Y0 + 7 } };
    n.frame = ui_path(p, frame, 5, 1, UI_O);
    const int16_t br[8][4] = {
        { FR_X0, FR_Y0, 21, 3 }, { FR_X0, FR_Y0, 3, 21 },   { FR_X1 - 21, FR_Y0, 21, 3 }, { FR_X1 - 3, FR_Y0, 3, 21 },
        { FR_X0, FR_Y1 - 3, 21, 3 }, { FR_X0, FR_Y1 - 21, 3, 21 },   { FR_X1 - 21, FR_Y1 - 3, 21, 3 }, { FR_X1 - 3, FR_Y1 - 21, 3, 21 } };
    for (int i = 0; i < 8; i++) ui_rect(p, br[i][0], br[i][1], br[i][2], br[i][3], UI_O);
    n.spd_lbl = ui_text(p, FR_X0 + 21, FR_Y0 + 35, UI_START, &font_bc600_20, UI_O, "CURRENT SPEED");
    ui_text(p, FR_X0 + 21, FR_Y0 + 59, UI_START, &font_jp_18, UI_O, "速度");
    n.kmh = ui_text(p, FR_X1 - 22, FR_Y0 + 35, UI_END, &font_bc600_26, UI_WH, "km/h");
    n.spd = ui_text(p, UI_W / 2, FR_Y1 - 51, UI_MIDDLE, &font_bc600_176, UI_WH, "");
    ui_text(p, FR_X0 + 21, FR_Y1 - 19, UI_START, &font_bc600_16, UI_O, "ESTIMA ACR30W");
    ui_text(p, FR_X1 - 22, FR_Y1 - 19, UI_END, &font_bc600_16, UI_O, "2AZ-FE");

    /* left column: coolant arc gauge 40..120 C, outer zone orange 105..110, red 110..120 */
    title(p, M, COL_Y, "COOLANT", "冷却水温", NULL);
    ui_arc(p, PCX, PCY, PCR, 2, UI_O, A0, A0 + SWEEP);
    ui_arc(p, PCX, PCY, PCR + 12, 4, UI_O, temp_angle(WARN_COOLANT_CAUTION_ON_C), temp_angle(WARN_COOLANT_ALARM_ON_C));
    ui_arc(p, PCX, PCY, PCR + 12, 4, UI_R, temp_angle(WARN_COOLANT_ALARM_ON_C), A0 + SWEEP);
    n.c_val = ui_arc(p, PCX, PCY, PCR, 14, UI_O, A0, A0);
    n.c_num = ui_text(p, PCX, PCY + 28, UI_MIDDLE, &font_bc600_92, UI_O, "");
    ui_text(p, PCX, PCY + 72, UI_MIDDLE, &font_bc600_24, UI_O, DEGC);
    ui_text(p, PCX - 79, PCY + 88, UI_MIDDLE, &font_bc600_14, UI_O, "40");
    ui_text(p, PCX + 79, PCY + 88, UI_MIDDLE, &font_bc600_14, UI_R, "120");
    n.c_sub1 = ui_text(p, M, SUB_Y, UI_START, &font_bc600_18, UI_G, "");
    n.c_sub2 = ui_text(p, M, SUB_Y + 22, UI_START, &font_bc600_18, UI_R, "");

    /* right column, upper: RPM digits */
    title(p, RX, COL_Y, "ENGINE", "回転数", NULL);
    n.rpm = ui_text(p, R - 52, COL_Y + 68, UI_END, &font_bc600_72, UI_O, "");
    ui_text(p, R - 44, COL_Y + 68, UI_START, &font_bc600_20, UI_O, "r/min");
    n.div2 = hline(p, RX, R - 1, COL_Y + 88, 1, UI_O);

    /* right column, lower: battery (or the value a caution is about) */
    const int ay = COL_Y + 114;
    n.aux_title = title(p, RX, ay, "BATTERY", "電圧", &n.aux_jp);
    n.aux_num = ui_text(p, R - 52, ay + 66, UI_END, &font_bc600_72, UI_O, "");
    n.aux_unit = ui_text(p, R - 44, ay + 66, UI_START, &font_bc600_28, UI_O, "V");
    n.aux_bar = ui_segbar(p, RX, ay + 82, R - RX, 18, AUX_N, 3, UI_O, UI_O, 0);
    for (int i = 0; i < 2; i++) n.aux_mark[i] = ui_rect(p, 0, ay + 78, 2, 26, UI_R);
    n.aux_lab[0] = ui_text(p, RX, ay + 120, UI_START, &font_bc600_14, UI_O, "");
    n.aux_lab[1] = ui_text(p, RX, ay + 120, UI_MIDDLE, &font_bc600_14, UI_R, "");
    n.aux_lab[2] = ui_text(p, RX, ay + 120, UI_MIDDLE, &font_bc600_14, UI_R, "");
    n.aux_lab[3] = ui_text(p, R, ay + 120, UI_END, &font_bc600_14, UI_O, "");
    n.aux_sub1 = ui_text(p, RX, SUB_Y, UI_START, &font_bc600_18, UI_G, "");
    n.aux_sub2 = ui_text(p, RX, SUB_Y + 22, UI_START, &font_bc600_18, UI_O, "");

    /* link lost: dashed underline under each held value */
    const int16_t ul[4][3] = { { PCX - 60, PCX + 60, PCY + 42 }, { UI_W / 2 - 80, UI_W / 2 + 80, FR_Y1 - 37 },
                               { R - 172, R - 52, COL_Y + 77 }, { R - 172, R - 52, ay + 74 } };
    for (int i = 0; i < 4; i++) {
        n.underline[i] = hline(p, ul[i][0], ul[i][1], ul[i][2], 3, UI_O);
        ui_path_dashed(n.underline[i], true);
    }

    /* status line: two rows, the time at the end of the second */
    n.st_line = hline(p, M, R - 1, ST_Y, 1, UI_G);
    for (int q = 0; q < 5; q++) {
        n.st_sq[q] = ui_rect(p, M + q * 18, ST_Y + 16, 12, 12, UI_G);
        ui_blink_add(n.st_sq[q], UI_BLINK_SLOW_MS, (uint16_t)((UI_BLINK_SLOW_MS - 200 * q) % UI_BLINK_SLOW_MS));
    }
    n.st_txt = ui_text(p, G.st_x, ST_Y + 28, UI_START, &font_bc600_20, UI_G, "");
    n.st_txt2 = ui_text(p, G.st_x, ST_Y + 54, UI_START, &font_bc600_20, UI_G, "");
    n.time = ui_text(p, R, ST_Y + 54, UI_END, &font_bc600_20, UI_O, "");
}

/* Link lost: the gauges have nothing true to show, so a notice in the same look covers them:
 * black panel from under the band to above the status rule, bracketed frame, big letters.
 * Built last, so it sits on top; shown only while WARN_LINK_LOST is on top. */
static void ll_add(lv_obj_t *o) { if (n.ll_n < (int)(sizeof n.ll / sizeof n.ll[0])) n.ll[n.ll_n++] = o; }

static void create_link_lost(lv_obj_t *p, int top, int bottom)
{
    const int x0 = UI_MARGIN, x1 = UI_W - UI_MARGIN, y0 = top + 20, y1 = bottom - 16, cx = UI_W / 2;
    n.ll_n = 0;
    ll_add(ui_rect(p, 0, top, UI_W, bottom - top, UI_K));
    const lv_point_t frame[5] = { { x0 + 7, y0 + 7 }, { x1 - 8, y0 + 7 }, { x1 - 8, y1 - 7 }, { x0 + 7, y1 - 7 }, { x0 + 7, y0 + 7 } };
    ll_add(ui_path(p, frame, 5, 1, UI_O));
    const int16_t br[8][4] = {
        { x0, y0, 21, 3 }, { x0, y0, 3, 21 },   { x1 - 21, y0, 21, 3 }, { x1 - 3, y0, 3, 21 },
        { x0, y1 - 3, 21, 3 }, { x0, y1 - 21, 3, 21 },   { x1 - 21, y1 - 3, 21, 3 }, { x1 - 3, y1 - 21, 3, 21 } };
    for (int i = 0; i < 8; i++) ll_add(ui_rect(p, br[i][0], br[i][1], br[i][2], br[i][3], UI_O));
    ll_add(ui_text(p, x0 + 21, y0 + 35, UI_START, &font_bc600_20, UI_O, "OBD LINK"));
    ll_add(ui_text(p, x1 - 22, y0 + 35, UI_END, &font_bc600_20, UI_O, "NO DATA"));
    int y;
    if (DASH_PORTRAIT) {
        const int mid = (y0 + y1) / 2;
        ll_add(ui_text(p, cx, mid - 90, UI_MIDDLE, &font_bc600_190, UI_O, "LINK"));
        ll_add(ui_text(p, cx, mid + 70, UI_MIDDLE, &font_bc600_190, UI_O, "LOST"));
        y = mid + 134;
    } else {
        ll_add(ui_text(p, cx, y0 + 196, UI_MIDDLE, &font_bc600_190, UI_O, "LINK LOST"));
        y = y0 + 246;
    }
    ll_add(ui_text(p, cx, y, UI_MIDDLE, &font_jp_32, UI_O, "通信断"));
    n.ll_time = ui_text(p, cx, y + 56, UI_MIDDLE, &font_bc600_44, UI_WH, "");
    ll_add(n.ll_time);
    ll_add(ui_text(p, cx, y + 90, UI_MIDDLE, &font_bc600_22, UI_O, "OBD ADAPTER SILENT"));
    for (int i = 0; i < n.ll_n; i++) ui_show(n.ll[i], false);
}

void scr_normal_create(lv_obj_t *p)
{
    if (DASH_PORTRAIT) { create_portrait(p);  create_link_lost(p, 72, 716); }
    else               { create_landscape(p); create_link_lost(p, 36, 432); }
}

/* ------------------------------------------------------------------ what to show */

static void aux_battery(vm_t *v, const car_data_t *car)
{
    v->aux_title = "BATTERY"; v->aux_jp = "電圧"; v->aux_unit = "V";
    snprintf(v->aux_val, sizeof v->aux_val, "%.1f", (double)car->batt_v);
    v->aux_col = UI_O;
    v->aux_min = 10.0f; v->aux_max = 16.0f; v->aux_v = car->batt_v; v->aux_has = true;
    v->aux_marks = 2; v->aux_mark[0] = WARN_LOWBATT_ON_V; v->aux_mark[1] = WARN_OVERVOLT_ON_V;
    strcpy(v->aux_lab[0], "10"); snprintf(v->aux_lab[1], 8, "%.1f", (double)WARN_LOWBATT_ON_V);
    snprintf(v->aux_lab[2], 8, "%.0f", (double)WARN_OVERVOLT_ON_V); strcpy(v->aux_lab[3], "16");
    if (car->rpm < WARN_ENGINE_OFF_RPM)       { strcpy(v->aux_sub1, "ENGINE OFF // ON BATTERY"); v->aux_sub1_col = UI_O; }
    else if (car->rpm <= WARN_ENGINE_RUN_RPM) { strcpy(v->aux_sub1, "ENGINE STARTING"); v->aux_sub1_col = UI_O; }
    else if (car->batt_v < WARN_CHARGE_ON_V)  { strcpy(v->aux_sub1, "CHARGE LOW"); v->aux_sub1_col = UI_O; }
    else                                      { strcpy(v->aux_sub1, "CHARGING OK"); v->aux_sub1_col = UI_G; }
    strcpy(v->aux_sub2, "K-LINE 9600 BAUD"); v->aux_sub2_col = UI_O;
}

/* the lower-right tile shows another value; battery voltage moves to its second caption */
static void aux_other(vm_t *v, const car_data_t *car, const char *title_s, const char *jp, const char *unit,
                      float min, float max, float val, bool has)
{
    v->aux_title = title_s; v->aux_jp = jp; v->aux_unit = unit;
    v->aux_col = UI_WH;
    v->aux_min = min; v->aux_max = max; v->aux_v = val; v->aux_has = has;
    v->aux_marks = 0;
    v->aux_lab[1][0] = v->aux_lab[2][0] = '\0';
    v->aux_sub1_col = UI_R;
    if (warn_field_ok(car, CAR_F_BATT)) snprintf(v->aux_sub2, sizeof v->aux_sub2, "BATTERY %.1f V", (double)car->batt_v);
    else                                strcpy(v->aux_sub2, "BATTERY --- V");
    v->aux_sub2_col = UI_O;
    if (!has) strcpy(v->aux_val, "---");
}

static void band(vm_t *v, int level, const char *fmt, ...)
{
    char body[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof body, fmt, ap);
    va_end(ap);
    const char *lv = level == 2 ? "WARNING // 警告" : "CAUTION // 注意";
    v->band = level;
    v->head_cut = (int)strlen(lv);
    snprintf(v->head, sizeof v->head, "%s // %s", lv, body);
}

static void build(vm_t *v, const car_data_t *car, const warn_out_t *out)
{
    memset(v, 0, sizeof *v);
    strcpy(v->head, "SYSTEM STATUS: NORMAL OPERATION // 通常運転");
    v->c_col = v->r_col = UI_O;
    strcpy(v->c_sub1, "NORMAL 85 - 95 " DEGC); v->c_sub1_col = UI_G;
    snprintf(v->c_sub2, sizeof v->c_sub2, "CAUTION %.0f // ALARM %.0f",
             (double)WARN_COOLANT_CAUTION_ON_C, (double)WARN_COOLANT_ALARM_ON_C);
    v->c_sub2_col = UI_R;
    aux_battery(v, car);
    v->st_col = UI_G;
    strcpy(v->st, "STATUS: ALL SYSTEMS NOMINAL // 全系統正常");
    fmt_uptime(v->time, sizeof v->time, car->now_ms);

    char code[6], t[16];
    float trim = car->stft_pct + car->ltft_pct;

    switch (out->top) {
        case WARN_COOLANT_CAUTION:
            band(v, 1, "COOLANT HIGH %d " DEGC " // 水温上昇", round_i(car->coolant_c));
            v->c_col = UI_WH;
            snprintf(v->c_sub1, sizeof v->c_sub1, "OVER %.0f " DEGC " // EASE OFF", (double)WARN_COOLANT_CAUTION_ON_C);
            v->c_sub1_col = UI_WH;
            snprintf(v->c_sub2, sizeof v->c_sub2, "ALARM AT %.0f " DEGC, (double)WARN_COOLANT_ALARM_ON_C);
            v->st_col = UI_O;
            strcpy(v->st, "STATUS: COOLANT HIGH // REDUCE LOAD // 水温上昇");
            break;

        case WARN_ENGINE_COLD:
        case WARN_COLD_OVER_REV:
            snprintf(v->c_sub1, sizeof v->c_sub1, "COLD // UNDER %.0f " DEGC, (double)WARN_COLD_BELOW_C);
            snprintf(v->c_sub2, sizeof v->c_sub2, "KEEP REVS UNDER %.0f", (double)WARN_COLD_REV_ON_RPM);
            v->c_sub1_col = v->c_sub2_col = UI_WH;
            v->rpm_mark = (int)WARN_COLD_REV_ON_RPM;
            if (out->top == WARN_ENGINE_COLD) {
                strcpy(v->head, "SYSTEM STATUS: ENGINE COLD // 暖機中");
                v->st_col = UI_WH;
                strcpy(v->st, "STATUS: WARMING UP // KEEP REVS LOW // 暖機中");
            } else {
                band(v, 1, "ENGINE COLD // EASE OFF // 暖機中");
                v->r_col = UI_WH;
                v->st_col = UI_O;
                snprintf(v->st, sizeof v->st, "STATUS: COLD ENGINE // %d ABOVE %.0f r/min // 暖機中",
                         round_i(car->rpm / 10.0f) * 10, (double)WARN_COLD_REV_ON_RPM);
            }
            break;

        case WARN_CHARGING_FAULT:
            band(v, 1, "CHARGE VOLTAGE LOW // 充電異常");
            v->aux_col = UI_WH;
            snprintf(v->aux_sub1, sizeof v->aux_sub1, "CHARGE LOW // UNDER %.1f V", (double)WARN_CHARGE_ON_V);
            v->aux_sub1_col = UI_R;
            strcpy(v->aux_sub2, "RUNNING ON BATTERY ONLY"); v->aux_sub2_col = UI_WH;
            v->st_col = UI_O;
            strcpy(v->st, "STATUS: CHARGE VOLTAGE LOW // SWITCH OFF LOADS // 充電異常");
            break;

        case WARN_OVER_VOLTAGE:
            band(v, 2, "OVER-VOLTAGE %.1f V // 過電圧", (double)car->batt_v);
            v->aux_col = UI_WH;
            snprintf(v->aux_sub1, sizeof v->aux_sub1, "OVER %.1f V // REGULATOR FAULT", (double)WARN_OVERVOLT_ON_V);
            v->aux_sub1_col = UI_R;
            strcpy(v->aux_sub2, "HAVE IT CHECKED NOW"); v->aux_sub2_col = UI_WH;
            v->st_col = UI_R;
            snprintf(v->st, sizeof v->st, "STATUS: OVER-VOLTAGE // %.1f V ABOVE %.1f V // 過電圧",
                     (double)car->batt_v, (double)WARN_OVERVOLT_ON_V);
            break;

        case WARN_OVER_REV:
            band(v, 2, "OVER-REV // EASE OFF // 過回転");
            v->r_col = UI_WH;
            v->rpm_blink = true;
            v->st_col = UI_R;
            snprintf(v->st, sizeof v->st, "STATUS: OVER-REV // %d ABOVE %.0f r/min // 過回転",
                     round_i(car->rpm / 10.0f) * 10, (double)WARN_OVERREV_ON_RPM);
            break;

        case WARN_MISFIRE:
            car_dtc_to_text(out->misfire_code, code);
            band(v, 2, "ENGINE MISFIRE %s // 失火", code);
            v->r_col = UI_WH;
            v->st_col = UI_R;
            if ((out->misfire_code & 0xF) == 0) strcpy(v->st, "STATUS: RANDOM MISFIRE // EASE OFF // 失火");
            else snprintf(v->st, sizeof v->st, "STATUS: MISFIRE CYLINDER %d // EASE OFF // 失火", out->misfire_code & 0xF);
            break;

        case WARN_LINK_LOST:
            band(v, 1, "LINK LOST // NO DATA // 通信断");
            fmt_mmss(t, sizeof t, out->link_lost_ms);
            strcpy(v->c_sub1, "LAST KNOWN VALUE");
            snprintf(v->c_sub2, sizeof v->c_sub2, "NO DATA FOR %s", t);
            v->c_sub1_col = v->c_sub2_col = UI_O;
            strcpy(v->aux_sub1, "LAST KNOWN VALUE");
            strcpy(v->aux_sub2, "OBD ADAPTER SILENT");
            v->aux_sub1_col = v->aux_sub2_col = UI_O;
            v->st_col = UI_O;
            snprintf(v->st, sizeof v->st, "RECONNECTING // TRY %d // 再接続中", car->reconnect_try);
            snprintf(v->time, sizeof v->time, "NO DATA %s", t);
            break;

        case WARN_SENSOR_FAULT: {
            uint16_t d = out->dead & CAR_F_TILES;
            const char *what = d == CAR_F_COOLANT ? "COOLANT" : d == CAR_F_RPM ? "ENGINE SPEED" :
                               d == CAR_F_SPEED ? "VEHICLE SPEED" : d == CAR_F_BATT ? "BATTERY VOLTAGE" : "SEVERAL";
            if (d == CAR_F_BATT || d == CAR_F_RPM || d == CAR_F_SPEED) band(v, 1, "%s NO SIGNAL // 信号異常", what);
            else if (d == CAR_F_COOLANT)                               band(v, 1, "COOLANT SENSOR NO SIGNAL // 信号異常");
            else                                                       band(v, 1, "SEVERAL SIGNALS MISSING // 信号異常");
            v->st_col = UI_O;
            snprintf(v->st, sizeof v->st, "STATUS: %s SIGNAL%s MISSING // 信号異常", what, d == (d & -d) ? "" : "S");
            break;
        }

        case WARN_IAT_HIGH:
            band(v, 1, "INTAKE AIR HOT %d " DEGC " // 吸気高温", round_i(car->iat_c));
            aux_other(v, car, "INTAKE AIR", "吸気温", DEGC, -20.0f, 100.0f, car->iat_c, true);
            snprintf(v->aux_val, sizeof v->aux_val, "%d", round_i(car->iat_c));
            v->aux_marks = 1; v->aux_mark[0] = WARN_IAT_ON_C;
            strcpy(v->aux_lab[0], "-20"); snprintf(v->aux_lab[1], 8, "%.0f", (double)WARN_IAT_ON_C); strcpy(v->aux_lab[3], "100");
            snprintf(v->aux_sub1, sizeof v->aux_sub1, "OVER %.0f " DEGC " // HEAT SOAK", (double)WARN_IAT_ON_C);
            v->st_col = UI_O;
            strcpy(v->st, "STATUS: INTAKE AIR HOT // LESS POWER // 吸気高温");
            break;

        case WARN_FUEL_TRIM_LEAN:
        case WARN_FUEL_TRIM_RICH: {
            bool lean = out->top == WARN_FUEL_TRIM_LEAN;
            band(v, 1, "FUEL MIXTURE %s %+d %% // %s", lean ? "LEAN" : "RICH", round_i(trim), lean ? "燃料希薄" : "燃料過濃");
            aux_other(v, car, "FUEL TRIM", "燃料補正", "%", -40.0f, 40.0f, trim, true);
            snprintf(v->aux_val, sizeof v->aux_val, "%+d", round_i(trim));
            v->aux_marks = 2; v->aux_mark[0] = WARN_TRIM_RICH_ON_PCT; v->aux_mark[1] = WARN_TRIM_LEAN_ON_PCT;
            strcpy(v->aux_lab[0], "-40"); snprintf(v->aux_lab[1], 8, "%+.0f", (double)WARN_TRIM_RICH_ON_PCT);
            snprintf(v->aux_lab[2], 8, "%+.0f", (double)WARN_TRIM_LEAN_ON_PCT); strcpy(v->aux_lab[3], "+40");
            if (lean) snprintf(v->aux_sub1, sizeof v->aux_sub1, "LEAN // OVER %+.0f %%", (double)WARN_TRIM_LEAN_ON_PCT);
            else      snprintf(v->aux_sub1, sizeof v->aux_sub1, "RICH // UNDER %+.0f %%", (double)WARN_TRIM_RICH_ON_PCT);
            v->st_col = UI_O;
            if (lean) strcpy(v->st, "STATUS: RUNNING LEAN // CHECK FOR AIR LEAKS // 燃料希薄");
            else      strcpy(v->st, "STATUS: RUNNING RICH // HAVE IT CHECKED // 燃料過濃");
            break;
        }

        case WARN_TPS_FAULT: {
            bool have = (car->valid & CAR_F_THROTTLE) != 0;
            band(v, 1, "THROTTLE SENSOR FAULT // 開度異常");
            aux_other(v, car, "THROTTLE", "開度", "%", 0.0f, 100.0f, car->throttle_pct, have);
            if (have) snprintf(v->aux_val, sizeof v->aux_val, "%d", round_i(car->throttle_pct));
            strcpy(v->aux_lab[0], "0"); strcpy(v->aux_lab[3], "100");
            strcpy(v->aux_sub1, have ? "READING OUT OF RANGE" : "NO VALID READING");
            v->st_col = UI_O;
            strcpy(v->st, "STATUS: THROTTLE SIGNAL FAULT // 開度異常");
            break;
        }

        case WARN_O2_SENSOR_FAULT:
            band(v, 1, "O2 SENSOR NOT SWITCHING // 空燃比異常");
            aux_other(v, car, "O2 SENSOR", "空燃比", "V", 0.0f, 1.0f, car->o2_v, true);
            snprintf(v->aux_val, sizeof v->aux_val, "%.2f", (double)car->o2_v);
            v->aux_marks = 1; v->aux_mark[0] = WARN_O2_MID_V;
            strcpy(v->aux_lab[0], "0"); snprintf(v->aux_lab[1], 8, "%.2f", (double)WARN_O2_MID_V); strcpy(v->aux_lab[3], "1.0");
            strcpy(v->aux_sub1, car->o2_v > WARN_O2_MID_V ? "STUCK ON THE RICH SIDE" : "STUCK ON THE LEAN SIDE");
            v->st_col = UI_O;
            strcpy(v->st, "STATUS: O2 SENSOR FAULT // HAVE IT CHECKED // 空燃比異常");
            break;

        case WARN_CODES_STORED:         /* the reminder left behind by the check-engine page */
            snprintf(v->head, sizeof v->head, "SYSTEM STATUS: CHECK ENGINE // %d CODE%s // 故障記録",
                     car->dtc_count, car->dtc_count == 1 ? "" : "S");
            v->st_col = UI_O;
            car_dtc_to_text(car->dtc[0], code);
            if (car->dtc_count == 1) snprintf(v->st, sizeof v->st, "STATUS: FAULT CODE %s STORED // HAVE IT CHECKED // 故障記録", code);
            else snprintf(v->st, sizeof v->st, "STATUS: %d FAULT CODES STORED // HAVE IT CHECKED // 故障記録", car->dtc_count);
            break;

        case WARN_PENDING_CODES:
            car_dtc_to_text(out->pending_code, code);
            strcpy(v->head, "SYSTEM STATUS: PENDING FAULT CODE // 未確定");
            v->st_col = UI_WH;
            snprintf(v->st, sizeof v->st, "STATUS: PENDING %s // %d CODE%s NOT CONFIRMED // 未確定",
                     code, out->pending_new, out->pending_new == 1 ? "" : "S");
            break;

        case WARN_ENGINE_NOT_STARTED:   /* a calm notice, no band, no number: the battery tile stays empty */
            strcpy(v->head, "ENGINE NOT STARTED");
            v->aux_hide = true;
            v->st_col = UI_WH;
            strcpy(v->st, "STATUS: ENGINE NOT STARTED");
            break;

        case WARN_LONG_IDLE: {
            char up[24];
            fmt_uptime(up, sizeof up, out->idle_ms);
            strcpy(v->head, "SYSTEM STATUS: LONG IDLE // 停車中");
            v->st_col = UI_WH;
            snprintf(v->st, sizeof v->st, "STATUS: IDLING FOR %s // ENGINE RUNNING // 停車中", up + 3);
            break;
        }

        default:
            break;
    }
}

/* ------------------------------------------------------------------ draw it */

void scr_normal_enter(bool sweep)
{
    s_band_snap = true;                 /* the whole layout is opening: the band is simply there */
    if (sweep) {
        /* after the self-check the gauges rise from zero to their first reading */
        ui_glide_reset(&g_rpm, 0);
        ui_glide_reset(&g_temp, A0);
        ui_glide_reset(&g_aux, 0);
        g_ms = g_temp_ms = UI_ANIM_SWEEP_MS;
    } else {
        ui_glide_clear(&g_rpm);
        ui_glide_clear(&g_temp);
        ui_glide_clear(&g_aux);
    }
}

void scr_normal_update(const car_data_t *car, const warn_out_t *out, bool still)
{
    static vm_t v;
    build(&v, car, out);
    const bool stale = out->stale;
    /* a tile shows "---" when its value is missing (not while stale: then it is the last known value) */
    const uint16_t miss = stale ? 0 : (uint16_t)((out->missing | ~car->supported) & CAR_F_TILES);
    const ui_col_t st_col = v.st_col;

    /* header or band */
    /* the band wipes in over the header text and wipes out again; each keeps its last words meanwhile */
    ui_reveal_show(n.band_win, v.band != 0, s_band_snap ? 0 : v.band ? UI_ANIM_BAND_IN_MS : UI_ANIM_BAND_OUT_MS);
    s_band_snap = false;
    bool head_seen = v.band == 0 || ui_reveal_busy(n.band_win);
    ui_show(n.head, head_seen);
    ui_show(n.head_right, head_seen);
    if (n.head_lbl) ui_show(n.head_lbl, head_seen);
    if (v.band) ui_rect_col(n.band, v.band == 2 ? UI_R : UI_O);
    if (!n.band_txt2) {                 /* landscape: one line */
        if (v.band) ui_text_set(n.band_txt, v.head);
        else        ui_text_set(n.head, v.head);
    } else {                            /* portrait: "CAUTION // 注意" or "SYSTEM STATUS" above the message */
        static const lv_font_t *const row2[] = { &font_bc600_26, &font_bc600_24, &font_bc600_22 };
        const char *colon = strstr(v.head, ": ");
        int cut = v.band ? v.head_cut : colon ? (int)(colon - v.head) : 0;
        const char *msg = v.band ? v.head + cut + 4 : colon ? colon + 2 : v.head;
        char first[48];
        snprintf(first, sizeof first, "%.*s", cut, v.head);
        ui_text_set(v.band ? n.band_txt : n.head_lbl, first);
        ui_text_fit(v.band ? n.band_txt2 : n.head, msg, row2, 3, G.head_w);
    }

    /* RPM strip */
    bool rpm_ok = !(miss & CAR_F_RPM);
    float rpm_to = (!rpm_ok || stale) ? 0 : car->rpm < 0 ? 0 : car->rpm > RPM_MAX ? RPM_MAX : car->rpm;
    ui_segbar_set_value(n.rpmbar, ui_glide(&g_rpm, rpm_to, g_ms) / 200.0f);
    ui_segbar_hide_lit_from(n.rpmbar, v.rpm_blink && !ui_blink_on(car->now_ms, UI_BLINK_FAST_MS, still) ? RPM_RED_FROM : -1);
    ui_show(n.rpm_mark, v.rpm_mark > 0);
    if (v.rpm_mark > 0) lv_obj_set_x(n.rpm_mark, round_i((float)G.rpm_x + (float)G.rpm_w * v.rpm_mark / RPM_MAX) - 1);
    ui_path_dashed(n.div1, stale);
    ui_path_dashed(n.div2, stale);

    /* coolant */
    bool c_ok = !(miss & CAR_F_COOLANT);
    if (c_ok) ui_text_fmt(n.c_num, "%d", round_i(car->coolant_c));
    else {
        ui_text_set(n.c_num, "---");
        v.c_col = UI_WH;
        strcpy(v.c_sub1, "NO VALID READING"); v.c_sub1_col = UI_R;
        strcpy(v.c_sub2, "OTHER VALUES ARE LIVE"); v.c_sub2_col = UI_O;
    }
    ui_text_col(n.c_num, v.c_col);
    ui_arc_set(n.c_val, A0, ui_glide(&g_temp, (c_ok && !stale) ? temp_angle(car->coolant_c) : A0, g_temp_ms));
    ui_text_set(n.c_sub1, v.c_sub1); ui_text_col(n.c_sub1, v.c_sub1_col);
    ui_text_set(n.c_sub2, v.c_sub2); ui_text_col(n.c_sub2, v.c_sub2_col);

    /* speed */
    ui_path_dashed(n.frame, stale);
    ui_text_set(n.spd_lbl, stale ? "LAST KNOWN SPEED" : "CURRENT SPEED");
    if (miss & CAR_F_SPEED) ui_text_set(n.spd, "---");
    else                    ui_text_fmt(n.spd, "%d", round_i(car->speed_kmh));
    ui_text_col(n.spd, stale ? UI_O : UI_WH);
    ui_text_col(n.kmh, stale ? UI_O : UI_WH);

    /* RPM digits */
    if (rpm_ok) ui_text_fmt(n.rpm, "%d", round_i(car->rpm / 10.0f) * 10);
    else        ui_text_set(n.rpm, "---");
    ui_text_col(n.rpm, rpm_ok && !out->high_rev_flash ? v.r_col : UI_WH);     /* off-white for a moment at the high-revs cue */

    /* lower-right tile */
    bool is_batt = strcmp(v.aux_title, "BATTERY") == 0;
    if (is_batt && (miss & CAR_F_BATT)) {
        v.aux_has = false;
        strcpy(v.aux_val, "---"); v.aux_col = UI_WH;
        strcpy(v.aux_sub1, "NO VALID READING"); v.aux_sub1_col = UI_R;
        strcpy(v.aux_sub2, "OTHER VALUES ARE LIVE"); v.aux_sub2_col = UI_O;
    }
    ui_text_set(n.aux_title, v.aux_title);
    ui_text_set(n.aux_jp, v.aux_jp);
    ui_text_x(n.aux_jp, G.aux_x + title_gap(v.aux_title));
    ui_text_set(n.aux_num, v.aux_val);
    ui_text_col(n.aux_num, v.aux_col);
    ui_text_set(n.aux_unit, v.aux_unit);
    float span = v.aux_max - v.aux_min, frac = (v.aux_v - v.aux_min) / span;
    frac = frac < 0 ? 0 : frac > 1 ? 1 : frac;
    ui_segbar_set_value(n.aux_bar, ui_glide(&g_aux, (v.aux_has && !stale) ? frac * AUX_N : 0, g_ms));
    g_ms = UI_ANIM_GLIDE_MS;            /* only the first move after the self-check is the slow sweep */
    g_temp_ms = UI_ANIM_GLIDE_SLOW_MS;
    for (int i = 0; i < 2; i++) {
        bool on = i < v.aux_marks;
        int mx = G.aux_x + round_i(G.aux_w * (v.aux_mark[i] - v.aux_min) / span);
        ui_show(n.aux_mark[i], on);
        ui_show(n.aux_lab[1 + i], on);
        if (on) { lv_obj_set_x(n.aux_mark[i], mx - 1); ui_text_x(n.aux_lab[1 + i], mx); }
    }
    for (int i = 0; i < 4; i++) ui_text_set(n.aux_lab[i], v.aux_lab[i]);
    ui_text_set(n.aux_sub1, v.aux_sub1); ui_text_col(n.aux_sub1, v.aux_sub1_col);
    ui_text_set(n.aux_sub2, v.aux_sub2); ui_text_col(n.aux_sub2, v.aux_sub2_col);
    {
        lv_obj_t *const tile[] = { n.aux_title, n.aux_jp, n.aux_num, n.aux_unit, n.aux_bar, n.aux_lab[0], n.aux_lab[3],
                                   n.aux_sub1, n.aux_sub2 };
        for (unsigned i = 0; i < sizeof tile / sizeof tile[0]; i++) ui_show(tile[i], !v.aux_hide);
        if (v.aux_hide) for (int i = 0; i < 2; i++) { ui_show(n.aux_mark[i], false); ui_show(n.aux_lab[1 + i], false); }
    }

    for (int i = 0; i < 4; i++) ui_show(n.underline[i], stale);

    /* status line */
    ui_path_col(n.st_line, st_col);
    for (int q = 0; q < 5; q++) {
        ui_rect_col(n.st_sq[q], st_col);
        ui_show(n.st_sq[q], q == 0 || stale);
    }
    int st_x = stale ? G.st_x_stale : G.st_x;
    ui_text_x(n.st_txt, st_x);
    ui_text_col(n.st_txt, st_col);
    if (!n.st_txt2) {
        ui_text_set(n.st_txt, v.st);
    } else {                            /* portrait: breaks at a "//" onto the second row, before the time */
        ui_text_x(n.st_txt2, st_x);
        ui_text_col(n.st_txt2, st_col);
        status_rows(n.st_txt, n.st_txt2, v.st, v.time);
    }
    ui_text_set(n.time, v.time);

    /* link lost: the notice covers the gauges, which hold nothing true */
    const bool lost = out->top == WARN_LINK_LOST;
    if (lost) ui_text_set(n.ll_time, v.c_sub2);     /* "NO DATA FOR mm:ss" */
    for (int i = 0; i < n.ll_n; i++) ui_show(n.ll[i], lost);
}
