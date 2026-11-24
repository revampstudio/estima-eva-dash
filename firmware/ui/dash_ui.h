/* dash_ui.h - the whole dashboard UI behind three calls. Portable LVGL v9 C:
 * the simulator and the ESP32 firmware both call exactly this.
 *
 *   dash_ui_init(lv_screen_active());
 *   every tick:  warn_update(&ctx, &car, &out);  dash_ui_update(&car, &out);
 */
#ifndef DASH_UI_H
#define DASH_UI_H

#include "lvgl.h"
#include "../logic/warn.h"

void dash_ui_init(lv_obj_t *screen);
void dash_ui_update(const car_data_t *car, const warn_out_t *out);

/* Still mode: every blinking part is shown (used for screenshots). */
void dash_ui_set_still(bool still);

#endif
