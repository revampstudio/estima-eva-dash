/* ui_kit.c - see ui_kit.h. Everything is drawn with the plain LVGL draw API
 * (rectangles, lines, triangles, arcs, labels); no images, gradients, shadows or opacity. */
#include "ui_kit.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define DEG (3.14159265358979f / 180.0f)

lv_color_t ui_col(ui_col_t c)
{
    switch (c) {
        case UI_O:  return lv_color_hex(0xFF8800);
        case UI_R:  return lv_color_hex(0xFF2200);
        case UI_G:  return lv_color_hex(0x3CFF6E);
        case UI_WH: return lv_color_hex(0xF0EAD6);
        default:    return lv_color_hex(0x000000);
    }
}

/* ------------------------------------------------------------------ basics */

static lv_obj_t *bare(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

static void free_user_data(lv_event_t *e)
{
    lv_free(lv_event_get_user_data(e));
}

/* A bare object whose look comes from `draw`, with `size` bytes of private state. */
static lv_obj_t *custom(lv_obj_t *parent, int x, int y, int w, int h, lv_event_cb_t draw, size_t size, void **state)
{
    lv_obj_t *o = bare(parent, x, y, w, h);
    void *st = lv_malloc_zeroed(size);
    lv_obj_set_user_data(o, st);
    lv_obj_add_event_cb(o, draw, LV_EVENT_DRAW_MAIN, st);
    lv_obj_add_event_cb(o, free_user_data, LV_EVENT_DELETE, st);
    *state = st;
    return o;
}

static void fill(lv_layer_t *layer, int x, int y, int w, int h, lv_color_t c)
{
    if (w <= 0 || h <= 0) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c;
    d.bg_opa = LV_OPA_COVER;
    lv_area_t a = { x, y, x + w - 1, y + h - 1 };
    lv_draw_rect(layer, &d, &a);
}

lv_obj_t *ui_panel(lv_obj_t *parent)
{
    return bare(parent, 0, 0, UI_W, UI_H);
}

lv_obj_t *ui_rect(lv_obj_t *parent, int x, int y, int w, int h, ui_col_t c)
{
    lv_obj_t *o = bare(parent, x, y, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, ui_col(c), 0);
    return o;
}

void ui_rect_col(lv_obj_t *rect, ui_col_t c)
{
    if (!lv_color_eq(lv_obj_get_style_bg_color(rect, 0), ui_col(c))) lv_obj_set_style_bg_color(rect, ui_col(c), 0);
}

lv_obj_t *ui_frame(lv_obj_t *parent, int x, int y, int w, int h, ui_col_t c)
{
    lv_obj_t *o = bare(parent, x, y, w, h);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, ui_col(c), 0);
    lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
    return o;
}

/* ------------------------------------------------------------------ blink registry */

#define BLINK_MAX 64
static struct { lv_obj_t *obj; uint16_t period, phase; bool want, hold; } s_blink[BLINK_MAX];
static int s_blink_n;
static bool s_blink_still;
static uint32_t s_blink_now;
#define BLINK_CYCLE 2000u               /* every blink period divides this */
static uint32_t s_blink_shift;          /* moves the cycle so that it began at the last ui_blink_restart() */

bool ui_blink_on(uint32_t now_ms, uint16_t period_ms, bool still)
{
    return still || ((now_ms % BLINK_CYCLE + s_blink_shift) % period_ms) < (uint32_t)(period_ms / 2);
}

void ui_blink_restart(uint32_t now_ms)
{
    s_blink_shift = BLINK_CYCLE - now_ms % BLINK_CYCLE;
}

static void set_hidden(lv_obj_t *o, bool hidden)
{
    if (lv_obj_is_hidden(o) != hidden) lv_obj_set_hidden(o, hidden);
}

void ui_blink_add(lv_obj_t *obj, uint16_t period_ms, uint16_t phase_ms)
{
    if (s_blink_n >= BLINK_MAX) return;
    s_blink[s_blink_n].obj = obj;
    s_blink[s_blink_n].period = period_ms;
    s_blink[s_blink_n].phase = phase_ms;
    s_blink[s_blink_n].want = !lv_obj_is_hidden(obj);
    s_blink[s_blink_n].hold = false;
    s_blink_n++;
}

void ui_blink_tick(uint32_t now_ms, bool still)
{
    s_blink_now = now_ms;
    s_blink_still = still;
    for (int i = 0; i < s_blink_n; i++) {
        bool on = s_blink[i].hold || ui_blink_on(now_ms + s_blink[i].phase, s_blink[i].period, still);
        set_hidden(s_blink[i].obj, !(s_blink[i].want && on));
    }
}

void ui_blink_hold(lv_obj_t *obj, bool hold)
{
    for (int i = 0; i < s_blink_n; i++) if (s_blink[i].obj == obj) s_blink[i].hold = hold;
}

void ui_show(lv_obj_t *obj, bool show)
{
    for (int i = 0; i < s_blink_n; i++) {
        if (s_blink[i].obj == obj) {
            s_blink[i].want = show;
            bool on = s_blink[i].hold || ui_blink_on(s_blink_now + s_blink[i].phase, s_blink[i].period, s_blink_still);
            set_hidden(obj, !(show && on));
            return;
        }
    }
    set_hidden(obj, !show);
}

/* ------------------------------------------------------------------ motion */

static bool s_anim_still;

void ui_anim_still(bool still)
{
    s_anim_still = still;
}

static void glide_exec(void *var, int32_t v)
{
    ui_glide_t *g = var;
    g->shown = g->from + (g->to - g->from) * (float)v / 1024.0f;
}

void ui_glide_reset(ui_glide_t *g, float v)
{
    lv_anim_delete(g, glide_exec);
    g->from = g->to = g->shown = v;
    g->set = true;
}

void ui_glide_clear(ui_glide_t *g)
{
    lv_anim_delete(g, glide_exec);
    g->set = false;
}

float ui_glide(ui_glide_t *g, float target, uint32_t ms)
{
    if (s_anim_still || !g->set || ms == 0) {
        ui_glide_reset(g, target);
    } else if (target != g->to) {
        lv_anim_t a;
        g->from = g->shown;
        g->to = target;
        lv_anim_init(&a);
        lv_anim_set_var(&a, g);
        lv_anim_set_exec_cb(&a, glide_exec);
        lv_anim_set_values(&a, 0, 1024);
        lv_anim_set_duration(&a, ms);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);                                 /* replaces a glide still under way */
    }
    return g->shown;
}

typedef struct {
    int x, y, w, h;
    ui_reveal_kind_t kind;
    lv_obj_t *panel, *edge[2];
    bool shown, busy;
} reveal_t;

/* the window: `a` pixels closed at the left / top, `b` at the right / bottom */
static void reveal_window(lv_obj_t *clip, reveal_t *r, int a, int b)
{
    bool open = r->kind == UI_REVEAL_OPEN;
    int len = (open ? r->h : r->w) - a - b;
    if (len <= 0) { set_hidden(clip, true); return; }
    if (open) {
        lv_obj_set_pos(clip, r->x, r->y + a);
        lv_obj_set_size(clip, r->w, len);
        lv_obj_set_pos(r->panel, 0, -a);
        lv_obj_set_y(r->edge[1], len - UI_ANIM_EDGE_PX);
    } else {
        lv_obj_set_pos(clip, r->x + a, r->y);
        lv_obj_set_size(clip, len, r->h);
        lv_obj_set_pos(r->panel, -a, 0);
    }
    set_hidden(clip, false);
}

static void reveal_exec(void *var, int32_t v)
{
    lv_obj_t *clip = var;
    reveal_t *r = lv_obj_get_user_data(clip);
    if (r->kind == UI_REVEAL_OPEN) {
        int half = (r->h / 2) * (1024 - v) / 1024;
        reveal_window(clip, r, half, half);
    } else if (r->shown) {
        reveal_window(clip, r, 0, r->w * (1024 - v) / 1024);
    } else {
        reveal_window(clip, r, r->w * v / 1024, 0);
    }
}

static void reveal_settle(lv_obj_t *clip, reveal_t *r)
{
    r->busy = false;
    for (int i = 0; i < 2; i++) if (r->edge[i]) set_hidden(r->edge[i], true);
    if (r->shown) reveal_window(clip, r, 0, 0);
    else set_hidden(clip, true);
}

static void reveal_done(lv_anim_t *a)
{
    lv_obj_t *clip = a->var;
    reveal_settle(clip, lv_obj_get_user_data(clip));
}

lv_obj_t *ui_reveal(lv_obj_t *parent, int x, int y, int w, int h, ui_reveal_kind_t kind, bool black_bg)
{
    lv_obj_t *clip = bare(parent, x, y, w, h);
    reveal_t *r = lv_malloc_zeroed(sizeof *r);
    lv_obj_set_user_data(clip, r);
    lv_obj_add_event_cb(clip, free_user_data, LV_EVENT_DELETE, r);
    r->x = x; r->y = y; r->w = w; r->h = h; r->kind = kind;
    r->panel = bare(clip, 0, 0, w, h);
    if (black_bg) {
        lv_obj_set_style_bg_opa(r->panel, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(r->panel, ui_col(UI_K), 0);
    }
    if (kind == UI_REVEAL_OPEN) {
        for (int i = 0; i < 2; i++) {
            r->edge[i] = ui_rect(clip, 0, 0, w, UI_ANIM_EDGE_PX, UI_O);
            lv_obj_set_hidden(r->edge[i], true);
        }
    }
    lv_obj_set_hidden(clip, true);
    return r->panel;
}

void ui_reveal_show(lv_obj_t *panel, bool show, uint32_t ms)
{
    lv_obj_t *clip = lv_obj_get_parent(panel);
    reveal_t *r = lv_obj_get_user_data(clip);
    if (show == r->shown && (r->busy ? ms != 0 : true)) return;
    lv_anim_delete(clip, reveal_exec);
    r->shown = show;
    if (s_anim_still || ms == 0 || (r->kind == UI_REVEAL_OPEN && !show)) { reveal_settle(clip, r); return; }
    r->busy = true;
    for (int i = 0; i < 2; i++) if (r->edge[i]) set_hidden(r->edge[i], false);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, clip);
    lv_anim_set_exec_cb(&a, reveal_exec);
    lv_anim_set_values(&a, 0, 1024);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, reveal_done);
    lv_anim_start(&a);
}

bool ui_reveal_busy(lv_obj_t *panel)
{
    reveal_t *r = lv_obj_get_user_data(lv_obj_get_parent(panel));
    return r->busy;
}

void ui_reveal_edge(lv_obj_t *panel, ui_col_t c)
{
    reveal_t *r = lv_obj_get_user_data(lv_obj_get_parent(panel));
    for (int i = 0; i < 2; i++) if (r->edge[i]) ui_rect_col(r->edge[i], c);
}

void ui_reveal_to_front(lv_obj_t *panel)
{
    lv_obj_move_foreground(lv_obj_get_parent(panel));
}

/* ------------------------------------------------------------------ text */

lv_obj_t *ui_text(lv_obj_t *parent, int x, int y, ui_anchor_t a, const lv_font_t *font, ui_col_t c, const char *s)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_remove_style_all(l);
    lv_obj_set_scrollable(l, false);
    lv_obj_set_clickable(l, false);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, ui_col(c), 0);
    lv_obj_set_style_text_opa(l, LV_OPA_COVER, 0);
    lv_obj_set_size(l, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    /* top of the line box so that the font's baseline lands on y */
    lv_obj_set_pos(l, x, y - (font->line_height - font->base_line));
    if (a == UI_MIDDLE) lv_obj_set_style_translate_x(l, lv_pct(-50), 0);
    if (a == UI_END)    lv_obj_set_style_translate_x(l, lv_pct(-100), 0);
    lv_label_set_text(l, s ? s : "");
    return l;
}

void ui_text_set(lv_obj_t *label, const char *s)
{
    if (strcmp(lv_label_get_text(label), s) != 0) lv_label_set_text(label, s);
}

void ui_text_fmt(lv_obj_t *label, const char *fmt, ...)
{
    char buf[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    ui_text_set(label, buf);
}

void ui_text_col(lv_obj_t *label, ui_col_t c)
{
    if (!lv_color_eq(lv_obj_get_style_text_color(label, 0), ui_col(c))) lv_obj_set_style_text_color(label, ui_col(c), 0);
}

void ui_text_x(lv_obj_t *label, int x)
{
    if (lv_obj_get_x_aligned(label) != x) lv_obj_set_x(label, x);
}

int ui_text_width(const lv_font_t *font, const char *s)
{
    /* note: LVGL leaves a trailing space out of the width; add ui_space_width() where it matters */
    lv_point_t sz;
    lv_text_get_size(&sz, s, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}

int ui_space_width(const lv_font_t *font)
{
    return lv_font_get_glyph_width(font, ' ', 0);
}

static int baseline_drop(const lv_font_t *f) { return f->line_height - f->base_line; }

void ui_text_y(lv_obj_t *label, int y)
{
    int top = y - baseline_drop(lv_obj_get_style_text_font(label, 0));
    if (lv_obj_get_y_aligned(label) != top) lv_obj_set_y(label, top);
}

void ui_text_font(lv_obj_t *label, const lv_font_t *font)
{
    const lv_font_t *old = lv_obj_get_style_text_font(label, 0);
    if (old == font) return;
    int base = lv_obj_get_y_aligned(label) + baseline_drop(old);
    lv_obj_set_style_text_font(label, font, 0);
    ui_text_y(label, base);
}

const lv_font_t *ui_text_fit(lv_obj_t *label, const char *s, const lv_font_t *const *fonts, int n, int max_w)
{
    int i = 0;
    while (i < n - 1 && ui_text_width(fonts[i], s) > max_w) i++;
    ui_text_font(label, fonts[i]);
    ui_text_set(label, s);
    return fonts[i];
}

int ui_split2(const lv_font_t *font, const char *s, int w1, int w2, char *l1, char *l2, size_t n)
{
    snprintf(l1, n, "%s", s);
    l2[0] = '\0';
    if (ui_text_width(font, s) <= w1) return 1;
    /* walk the separators from the last one back: the first break that fits keeps line 1 longest */
    for (const char *p = s + strlen(s); p > s; p--) {
        if (strncmp(p, " // ", 4) != 0) continue;
        snprintf(l1, n, "%.*s", (int)(p - s), s);
        if (ui_text_width(font, l1) <= w1 && ui_text_width(font, p + 4) <= w2) {
            snprintf(l2, n, "%s", p + 4);
            return 2;
        }
    }
    snprintf(l1, n, "%s", s);
    return 0;
}

/* ------------------------------------------------------------------ segmented bar */

typedef struct { int n, gap, lit, split, hide_from; ui_col_t a, b; } segbar_t;

static void segbar_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_current_target_obj(e);
    segbar_t *b = lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(o, &c);
    int w = lv_area_get_width(&c), h = lv_area_get_height(&c);
    float sw = (float)(w - b->gap * (b->n - 1)) / (float)b->n;

    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.border_width = 1;
    d.border_opa = LV_OPA_COVER;
    for (int i = 0; i < b->n; i++) {
        /* same rounding as the mock-up's segBar(): Math.round on both edges */
        int x0 = (int)floorf(c.x1 + i * (sw + b->gap) + 0.5f);
        int x1 = (int)floorf(c.x1 + i * (sw + b->gap) + sw + 0.5f);
        bool lit = i < b->lit;
        if (lit && b->hide_from >= 0 && i >= b->hide_from) continue;
        lv_color_t col = ui_col(i < b->split ? b->a : b->b);
        d.bg_color = col;
        d.border_color = col;
        d.bg_opa = lit ? LV_OPA_COVER : LV_OPA_TRANSP;
        lv_area_t a = { x0, c.y1, x1 - 1, c.y1 + h - 1 };
        lv_draw_rect(layer, &d, &a);
    }
}

lv_obj_t *ui_segbar(lv_obj_t *parent, int x, int y, int w, int h, int n, int gap, ui_col_t col_a, ui_col_t col_b, int split)
{
    segbar_t *b;
    lv_obj_t *o = custom(parent, x, y, w, h, segbar_draw, sizeof *b, (void **)&b);
    b->n = n; b->gap = gap; b->a = col_a; b->b = col_b; b->split = split; b->hide_from = -1;
    return o;
}

void ui_segbar_set(lv_obj_t *bar, int lit)
{
    segbar_t *b = lv_obj_get_user_data(bar);
    if (lit < 0) lit = 0;
    if (lit > b->n) lit = b->n;
    if (b->lit != lit) { b->lit = lit; lv_obj_invalidate(bar); }
}

void ui_segbar_set_value(lv_obj_t *bar, float segments)
{
    segbar_t *b = lv_obj_get_user_data(bar);
    int want = (int)floorf(segments + 0.5f);
    /* one step up or down has to be meant: the value must be clear of the boundary, not sitting on it */
    if (!s_anim_still && (want == b->lit + 1 || want == b->lit - 1) &&
        fabsf(segments - (float)b->lit) < 0.5f + UI_SEG_HYSTERESIS) return;
    ui_segbar_set(bar, want);
}

void ui_segbar_hide_lit_from(lv_obj_t *bar, int first)
{
    segbar_t *b = lv_obj_get_user_data(bar);
    if (b->hide_from != first) { b->hide_from = first; lv_obj_invalidate(bar); }
}

/* ------------------------------------------------------------------ arc */

typedef struct { int cx, cy, r, width; ui_col_t c; float a0, a1; } arc_t;

static void arc_draw(lv_event_t *e)
{
    arc_t *a = lv_event_get_user_data(e);
    if (a->a1 - a->a0 < 0.5f) return;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = a->cx;
    d.center.y = a->cy;
    d.radius = (uint16_t)(a->r + (a->width + 1) / 2);     /* LVGL wants the outer radius */
    d.width = a->width;
    d.start_angle = fmodf(a->a0, 360.0f);              /* LVGL wants 0..360 and wraps when end < start */
    d.end_angle = fmodf(a->a1, 360.0f);
    d.color = ui_col(a->c);
    d.opa = LV_OPA_COVER;
    d.rounded = 0;
    lv_draw_arc(lv_event_get_layer(e), &d);
}

lv_obj_t *ui_arc(lv_obj_t *parent, int cx, int cy, int r, int width, ui_col_t c, float a0, float a1)
{
    arc_t *a;
    int ro = r + width / 2 + 2;
    lv_obj_t *o = custom(parent, cx - ro, cy - ro, 2 * ro + 1, 2 * ro + 1, arc_draw, sizeof *a, (void **)&a);
    a->cx = cx; a->cy = cy; a->r = r; a->width = width; a->c = c; a->a0 = a0; a->a1 = a1;
    return o;
}

void ui_arc_set(lv_obj_t *arc, float a0, float a1)
{
    arc_t *a = lv_obj_get_user_data(arc);
    if (a->a0 != a0 || a->a1 != a1) { a->a0 = a0; a->a1 = a1; lv_obj_invalidate(arc); }
}

/* ------------------------------------------------------------------ hexagon */

typedef struct { float cx, cy; int r, width; ui_col_t c; } hex_t;

static void hex_draw(lv_event_t *e)
{
    hex_t *h = lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    float vx[6], vy[6];
    for (int k = 0; k < 6; k++) {
        vx[k] = h->cx + h->r * cosf((60 * k - 90) * DEG);
        vy[k] = h->cy + h->r * sinf((60 * k - 90) * DEG);
    }
    lv_draw_line_dsc_t l;
    lv_draw_line_dsc_init(&l);
    l.color = ui_col(h->c);
    l.width = h->width;
    l.opa = LV_OPA_COVER;
    for (int k = 0; k < 6; k++) {
        int n = (k + 1) % 6;
        l.p1.x = vx[k]; l.p1.y = vy[k];
        l.p2.x = vx[n]; l.p2.y = vy[n];
        lv_draw_line(layer, &l);
    }
    if (h->width < 3) return;

    /* LVGL lines have square ends, which leaves a notch at each corner. Fill each corner with a
     * small triangle whose two outer edges continue the outer edges of the strokes: a mitre join. */
    /* corner radius of the outer outline, less half a pixel: LVGL's thick lines sit that much
     * inside the ideal stroke, and a patch that pokes out past them shows as a nub */
    float ro = h->r + (h->width / 2.0f) / cosf(30 * DEG) - 0.5f;
    float back = h->width * 1.4f;                              /* how far the patch runs along each edge */
    float ox[6], oy[6];
    for (int k = 0; k < 6; k++) {
        ox[k] = h->cx + ro * cosf((60 * k - 90) * DEG);
        oy[k] = h->cy + ro * sinf((60 * k - 90) * DEG);
    }
    lv_draw_triangle_dsc_t t;
    lv_draw_triangle_dsc_init(&t);
    t.color = ui_col(h->c);
    t.opa = LV_OPA_COVER;
    for (int k = 0; k < 6; k++) {
        int n = (k + 1) % 6, p = (k + 5) % 6;
        t.p[0].x = ox[k];
        t.p[0].y = oy[k];
        t.p[1].x = ox[k] + (ox[n] - ox[k]) * back / ro;       /* side length of a hexagon = its corner radius */
        t.p[1].y = oy[k] + (oy[n] - oy[k]) * back / ro;
        t.p[2].x = ox[k] + (ox[p] - ox[k]) * back / ro;
        t.p[2].y = oy[k] + (oy[p] - oy[k]) * back / ro;
        lv_draw_triangle(layer, &t);
    }
}

lv_obj_t *ui_hex(lv_obj_t *parent, float cx, float cy, int r, int width, ui_col_t c)
{
    hex_t *h;
    int ro = r + 8;
    lv_obj_t *o = custom(parent, (int)cx - ro, (int)cy - ro, 2 * ro + 1, 2 * ro + 1, hex_draw, sizeof *h, (void **)&h);
    h->cx = cx; h->cy = cy; h->r = r; h->width = width; h->c = c;
    return o;
}

void ui_hex_style(lv_obj_t *hex, int width, ui_col_t c)
{
    hex_t *h = lv_obj_get_user_data(hex);
    if (h->width != width || h->c != c) { h->width = width; h->c = c; lv_obj_invalidate(hex); }
}

/* ------------------------------------------------------------------ hazard stripes */

typedef struct { ui_col_t c; int pitch; } stripes_t;

static void stripes_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_current_target_obj(e);
    stripes_t *s = lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(o, &c);
    int h = lv_area_get_height(&c);

    /* clip to the band, then draw each stripe as one thick diagonal that overshoots both ends */
    lv_area_t saved = layer->_clip_area, clip;
    clip.x1 = LV_MAX(saved.x1, c.x1); clip.y1 = LV_MAX(saved.y1, c.y1);
    clip.x2 = LV_MIN(saved.x2, c.x2); clip.y2 = LV_MIN(saved.y2, c.y2);
    if (clip.x1 > clip.x2 || clip.y1 > clip.y2) return;
    layer->_clip_area = clip;

    lv_draw_line_dsc_t l;
    lv_draw_line_dsc_init(&l);
    l.color = ui_col(s->c);
    l.opa = LV_OPA_COVER;
    float run = s->pitch / 2.0f;                               /* stripe width measured along x */
    l.width = (int32_t)(run * 0.70710678f + 0.5f);             /* ... and across the stripe      */
    const float over = 24.0f;
    for (int sx = c.x1 - h; sx < c.x2 + 1; sx += s->pitch) {
        float mx = sx + run / 2.0f;                            /* middle of the stripe's bottom edge */
        l.p1.x = mx - over;     l.p1.y = c.y1 + h + over;
        l.p2.x = mx + h + over; l.p2.y = c.y1 - over;
        lv_draw_line(layer, &l);
    }
    layer->_clip_area = saved;
}

lv_obj_t *ui_stripes(lv_obj_t *parent, int x, int y, int w, int h, ui_col_t c, int pitch)
{
    stripes_t *s;
    lv_obj_t *o = custom(parent, x, y, w, h, stripes_draw, sizeof *s, (void **)&s);
    s->c = c; s->pitch = pitch;
    return o;
}

/* ------------------------------------------------------------------ axis-aligned path */

#define UI_PATH_MAX 5
#define DASH_ON 8
#define DASH_OFF 6
typedef struct { lv_point_t p[UI_PATH_MAX]; int n, width; ui_col_t c; bool dashed; } path_t;

/* one run of the stroke on segment a->b, from offset d0 to d1 (pixels along the segment, d1 exclusive) */
static void path_run(lv_layer_t *layer, const path_t *p, lv_point_t a, lv_point_t b, int d0, int d1)
{
    int half = (p->width - 1) / 2;
    lv_color_t col = ui_col(p->c);
    if (a.y == b.y) {
        int dir = b.x >= a.x ? 1 : -1;
        int x0 = a.x + dir * d0, x1 = a.x + dir * (d1 - 1);
        fill(layer, LV_MIN(x0, x1), a.y - half, LV_ABS(x1 - x0) + 1, p->width, col);
    } else {
        int dir = b.y >= a.y ? 1 : -1;
        int y0 = a.y + dir * d0, y1 = a.y + dir * (d1 - 1);
        fill(layer, a.x - half, LV_MIN(y0, y1), p->width, LV_ABS(y1 - y0) + 1, col);
    }
}

static void path_draw(lv_event_t *e)
{
    path_t *p = lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    int travelled = 0;                                         /* distance along the whole path */
    for (int i = 0; i + 1 < p->n; i++) {
        lv_point_t a = p->p[i], b = p->p[i + 1];
        int len = LV_ABS(b.x - a.x) + LV_ABS(b.y - a.y);
        if (!p->dashed) {
            path_run(layer, p, a, b, 0, len + 1);
        } else {
            /* the dash pattern runs on round the corners, as SVG stroke-dasharray does */
            int period = DASH_ON + DASH_OFF;
            for (int d = (travelled / period) * period; d < travelled + len; d += period) {
                int d0 = LV_MAX(d, travelled) - travelled, d1 = LV_MIN(d + DASH_ON, travelled + len) - travelled;
                if (d1 > d0) path_run(layer, p, a, b, d0, d1);
            }
        }
        travelled += len;
    }
}

lv_obj_t *ui_path(lv_obj_t *parent, const lv_point_t *pts, int n, int width, ui_col_t c)
{
    path_t *p;
    int x0 = pts[0].x, y0 = pts[0].y, x1 = x0, y1 = y0;
    for (int i = 1; i < n; i++) {
        x0 = LV_MIN(x0, pts[i].x); x1 = LV_MAX(x1, pts[i].x);
        y0 = LV_MIN(y0, pts[i].y); y1 = LV_MAX(y1, pts[i].y);
    }
    lv_obj_t *o = custom(parent, x0 - width, y0 - width, x1 - x0 + 2 * width + 1, y1 - y0 + 2 * width + 1,
                         path_draw, sizeof *p, (void **)&p);
    p->n = n > UI_PATH_MAX ? UI_PATH_MAX : n;
    for (int i = 0; i < p->n; i++) p->p[i] = pts[i];
    p->width = width; p->c = c;
    return o;
}

void ui_path_dashed(lv_obj_t *path, bool dashed)
{
    path_t *p = lv_obj_get_user_data(path);
    if (p->dashed != dashed) { p->dashed = dashed; lv_obj_invalidate(path); }
}

void ui_path_col(lv_obj_t *path, ui_col_t c)
{
    path_t *p = lv_obj_get_user_data(path);
    if (p->c != c) { p->c = c; lv_obj_invalidate(path); }
}
