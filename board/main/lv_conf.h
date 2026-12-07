/* lv_conf.h for the board (GUITION ESP32-8048S050, ESP32-S3). The simulator has its own,
 * sim/lv_conf.h; the settings it marks [device] are repeated here and must stay the same,
 * so the board draws exactly what the simulator and ui/lvgl-screens show.
 * Only what differs from LVGL's defaults (third_party/lvgl/lv_conf_template.h) is set. */
#ifndef LV_CONF_H
#define LV_CONF_H

/* [device] 16-bit RGB565, the panel's own format: LVGL draws straight into the two framebuffers
 * in PSRAM (direct mode, set up in display.c), no conversion and no extra draw buffer. */
#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565

/* Memory: the C library's malloc, which ESP-IDF backs with internal RAM first and the 8 MB PSRAM
 * after it (CONFIG_SPIRAM_USE_MALLOC). The UI needs about 100 kB (README, "Memory estimate"). */
#define LV_USE_STDLIB_MALLOC    LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING    LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF   LV_STDLIB_BUILTIN       /* as the simulator: same number formatting */

#define LV_DEF_REFR_PERIOD 20                   /* the panel refreshes about 39 times a second */
#define LV_DPI_DEF 130
#define LV_USE_OS LV_OS_NONE                    /* esp_lvgl_port runs LVGL in one task behind one lock */

#define LV_USE_DRAW_SW 1                        /* [device] software renderer */
#define LV_DRAW_SW_COMPLEX 1                    /* [device] arcs, triangles, thick diagonal lines */
#define LV_USE_FLOAT 1                          /* [device] the ESP32-S3 has an FPU */
#define LV_USE_MATRIX 0
#define LV_USE_VECTOR_GRAPHIC 0
#define LV_USE_THORVG_INTERNAL 0

#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1                         /* to the serial log on the USB-C socket */

/* fonts: the dashboard brings its own (firmware/fonts) */
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_DEFAULT &lv_font_montserrat_14
#define LV_USE_FONT_COMPRESSED 0                /* fonts are converted with --no-compress */
#define LV_USE_FONT_PLACEHOLDER 0

/* the dashboard is labels plus custom-drawn objects: no themes, layouts or stock widgets */
#define LV_USE_THEME_DEFAULT 0
#define LV_USE_THEME_SIMPLE 0
#define LV_USE_THEME_MONO 0
#define LV_USE_FLEX 0
#define LV_USE_GRID 0
#define LV_USE_OBSERVER 0
#define LV_USE_LABEL 1                          /* [device] the only stock widget in use */
#define LV_LABEL_TEXT_SELECTION 0
#define LV_LABEL_LONG_TXT_HINT 0
#define LV_USE_ANIMIMG 0
#define LV_USE_ARC 0
#define LV_USE_ARCLABEL 0
#define LV_USE_BAR 0
#define LV_USE_BUTTON 0
#define LV_USE_BUTTONMATRIX 0
#define LV_USE_CALENDAR 0
#define LV_USE_CANVAS 0
#define LV_USE_CHART 0
#define LV_USE_CHECKBOX 0
#define LV_USE_DROPDOWN 0
#define LV_USE_IMAGE 0
#define LV_USE_IMAGEBUTTON 0
#define LV_USE_KEYBOARD 0
#define LV_USE_LED 0
#define LV_USE_LINE 0
#define LV_USE_LIST 0
#define LV_USE_MENU 0
#define LV_USE_MSGBOX 0
#define LV_USE_ROLLER 0
#define LV_USE_SCALE 0
#define LV_USE_SLIDER 0
#define LV_USE_SPAN 0
#define LV_USE_SPINBOX 0
#define LV_USE_SPINNER 0
#define LV_USE_SWITCH 0
#define LV_USE_TEXTAREA 0
#define LV_USE_TABLE 0
#define LV_USE_TABVIEW 0
#define LV_USE_TILEVIEW 0
#define LV_USE_WIN 0

/* nothing from the PC build: no PNG encoder, no SDL, no file systems, no demos */
#define LV_USE_LODEPNG 0
#define LV_USE_SDL 0
#define LV_USE_SYSMON 0
#define LV_BUILD_EXAMPLES 0
#define LV_BUILD_DEMOS 0

#endif
