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

/* Orientation, chosen at build time (cmake -DDASH_PORTRAIT=ON, or ./run-sim.sh --portrait /
 * ./board/build.sh portrait). 0: the 800x480 landscape mock-up. 1: a 480x800 portrait layout,
 * designed for the tall shape; every screen has its own portrait builder next to the landscape
 * one, and the update code is shared. */
#ifndef DASH_PORTRAIT
#define DASH_PORTRAIT 0
#endif

#if DASH_PORTRAIT
#define UI_W 480
#define UI_H 800
#else
#define UI_W 800
#define UI_H 480
#endif
#define UI_MARGIN 16                    /* outer margin on every side, both orientations */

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
void      ui_text_y(lv_obj_t *label, int y);                     /* move the baseline to y */
void      ui_text_font(lv_obj_t *label, const lv_font_t *font);  /* change font, keep the baseline */
/* set s in the first of the n fonts (largest first) in which it is at most max_w wide; the last
 * font is used if none fits. Returns the font chosen. */
const lv_font_t *ui_text_fit(lv_obj_t *label, const char *s, const lv_font_t *const *fonts, int n, int max_w);
/* Break s into two lines at one of its " // " separators (the separator itself is dropped):
 * line 1 at most w1 wide, line 2 at most w2 wide, line 1 as long as possible.
 * Returns 1 if s fits on line 1 as it is (l2 empty), 2 if broken, 0 if no break fits
 * (then l1 = s, l2 empty). */
int       ui_split2(const lv_font_t *font, const char *s, int w1, int w2, char *l1, char *l2, size_t n);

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
