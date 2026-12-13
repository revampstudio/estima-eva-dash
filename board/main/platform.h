/* platform.h - what the board's own files offer each other. */
#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"
#include "car_data.h"
#include "triplog.h"

/* ---- display.c: the RGB panel, LVGL and its task (esp_lvgl_port). NULL if the panel failed. */
lv_display_t *display_init(void);
void display_backlight(bool on);            /* the screen's light: off = a dark panel */
uint32_t display_frames(void);              /* frames LVGL has finished since start-up */

/* ---- audio.c: the eight-and-one clips in flash, through the I2S amplifier. It also provides
 * sound_play(), sound_loop() and sound_length_ms() for firmware/logic/sound.c. */
void audio_quiet_early(void);       /* amplifier inputs to rest; call first thing in app_main */
esp_err_t audio_init(void);
/* The BOOT button shares its pin with the amplifier's bit clock (board_config.h). */
bool audio_button_pressed(void);

/* ---- car_link.c: WiFi, the TCP socket and the ELM327 sequence (firmware/logic/elm327.c). */
typedef enum {
    CAR_LINK_OFF = 0,       /* not started                                    */
    CAR_LINK_SEARCHING,     /* first look for the adapter's WiFi not finished */
    CAR_LINK_ABSENT,        /* the adapter's WiFi is not in range             */
    CAR_LINK_PRESENT        /* the adapter's WiFi has been seen: car mode     */
} car_link_presence_t;

esp_err_t car_link_start(void);
car_link_presence_t car_link_presence(void);
/* Copy what the link knows (stage, values, codes) into car. now_ms is left alone. */
void car_link_snapshot(car_data_t *car);
/* The clock the link stamps last_rx_ms with: milliseconds since dash_clock_reset(). */
uint32_t dash_now_ms(void);
void dash_clock_reset(void);

/* ---- trip_log.c: firmware/logic/triplog.c into the "triplog" partition, from its own task.
 * trip_log_second() never blocks; if the log fails it stops and the dashboard carries on. */
void trip_log_start(void);
void trip_log_second(const tlog_snap_t *snap);     /* once a second, car mode only */

#endif
