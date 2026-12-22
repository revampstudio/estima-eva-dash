/* elm327.h - talking to an ELM327 adapter on the Toyota K-line: the reply parser, the value
 * decoder and the init / poll sequence. Plain C99, no sockets, no ESP-IDF, no LVGL.
 *
 * NOT TESTED ON HARDWARE. Nothing here has seen a real adapter or the car. The unit tests
 * (tests/test_elm.c) feed it replies in the formats the ELM327 data sheet documents; the timing,
 * the ECU's real answers and the adapter's quirks are all still to be found out.
 *
 * It does no I/O. The platform owns the TCP socket and a millisecond clock and does this:
 *
 *   elm_link_start(&l, &car, now);                  after the socket opens (and after every reconnect)
 *   loop:
 *     cmd = elm_link_poll(&l, &car, now);           non-NULL: send these bytes ("010C1\r")
 *     n = recv(...);  elm_link_rx(&l, &car, buf, n, now);
 *     if (elm_link_state(&l) == ELM_LINK_FAILED)    close, wait elm_backoff_ms(try), reconnect, start again
 *
 * It fills car_data_t: link_stage, last_rx_ms, supported, valid, the values and the fault codes.
 * now_ms and reconnect_try belong to the platform.
 */
#ifndef ELM327_H
#define ELM327_H

#include <stddef.h>
#include "car_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ 1. the reply parser */

typedef enum {
    ELM_R_EMPTY = 0,        /* a prompt with nothing recognisable before it                    */
    ELM_R_OK,               /* "OK"                                                            */
    ELM_R_DATA,             /* one or more lines of hex bytes from the car                     */
    ELM_R_ID,               /* "ELM327 v1.5" (after ATZ / ATI)                                 */
    ELM_R_VOLTS,            /* "12.6V" (ATRV)                                                  */
    ELM_R_UNKNOWN_CMD,      /* "?"  the adapter does not know the command                      */
    ELM_R_NO_DATA,          /* "NO DATA"  the ECU did not answer in time                       */
    ELM_R_BUS_INIT_ERROR,   /* "BUS INIT: ...ERROR" / "BUS INIT: ERROR"  the 5-baud init failed */
    ELM_R_UNABLE,           /* "UNABLE TO CONNECT"  no protocol found                          */
    ELM_R_STOPPED,          /* "STOPPED"  we interrupted the adapter                           */
    ELM_R_BUS_ERROR,        /* BUS ERROR, BUS BUSY, FB ERROR, DATA ERROR, BUFFER FULL, ERRxx ... */
    ELM_R_TEXT              /* some other text                                                 */
} elm_kind_t;

#define ELM_MAX_FRAMES  6   /* reply lines kept (mode 03 can answer with several)              */
#define ELM_FRAME_MAX   12  /* data bytes kept per line, after the header is taken off         */
#define ELM_TEXT_MAX    24

typedef struct { uint8_t len; uint8_t b[ELM_FRAME_MAX]; } elm_frame_t;

typedef struct {
    elm_kind_t  kind;
    bool        searching;      /* "SEARCHING..." was in the reply                              */
    bool        bus_init_ok;    /* "BUS INIT: ...OK" / "BUS INIT: OK" was in the reply          */
    bool        echo;           /* the adapter echoed the command (ATE0 not yet in force)       */
    uint8_t     bad_lines;      /* hex lines thrown away: odd length, bad checksum, cut short   */
    float       volts;          /* kind == ELM_R_VOLTS                                          */
    uint8_t     frame_count;    /* kind == ELM_R_DATA                                           */
    elm_frame_t frame[ELM_MAX_FRAMES];
    char        text[ELM_TEXT_MAX];     /* the first text line (the version for ELM_R_ID)       */
} elm_reply_t;

/* Parse everything the adapter sent up to, not including, the '>' prompt.
 * `sent` is the command that was sent, without the CR, so its echo can be dropped; may be NULL.
 * Takes replies with or without spaces (ATS0/ATS1), with or without headers (ATH0/ATH1: the
 * KWP header and checksum are checked and taken off), CR or CR LF line ends, stray NUL bytes. */
void elm_parse_reply(const char *raw, size_t len, const char *sent, elm_reply_t *out);

/* The data bytes that follow `mode`+0x40 and `pid` in the reply (pid < 0: the mode has no PID).
 * Returns false if no line answers that request. */
bool elm_reply_find(const elm_reply_t *r, uint8_t mode, int pid, const uint8_t **data, uint8_t *n);

/* Mode 01: put one PID's value into car and return its CAR_F_* bit; 0 if the PID is not one we
 * use or the data is too short. Does not touch car->valid. */
uint16_t elm_decode_pid(uint8_t pid, const uint8_t *d, uint8_t n, car_data_t *car);

/* The CAR_F_* bits the ECU offers, from the four bytes of PID 00. */
uint16_t elm_supported_from_pid00(const uint8_t *d, uint8_t n);

/* Mode 03 / 07: the codes in every line of the reply (0000 padding skipped, repeats dropped).
 * Returns how many were written to codes[0..max). -1 if no line answers that mode. */
int elm_decode_dtcs(const elm_reply_t *r, uint8_t mode, uint16_t *codes, int max);

const char *elm_kind_name(elm_kind_t k);

/* ------------------------------------------------------------------ 2. init and poll sequence */

/* The K-line settings to try, in order (docs/RESEARCH-2026-11-10.md):
 *   0  ATIB 96, ATIIA 13, ATSH 8113F1      1  the same with ATSH 8213F1
 *   2  ATIB 10, ATIIA 13, ATSH 8013F1
 * each as: ATZ, ATE0, ATIB .., ATIIA 13, ATSH .., ATSP A4, ATSW00, then 0100. */
#define ELM_PROFILE_COUNT 3

#define ELM_TIMEOUT_AT_MS        2500u  /* an AT command                                        */
#define ELM_TIMEOUT_RESET_MS     5000u  /* ATZ                                                  */
#define ELM_TIMEOUT_CONNECT_MS  25000u  /* the first 0100: 5-baud init, maybe a protocol search */
#define ELM_TIMEOUT_OBD_MS       6000u  /* a request while polling (covers a silent bus re-init) */
#define ELM_LOST_MS              3000u  /* no good ECU reply for this long ...                  */
#define ELM_LOST_FAILS              3   /* ... and this many failed requests in a row = lost     */
#define ELM_FIELD_MISSES            2   /* a value is marked missing after this many misses      */

#define ELM_RX_MAX 256
#define ELM_CMD_MAX 16

typedef enum {
    ELM_LINK_IDLE = 0,      /* elm_link_start() not called yet                                  */
    ELM_LINK_INIT,          /* running the init script                                          */
    ELM_LINK_POLL,          /* the ECU answers; polling values                                  */
    ELM_LINK_FAILED         /* gave up: close the socket, wait, reconnect, elm_link_start()     */
} elm_link_state_t;

typedef enum {
    ELM_FAIL_NONE = 0,
    ELM_FAIL_ADAPTER_SILENT,    /* no prompt from the adapter within the timeout                */
    ELM_FAIL_NO_ECU,            /* every K-line setting tried, the ECU never answered 0100      */
    ELM_FAIL_ECU_LOST           /* was polling; the ECU stopped answering                       */
} elm_fail_t;

typedef struct {
    elm_link_state_t state;
    elm_fail_t  fail;
    uint8_t     profile;            /* which K-line setting is in use / being tried             */
    uint8_t     step;               /* position in the init script                              */
    bool        awaiting;           /* a command is out, its prompt has not come back           */
    char        cmd[ELM_CMD_MAX];   /* that command, without the CR                             */
    char        tx[ELM_CMD_MAX + 2];/* the bytes handed to the platform                         */
    uint32_t    sent_ms, timeout_ms;
    char        rx[ELM_RX_MAX];
    uint16_t    rx_len;
    uint32_t    poll_n;             /* poll slots handed out                                    */
    uint8_t     timing_step;        /* optional fast timing setup after the bus opens           */
    bool        plain_pid;          /* clone rejected the expected-response suffix               */
    uint8_t     rest_n;             /* position in the slow rotation                            */
    uint8_t     cur;                /* what the outstanding request is for (internal)           */
    uint8_t     fail_streak;        /* failed ECU requests in a row                             */
    uint32_t    last_good_ms;
    uint8_t     miss[CAR_FIELD_COUNT];
    bool        clone_suspect;      /* the adapter answered "?" to ATIB / ATIIA / ATSW: a fake
                                       "v1.5" that cannot do the Toyota init                    */
    elm_kind_t  last_error;         /* the last reply that was not what we wanted               */
    char        version[ELM_TEXT_MAX];  /* "ELM327 v1.5"                                        */
    uint32_t    good, bad;          /* ECU requests answered / not answered (for the log)       */
} elm_link_t;

void elm_link_start(elm_link_t *l, car_data_t *car, uint32_t now_ms);
/* The next bytes to send, or NULL when there is nothing to send now. Also runs the timeouts. */
const char *elm_link_poll(elm_link_t *l, car_data_t *car, uint32_t now_ms);
void elm_link_rx(elm_link_t *l, car_data_t *car, const char *bytes, size_t n, uint32_t now_ms);
static inline elm_link_state_t elm_link_state(const elm_link_t *l) { return l->state; }
const char *elm_fail_name(elm_fail_t f);

/* How long to wait before reconnect attempt `attempt` (1, 2, 3 ...): 1, 2, 4, 8, then 15 s. */
uint32_t elm_backoff_ms(unsigned attempt);

#ifdef __cplusplus
}
#endif
#endif
