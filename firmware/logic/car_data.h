/* car_data.h - the one struct the UI and the warning state machine read.
 *
 * The Mac simulator fills it today; the ELM327 / K-line code fills it later.
 * Plain C99, no platform or LVGL dependency.
 *
 * Where each field comes from on the 2002 Estima (2AZ-FE, Toyota K-line):
 *   rpm            mode 01 PID 0C        speed_kmh      mode 01 PID 0D
 *   coolant_c      mode 01 PID 05        iat_c          mode 01 PID 0F
 *   throttle_pct   mode 01 PID 11        stft_pct/ltft  mode 01 PID 06 / 07
 *   o2_v           mode 01 PID 14 (bank 1 sensor 1 voltage)
 *   batt_v         the adapter itself (ATRV), not the ECU
 *   mil, dtc[]     mode 01 PID 01 and mode 03 (stored codes)
 *   pending[]      mode 07 (pending codes)
 */
#ifndef CAR_DATA_H
#define CAR_DATA_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One bit per value, used in car_data_t.supported / .valid and warn_out_t.missing. */
enum {
    CAR_F_RPM      = 1u << 0,
    CAR_F_SPEED    = 1u << 1,
    CAR_F_COOLANT  = 1u << 2,
    CAR_F_BATT     = 1u << 3,
    CAR_F_IAT      = 1u << 4,
    CAR_F_THROTTLE = 1u << 5,
    CAR_F_STFT     = 1u << 6,
    CAR_F_LTFT     = 1u << 7,
    CAR_F_O2       = 1u << 8,
    CAR_FIELD_COUNT = 9
};
#define CAR_F_TILES (CAR_F_RPM | CAR_F_SPEED | CAR_F_COOLANT | CAR_F_BATT)   /* the four on-screen values */
#define CAR_F_ALL   ((1u << CAR_FIELD_COUNT) - 1u)

/* How far the link has got. The boot screen ticks its checks off from this. */
typedef enum {
    CAR_LINK_DOWN = 0,      /* nothing yet / adapter not reachable        */
    CAR_LINK_ADAPTER,       /* WiFi socket open, ELM327 answers AT        */
    CAR_LINK_BUS,           /* K-line 5-baud init done                    */
    CAR_LINK_ECU            /* ECU answers mode 01 requests               */
} car_link_stage_t;

#define CAR_DTC_MAX 8

typedef struct {
    uint32_t now_ms;            /* milliseconds since power-on (monotonic)                         */
    uint32_t last_rx_ms;        /* now_ms when the last good reply arrived from the adapter        */
    uint8_t  link_stage;        /* car_link_stage_t                                                */
    uint8_t  reconnect_try;     /* reconnect attempts since the link dropped (display only)        */

    uint16_t supported;         /* CAR_F_* the ECU/adapter says it can provide (PID 00 bitmap)     */
    uint16_t valid;             /* CAR_F_* that have a fresh reading right now                     */

    float rpm;                  /* r/min                                                           */
    float speed_kmh;            /* km/h                                                            */
    float coolant_c;            /* deg C                                                           */
    float batt_v;               /* V at the OBD socket                                             */
    float iat_c;                /* intake air temperature, deg C                                   */
    float throttle_pct;         /* absolute throttle position, %                                   */
    float stft_pct;             /* short-term fuel trim bank 1, %  (+ = adding fuel = lean)        */
    float ltft_pct;             /* long-term fuel trim bank 1, %                                   */
    float o2_v;                 /* oxygen sensor bank 1 sensor 1, V                                */

    bool     mil;               /* check-engine lamp commanded on                                  */
    uint8_t  dtc_count;         /* stored codes (mode 03)                                          */
    uint16_t dtc[CAR_DTC_MAX];  /* raw 2-byte OBD codes, e.g. 0x0155 = P0155                       */
    uint8_t  pending_count;     /* pending codes (mode 07)                                         */
    uint16_t pending[CAR_DTC_MAX];
} car_data_t;

/* "P0155" etc. into out[6]. */
void car_dtc_to_text(uint16_t code, char out[6]);

#ifdef __cplusplus
}
#endif
#endif
