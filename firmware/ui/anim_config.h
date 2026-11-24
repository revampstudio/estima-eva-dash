/* anim_config.h - every animation time in the UI, in one place. Milliseconds.
 *
 * Car data arrives only a few times a second (one OBD reply at a time), so gauges glide from the
 * old reading to the new one instead of jumping; numerals show the true reading and change only
 * when a new one arrives. Everything here is a flat-colour move: a bar growing, a window opening.
 * No fades: the panel is RGB565 and a large translucent area would band and cost a full-screen
 * blend per frame. Still mode (screenshots) skips all of it.
 */
#ifndef ANIM_CONFIG_H
#define ANIM_CONFIG_H

/* gauges: RPM strip, coolant arc, bars. Ease-out: quick to react, soft landing. */
#define UI_ANIM_GLIDE_MS         260
#define UI_ANIM_GLIDE_SLOW_MS    450    /* coolant arc: one reading a second, and heat moves slowly */
#define UI_ANIM_SWEEP_MS         600    /* gauges rising from zero when the driving screen first appears */

/* segmented bars: a lit segment count only changes once the value is this far (in segments) past
 * the half-way point, so reading noise at a boundary cannot make one segment flicker.
 * 0.25 of an RPM segment is 50 r/min. Still mode rounds plainly. */
#define UI_SEG_HYSTERESIS        0.25f

/* header band (caution / alarm): wipes in from the left over the header text, wipes out the same way */
#define UI_ANIM_BAND_IN_MS       220
#define UI_ANIM_BAND_OUT_MS      180

/* change of screen layout (boot, driving, full-screen alarm / caution): the new screen opens from
 * the centre line outward over the old one, edged with a line in its own colour */
#define UI_ANIM_SCREEN_MS        280
#define UI_ANIM_SCREEN_ALARM_MS  200    /* an alarm gets there faster */
#define UI_ANIM_EDGE_PX          3

/* start-up screen: rows and cells appear one after another, then the checks tick off from real data */
#define UI_ANIM_BOOT_STEP_MS     70
#define UI_ANIM_BOOT_BAR_MS      300

/* blinking: visibility on/off only. 1 Hz for "look here", 2 Hz for the two urgent items
 * (EMERGENCY heading, over-rev segments). Nothing blinks faster than 2 Hz. */
#define UI_BLINK_SLOW_MS         1000
#define UI_BLINK_FAST_MS         500

#endif
