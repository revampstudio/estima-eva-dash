/* screen_boot.c - start-up self-check (mock-up v2 screen 1). The seven checks are ticked off
 * from real data: display, K-line init, ECU link, then a first reading of each tile value. */
#include "screens.h"

#define N WARN_BOOT_CHECKS

static const char *const s_row[N] = {
    DASH_PORTRAIT ? "DISPLAY 480 \xC3\x97 800" : "DISPLAY 800 \xC3\x97 480", "K-LINE 5-BAUD INIT // ADDR 13", "ECU LINK // HDR 81 13 F1",
    "COOLANT TEMP // PID 05", "ENGINE SPEED // PID 0C", "VEHICLE SPEED // PID 0D", "BATTERY VOLTAGE // ATRV" };

/* hexagon cells in drawing order, and which check each one stands for */
static const struct { const char *name; int check; float fx, fy; } s_cell[N] = {
    { "DISP", 0, -0.5f, -1 }, { "K-LINE", 1, 0.5f, -1 },
    { "TEMP", 3, -1, 0 }, { "ECU", 2, 0, 0 }, { "RPM", 4, 1, 0 },
    { "SPEED", 5, -0.5f, 1 }, { "VOLT", 6, 0.5f, 1 } };

static struct {
    lv_obj_t *row[N], *row_st[N], *pct, *prog, *hex[N], *cell_name[N], *cell_st[N], *count, *status, *time;
    lv_obj_t *status2;                  /* portrait only: second status row */
} b;

static ui_glide_t g_ok;             /* checks passed, gliding: drives the bar and the percentage */
static uint32_t s_enter_tick;       /* when the screen appeared: rows and cells come up one by one */

void scr_boot_enter(void)
{
    s_enter_tick = lv_tick_get();
    ui_glide_reset(&g_ok, 0);
}

static void cells(lv_obj_t *p, int cx, int cy, int dx, int dy, int r)
{
    for (int i = 0; i < N; i++) {
        float hx = cx + s_cell[i].fx * dx;                    /* 563.5 etc: the mock-up's half-pixel centres */
        int x = (int)(hx + 0.5f), y = cy + (int)(s_cell[i].fy * dy);
        b.hex[i] = ui_hex(p, hx, (float)y, r, 1, UI_O);
        b.cell_name[i] = ui_text(p, x, y + 2, UI_MIDDLE, &font_bc600_22, UI_O, s_cell[i].name);
        b.cell_st[i] = ui_text(p, x, y + 24, UI_MIDDLE, &font_bc600_16, UI_O, "- -");
        ui_blink_add(b.hex[i], UI_BLINK_SLOW_MS, 0);
        ui_blink_add(b.cell_name[i], UI_BLINK_SLOW_MS, 0);
        ui_blink_add(b.cell_st[i], UI_BLINK_SLOW_MS, 0);
    }
}

static void rows(lv_obj_t *p, int y0, int step, int x_status)
{
    for (int i = 0; i < N; i++) {
        b.row[i] = ui_text(p, 16, y0 + step * i, UI_START, &font_bc600_20, UI_O, s_row[i]);
        b.row_st[i] = ui_text(p, x_status, y0 + step * i, UI_END, &font_bc600_20, UI_O, "- -");
        ui_blink_add(b.row_st[i], UI_BLINK_SLOW_MS, 0);
    }
}

/* Portrait, 480x800: the name, the hexagon cluster centred under it, the check list, the bar. */
static void create_portrait(lv_obj_t *p)
{
    enum { M = UI_MARGIN, R = UI_W - UI_MARGIN, ST_Y = 720 };
    ui_text(p, M, 28, UI_START, &font_bc600_22, UI_O, "STARTUP SEQUENCE // 起動");
    ui_text(p, R, 28, UI_END, &font_bc600_22, UI_O, "VER 0.2");
    ui_rect(p, M, 40, R - M, 1, UI_O);

    ui_text(p, M, 104, UI_START, &font_bc600_64, UI_WH, "ESTIMA // SYSTEM");
    ui_text(p, M, 134, UI_START, &font_bc600_20, UI_O, "ACR30W ENGINE MONITOR // 2AZ-FE");

    cells(p, UI_W / 2, 278, 92, 80, 48);           /* a little smaller than landscape's 97 / 84 / 51 */
    b.count = ui_text(p, UI_W / 2, 436, UI_MIDDLE, &font_bc600_18, UI_O, "");

    rows(p, 476, 26, R);
    ui_text(p, M, 670, UI_START, &font_bc600_20, UI_O, "ACTIVATION // 起動中");
    b.pct = ui_text(p, R, 670, UI_END, &font_bc600_20, UI_WH, "");
    b.prog = ui_segbar(p, M, 678, R - M, 20, 24, 4, UI_O, UI_O, 0);

    ui_rect(p, M, ST_Y, R - M, 1, UI_O);
    lv_obj_t *sq = ui_rect(p, M, ST_Y + 16, 12, 12, UI_O);
    ui_blink_add(sq, UI_BLINK_SLOW_MS, 0);
    b.status = ui_text(p, 38, ST_Y + 28, UI_START, &font_bc600_20, UI_O, "");
    b.status2 = ui_text(p, 38, ST_Y + 54, UI_START, &font_bc600_20, UI_O, "");
    b.time = ui_text(p, R, ST_Y + 54, UI_END, &font_bc600_20, UI_O, "");
}

static void create_landscape(lv_obj_t *p)
{
    ui_text(p, 16, 28, UI_START, &font_bc600_22, UI_O, "STARTUP SEQUENCE // 起動");
    ui_text(p, 784, 28, UI_END, &font_bc600_22, UI_O, "VER 0.2");
    ui_rect(p, 16, 40, 768, 1, UI_O);

    ui_text(p, 16, 108, UI_START, &font_bc600_64, UI_WH, "ESTIMA // SYSTEM");
    ui_text(p, 16, 138, UI_START, &font_bc600_20, UI_O, "ACR30W ENGINE MONITOR // 2AZ-FE");

    rows(p, 182, 28, 400);

    ui_text(p, 16, 388, UI_START, &font_bc600_20, UI_O, "ACTIVATION // 起動中");
    b.pct = ui_text(p, 400, 388, UI_END, &font_bc600_20, UI_WH, "");
    b.prog = ui_segbar(p, 16, 396, 384, 20, 24, 4, UI_O, UI_O, 0);

    cells(p, 612, 236, 97, 84, 56 - 5);
    b.count = ui_text(p, 612, 416, UI_MIDDLE, &font_bc600_18, UI_O, "");

    ui_rect(p, 16, 436, 768, 1, UI_O);
    lv_obj_t *sq = ui_rect(p, 16, 452, 12, 12, UI_O);
    ui_blink_add(sq, UI_BLINK_SLOW_MS, 0);
    b.status = ui_text(p, 38, 464, UI_START, &font_bc600_20, UI_O, "");
    b.time = ui_text(p, 784, 464, UI_END, &font_bc600_20, UI_O, "");
}

void scr_boot_create(lv_obj_t *p)
{
    if (DASH_PORTRAIT) create_portrait(p);
    else               create_landscape(p);
}

/* 0 = passed, 1 = being checked now, 2 = not reached yet */
static int check_state(int check, int ok) { return check < ok ? 0 : check == ok ? 1 : 2; }

void scr_boot_update(const car_data_t *car, const warn_out_t *out, bool still)
{
    static const char *const word[3] = { "OK", "WAIT", "- -" };
    static const ui_col_t col[3] = { UI_G, UI_WH, UI_O };
    int ok = out->boot_ok;
    char t[24];

    for (int i = 0; i < N; i++) {
        int st = check_state(i, ok);
        ui_text_col(b.row[i], st == 1 ? UI_WH : UI_O);
        ui_text_set(b.row_st[i], word[st]);
        ui_text_col(b.row_st[i], col[st]);
    }
    for (int i = 0; i < N; i++) {
        int st = check_state(s_cell[i].check, ok);
        ui_hex_style(b.hex[i], st == 2 ? 1 : 3, col[st]);
        ui_text_col(b.cell_name[i], col[st]);
        ui_text_set(b.cell_st[i], word[st]);
        ui_text_col(b.cell_st[i], col[st]);
    }
    /* only the item being checked blinks: give the others a "blink" that is always on */
    for (int i = 0; i < N; i++) {
        ui_blink_hold(b.row_st[i], check_state(i, ok) != 1);
        bool hold = check_state(s_cell[i].check, ok) != 1;
        ui_blink_hold(b.hex[i], hold);
        ui_blink_hold(b.cell_name[i], hold);
        ui_blink_hold(b.cell_st[i], hold);
    }

    /* build-up: row i and cell i appear UI_ANIM_BOOT_STEP_MS after the ones before */
    int built = still ? N : (int)(lv_tick_elaps(s_enter_tick) / UI_ANIM_BOOT_STEP_MS) + 1;
    for (int i = 0; i < N; i++) {
        bool on = i < built;
        ui_show(b.row[i], on);
        ui_show(b.row_st[i], on);
        ui_show(b.hex[i], on);
        ui_show(b.cell_name[i], on);
        ui_show(b.cell_st[i], on);
    }

    float okf = ui_glide(&g_ok, (float)ok, UI_ANIM_BOOT_BAR_MS);
    ui_text_fmt(b.pct, "%d %%", round_i(100.0f * okf / N));
    ui_segbar_set(b.prog, round_i(24.0f * okf / N));
    ui_text_fmt(b.count, "SUBSYSTEM CHECK // %d OF %d", ok, N);
    const char *st = ok >= N ? "STATUS: SELF-CHECK COMPLETE // 起動" : "STATUS: WAITING FOR ECU DATA // 接続中";
    fmt_uptime(t, sizeof t, car->now_ms);
    ui_text_set(b.time, t);
    if (!b.status2) ui_text_set(b.status, st);
    else            status_rows(b.status, b.status2, st, t);
}
