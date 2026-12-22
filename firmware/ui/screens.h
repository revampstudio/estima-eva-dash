/* screens.h - private to firmware/ui: one create/update pair per screen layout. */
#ifndef SCREENS_H
#define SCREENS_H

#include <stdio.h>
#include "ui_kit.h"
#include "../logic/warn.h"
#include "../logic/dtc.h"

void scr_boot_create(lv_obj_t *panel);
void scr_boot_enter(void);                     /* *_enter: the layout is about to appear */
void scr_boot_update(const car_data_t *car, const warn_out_t *out, bool still);

void scr_normal_create(lv_obj_t *panel);       /* normal driving + every band / info state */
void scr_normal_enter(bool sweep);             /* sweep: gauges rise from zero (after the self-check) */
void scr_normal_update(const car_data_t *car, const warn_out_t *out, bool still);

void scr_alarm_create(lv_obj_t *panel);        /* emergencies and initial caution flash */
void scr_alarm_enter(void);
void scr_alarm_update(const car_data_t *car, const warn_out_t *out);

void scr_lowbatt_create(lv_obj_t *panel);      /* low battery, engine off, full screen */
void scr_lowbatt_enter(void);
void scr_lowbatt_update(const car_data_t *car, const warn_out_t *out);

void scr_dtc_create(lv_obj_t *panel);          /* check engine, full screen */
void scr_dtc_update(const car_data_t *car, const warn_out_t *out);

/* shared by the two full-screen caution pages: band, hexagon sign, heading, status line */
typedef struct {
    lv_obj_t *big, *jp, *sub, *heading, *line1, *line2, *rule, *square, *status, *time;
    lv_obj_t *status2;                  /* portrait only: second status row */
} caution_page_t;
void caution_page_create(lv_obj_t *panel, caution_page_t *p, ui_col_t status_col);

/* helpers */
void        fmt_uptime(char *buf, size_t n, uint32_t ms);      /* "T+ 00:14:32" */
void        fmt_mmss(char *buf, size_t n, uint32_t ms);        /* "00:12"       */
int         round_i(float v);
/* portrait status line: s on row1 (breaking at a "//" onto row2 if needed), the time at the end of
 * row2. Both labels must already be at their x. */
void        status_rows(lv_obj_t *row1, lv_obj_t *row2, const char *s, const char *time);
/* Fault-code meaning laid out for the box on the check-engine screen: one line at 28 px if it fits,
 * else two lines at 20 px broken between words (portrait, whose box is narrower: else three).
 * Returns the number of lines, 0 if it cannot fit. */
#define DTC_BOX_TEXT_W (DASH_PORTRAIT ? 420 : 508)
#define DTC_BOX_LINES  (DASH_PORTRAIT ? 3 : 2)
int         dtc_fit(const char *text, char *line1, char *line2, char *line3, size_t n);

#define DEGC "\xC2\xB0" "C"      /* "°C" */
/* The mock-up's five-space gap in its summary lines. Every second one is a no-break space,
 * which the font generator rounds the other way (4 px / 5 px at 20 px size), so the gap is
 * 22 px against the browser's 22.5 instead of 20 or 25. */
#define GAP5 " \xC2\xA0 \xC2\xA0 "

#endif
