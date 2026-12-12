/* board_config.h - everything specific to the board, the adapter and the mode, in one place.
 *
 * Board: GUITION (Sunton) ESP32-8048S050, the N version (no touch). ESP32-S3-WROOM-1-N16R8,
 * 5 inch 800x480 IPS panel on the 16-bit RGB parallel bus (ST7262 type driver), MAX98357 I2S
 * amplifier on the "SPEAK" socket, CH340 USB-serial chip on the USB-C socket.
 *
 * NOT TESTED ON HARDWARE. The pin numbers are not guesses, but nobody has run this on the board:
 *
 *  Panel pins and timings: the maintained PlatformIO board definition
 *    rzeldent/platformio-espressif32-sunton, file esp32-8048S050N.json
 *    https://github.com/rzeldent/platformio-espressif32-sunton  (commit e49cbfe, read 7 Dec 2026)
 *    used by the driver rzeldent/esp32-smartdisplay, src/lvgl_panel_st7262_par.c, which passes them
 *    to the same ESP-IDF call this firmware uses (esp_lcd_new_rgb_panel), in the order below.
 *    The same pins are in the ESP3D-TFT hardware page for this board:
 *    https://esp3d.io/esp3d-tft/version_1x/hardware/esp32-s3/sunton-50-8048/
 *
 *  Speaker amplifier pins: NOT in the rzeldent definition. From the ESP3D-TFT page above
 *    (GPIO17 I2S_DIN, GPIO18 I2S_LRCLK, GPIO0 "BOOT_BTN / I2S_BCLK (v1.1)", GPIO19 "I2S_BCLK (v1.0)"),
 *    the pin table at https://www.espboards.dev/esp32/cyd-esp32-8048s050/ and working ESPHome
 *    configs for the 7 inch sister board (bclk 0, lrclk 18, dout 17; board versions 1.3 and 1.4):
 *    https://community.home-assistant.io/t/sunton-esp32-8048s70c-voice-assistant/872157
 */
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

/* ------------------------------------------------------------------ mode */
#define DASH_MODE_AUTO  0   /* car link when the adapter's WiFi is in range, otherwise the demo  */
#define DASH_MODE_DEMO  1   /* always the demo; WiFi is never switched on                         */
#define DASH_MODE_CAR   2   /* always the car link; never the demo                                */
#ifndef DASH_MODE
#define DASH_MODE DASH_MODE_AUTO
#endif

#define DEMO_SCENARIO_DEFAULT   SCN_DEMO    /* sim/sim_data.h: the 79 s demo drive (simulator key 7) */
#define DEMO_BADGE              1           /* a small "DEMO DATA" label while made-up data is shown */
#define DEMO_RESCAN_MS          5000u       /* no adapter in AUTO mode: look for it again this often */
#define DEMO_WITHOUT_ADAPTER    0           /* AUTO mode, adapter not in range: 1 = play the demo drive,
                                               0 = dark and silent screen until the adapter's WiFi appears */

/* ------------------------------------------------------------------ ELM327 WiFi adapter
 * Kingbolen ELM327 V1.5 WiFi. These are the usual values for such adapters, not read off his:
 * check the SSID on a phone and change it here if it differs. */
#define ELM_WIFI_SSID       "WIFI_OBDII"
#define ELM_WIFI_PASSWORD   ""              /* open network; set this if the adapter has a password */
#define ELM_IP              "192.168.0.10"
#define ELM_PORT            35000
#define ELM_STATIC_IP       ""              /* "" = ask the adapter for an address (DHCP), the usual way.
                                               If the board joins but never gets one, set e.g. "192.168.0.11" */
#define ELM_WIFI_JOIN_TIMEOUT_MS   10000u
#define ELM_TCP_CONNECT_TIMEOUT_MS  4000u

/* ------------------------------------------------------------------ panel (see the sources above) */
#define LCD_H_RES           800
#define LCD_V_RES           480
#define LCD_PCLK_HZ         (16 * 1000 * 1000)
#define LCD_HSYNC_PULSE     4
#define LCD_HSYNC_BACK      8
#define LCD_HSYNC_FRONT     8
#define LCD_VSYNC_PULSE     4
#define LCD_VSYNC_BACK      8
#define LCD_VSYNC_FRONT     8
#define LCD_PCLK_ACTIVE_NEG 1
#define LCD_GPIO_HSYNC      39
#define LCD_GPIO_VSYNC      41
#define LCD_GPIO_DE         40
#define LCD_GPIO_PCLK       42
/* D0..D15 as esp_lcd wants them: blue 0-4, green 0-5, red 0-4 (RGB565, blue in the low bits).
 * If red and blue come out swapped on the real panel, swap the first five with the last five. */
#define LCD_GPIO_DATA       { 8, 3, 46, 9, 1,   5, 6, 7, 15, 16, 4,   45, 48, 47, 21, 14 }
#define LCD_GPIO_BACKLIGHT  2               /* high = on (enable pin of the LED driver U5). Kept fully
                                               on, no PWM: dimming is reported to whine on the speaker */
#define LCD_BOUNCE_LINES    10              /* bounce buffer: 10 lines in internal RAM (README, "Risks") */

/* Portrait builds only (./board/build.sh portrait): the board is stood on one short edge and the
 * 480x800 picture is turned in software onto the 800x480 panel (display.c). Which edge is up:
 *   90  the panel's LEFT edge (seen the normal, landscape way round) becomes the top:
 *       stand the board up by turning it a quarter turn clockwise
 *   270 the panel's RIGHT edge becomes the top: a quarter turn anticlockwise */
#define DASH_PORTRAIT_ROTATION  270

/* ------------------------------------------------------------------ speaker amplifier (MAX98357, I2S)
 * How it is wired, from the maker's schematic (sheet "Audio", board V1.0 and V1.1; a public copy:
 * https://github.com/woodif/5.0inch_ESP32-8048S050 folder 5-Schematic, commit f696cdc) and the
 * MAX98357A data sheet in the same package (4-Driver_IC_Data_Sheet):
 *  - DIN, LRCLK and BCLK go straight to GPIO17, GPIO18 and GPIO0 (0 ohm links R21, R22, R23).
 *    V1.0 boards have BCLK on GPIO19 instead. GPIO0 also has the BOOT button and a 10 k pull-up (R2).
 *  - SD_MODE (shutdown) is NOT on a GPIO: 1 M (R24) to the 5 V rail, which against the chip's own
 *    100 k pull-down gives about 0.45 V: always on, playing the mean of left and right.
 *  - GAIN is tied to ground (12 dB). The chip is fed from the 5 V rail, i.e. the USB supply.
 *  - Data sheet: the chip goes to standby (output stage off, high impedance) when BCLK stops;
 *    LRCLK must not stop while BCLK runs; wake-up takes 7.5 ms at most; LRCLK rates of 11.025,
 *    12, 22.05 and 24 kHz are not supported (so audio.c sends 44.1 kHz). */
#define I2S_GPIO_DOUT       17
#define I2S_GPIO_LRCLK      18
#define I2S_GPIO_BCLK       0               /* board V1.1 and later. A V1.0 board uses 19: change it here */
#define AMP_SD_GPIO         (-1)            /* -1: SD_MODE is not on a GPIO (the board as built). Only if
                                               the board is modified (FLASHING.md, "Speaker noise"): the
                                               GPIO wired to SD_MODE; low = amplifier off, high = on */
#define AUDIO_VOLUME_PCT    100             /* 0..100, applied to the clips in software */

/* ------------------------------------------------------------------ BOOT button
 * GPIO0, pressed = low. On V1.1+ boards the same pin is the amplifier's bit clock, so audio.c
 * lets go of the pin whenever nothing is playing (see audio.c). */
#define BUTTON_GPIO         0
#define BUTTON_LONG_MS      800u            /* held this long = long press */

#endif
