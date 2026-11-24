/* ui_kit.h - the handful of drawing pieces the dashboard is built from.
 * Portable LVGL v9 only: no SDL, no platform calls.
 *
 * Coordinates are the mock-up's SVG coordinates (800x480, text placed by baseline),
 * so every number in the screen files can be read against ui/ui-mockup-v2.html.
 */
#ifndef UI_KIT_H
#define UI_KIT_H

#include "lvgl.h"
#include "../fonts/dash_fonts.h"
#include "anim_config.h"

#define UI_W 800
#define UI_H 480

/* The five flat colours. */
typedef enum { UI_K = 0, UI_O, UI_R, UI_G, UI_WH } ui_col_t;
lv_color_t ui_col(ui_col_t c);

typedef enum { UI_START = 0, UI_MIDDLE, UI_END } ui_anchor_t;

/* containers and rectangles */
lv_obj_t *ui_panel(lv_obj_t *parent);                                            /* full-screen, see-through */
lv_obj_t *ui_rect(lv_obj_t *parent, int x, int y, int w, int h, ui_col_t c);     /* filled */
void      ui_rect_col(lv_obj_t *rect, ui_col_t c);
lv_obj_t *ui_frame(lv_obj_t *parent, int x, int y, int w, int h, ui_col_t c);    /* 1 px outline */
void      ui_show(lv_obj_t *obj, bool show);

/* text: (x, y) is the anchor point on the BASELINE, like SVG <text> */
lv_obj_t *ui_text(lv_obj_t *parent, int x, int y, ui_anchor_t a, const lv_font_t *font, ui_col_t c, const char *s);
void      ui_text_set(lv_obj_t *label, const char *s);
void      ui_text_fmt(lv_obj_t *label, const char *fmt, ...);
void      ui_text_col(lv_obj_t *label, ui_col_t c);
void      ui_text_x(lv_obj_t *label, int x);
int       ui_text_width(const lv_font_t *font, const char *s);
int       ui_space_width(const lv_font_t *font);

/* segmented bar: unlit = 1 px outline, lit = filled. Segments below `split` use col_a, the rest col_b. */
lv_obj_t *ui_segbar(lv_obj_t *parent, int x, int y, int w, int h, int n, int gap,
                    ui_col_t col_a, ui_col_t col_b, int split);
void      ui_segbar_set(lv_obj_t *bar, int lit);
void      ui_segbar_set_value(lv_obj_t *bar, float segments);  /* rounds, with UI_SEG_HYSTERESIS against flicker */
void      ui_segbar_hide_lit_from(lv_obj_t *bar, int first);   /* blink: skip lit segments >= first; -1 = none */

/* arc: centre line radius r, stroke width, angles in degrees, 0 = 3 o'clock, clockwise (as lv_arc) */
lv_obj_t *ui_arc(lv_obj_t *parent, int cx, int cy, int r, int width, ui_col_t c, float a0, float a1);
void      ui_arc_set(lv_obj_t *arc, float a0, float a1);       /* a1 <= a0 draws nothing */

/* pointy-top hexagon outline with sharp (mitred) corners */
lv_obj_t *ui_hex(lv_obj_t *parent, float cx, float cy, int r, int width, ui_col_t c);
void      ui_hex_style(lv_obj_t *hex, int width, ui_col_t c);

/* 45-degree hazard stripes clipped to the rectangle */
lv_obj_t *ui_stripes(lv_obj_t *parent, int x, int y, int w, int h, ui_col_t c, int pitch);

/* axis-aligned poly-line through pixel centres; solid, or dashed 8 on / 6 off like the mock-up */
lv_obj_t *ui_path(lv_obj_t *parent, const lv_point_t *pts, int n, int width, ui_col_t c);
void      ui_path_dashed(lv_obj_t *path, bool dashed);
void      ui_path_col(lv_obj_t *path, ui_col_t c);

/* ---- motion (times in anim_config.h). All of it is off in still mode. ---------------------- */
void ui_anim_still(bool still);

/* glide: a number that moves from the last reading to the new one instead of jumping.
 * Keep one ui_glide_t per gauge in static storage; draw the value ui_glide() returns. */
typedef struct { float from, to, shown; bool set; } ui_glide_t;
float ui_glide(ui_glide_t *g, float target, uint32_t ms);      /* first call (or still mode) lands on target at once */
void  ui_glide_reset(ui_glide_t *g, float v);                  /* be at v now; the next target glides from there */
void  ui_glide_clear(ui_glide_t *g);                           /* forget: the next call lands at once */

/* reveal: a window onto a panel, moved by resizing the window only (the panel's pixels never move).
 *   WIPE  shown: opens left to right; hidden: closes left to right
 *   OPEN  shown: opens from the horizontal centre line outward, edged with two lines; hidden: at once
 * ui_reveal() returns the panel to put things on; it starts hidden. */
typedef enum { UI_REVEAL_WIPE = 0, UI_REVEAL_OPEN } ui_reveal_kind_t;
lv_obj_t *ui_reveal(lv_obj_t *parent, int x, int y, int w, int h, ui_reveal_kind_t kind, bool black_bg);
void      ui_reveal_show(lv_obj_t *panel, bool show, uint32_t ms);     /* ms 0 = at once */
bool      ui_reveal_busy(lv_obj_t *panel);
void      ui_reveal_edge(lv_obj_t *panel, ui_col_t c);
void      ui_reveal_to_front(lv_obj_t *panel);

/* blinking = visibility toggle only. period 1000 = slow, 500 = fast; phase shifts the cycle. */
void ui_blink_add(lv_obj_t *obj, uint16_t period_ms, uint16_t phase_ms);
void ui_blink_hold(lv_obj_t *obj, bool hold);                  /* true = stay on, do not blink */
void ui_blink_tick(uint32_t now_ms, bool still);               /* still = everything shown (screenshots) */
bool ui_blink_on(uint32_t now_ms, uint16_t period_ms, bool still);
void ui_blink_restart(uint32_t now_ms);                        /* every blink starts its "on" half now */

#endif
