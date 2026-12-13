/* triplog.h - the trip log: a compact record of every drive, kept in a raw flash partition used
 * as a ring (the oldest data is overwritten). Plain C99, no platform calls: the flash is reached
 * through three callbacks, so the same code runs on the board and in the host tests.
 *
 *   tlog_open(&log, &flash);              once at power-on: finds the newest data, starts a session
 *   tlog_record(&log, &snap);             once a second
 *   tlog_flush(&log);                     every few seconds (writes what is buffered in RAM)
 *
 * Layout. The partition is cut in 4096-byte sectors. Each used sector starts with a 16-byte header
 *   "EVLG" | version u8 | flags u8 (bit 0: first sector of a session) | seq u32 | session u32 | crc16
 * (little endian; crc16 over the first 14 bytes) and is followed by frames
 *   len u8 (1..250) | payload | crc16 over len and payload
 * A len byte of 0xFF is erased flash: the end of that sector. A frame that fails its CRC (a power cut
 * in the middle of a write) ends that sector too. seq counts sectors ever written; session counts
 * power-ons. Both survive restarts because they are found again by reading the headers.
 * Every session starts in a fresh sector, so a cut can only ever damage the sector being written.
 *
 * Records inside the payloads, one second at a time ("delta" = signed difference from the value
 * last written, zigzag varint; the encoder state restarts at every sector, so each sector decodes
 * on its own):
 *   0x00..0x7F  a sample: bits 0..5 say rpm, speed, coolant, batt, iat, throttle changed; bit 6 says
 *               a second byte follows whose bits 0..4 say stft, ltft, o2, status, valid changed.
 *               Then one delta per changed value. Time advances by 1 s.
 *   0x80 | n-1  n seconds (1..64) in which nothing changed.
 *   0xC0 t      time: the next sample is at t seconds since power-on (varint).
 *   0xC1 s      warning state s came on       0xC2 s      warning state s went off
 *   0xC3        link to the car lost          0xC4        link to the car found
 *   0xC5 n c..  stored codes now (n, then n x u16 LE)     0xC6 n c..  pending codes now
 * Values are stored as small whole numbers (field i is CAR_F_* bit i): rpm/10, km/h, deg C, V*10, deg C, throttle %*2.55,
 * trims %*1.28, O2 V*200, status = mil | stored count << 1 | pending count << 5, valid = CAR_F_* bits
 * with a fresh reading (0 while the link is down). tools/triplog_decode.py reads the same format.
 */
#ifndef TRIPLOG_H
#define TRIPLOG_H

#include <stdbool.h>
#include <stdint.h>
#include "car_data.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TLOG_SECTOR      4096u
#define TLOG_HEADER      16u
#define TLOG_VERSION     1u
#define TLOG_FRAME_MAX   250u        /* payload bytes per frame                                   */
#define TLOG_NFIELDS     11u         /* rpm speed coolant batt iat throttle stft ltft o2 status valid */

typedef struct {
    void    *user;
    uint32_t sectors;                                               /* partition size / 4096    */
    int (*read)(void *user, uint32_t off, void *buf, uint32_t len); /* 0 = ok                   */
    int (*write)(void *user, uint32_t off, const void *buf, uint32_t len);
    int (*erase)(void *user, uint32_t off);                         /* one sector at off        */
} tlog_flash_t;

/* What the dashboard hands over once a second. */
typedef struct {
    uint32_t   t;            /* seconds since power-on                                           */
    bool       link_ok;      /* the ECU is answering                                             */
    uint32_t   warn_active;  /* warn_out_t.active                                                */
    car_data_t car;
} tlog_snap_t;

typedef struct {
    const tlog_flash_t *f;
    bool     ok;             /* false: logging stopped (no partition or a flash error)           */
    uint32_t session, seq;
    uint32_t sector;         /* sector being written                                             */
    uint32_t wr;             /* next free byte in it                                             */
    uint8_t  frame[TLOG_FRAME_MAX];
    uint32_t flen;
    /* encoder state, restarted at every sector */
    bool     fresh;          /* nothing written in this sector yet: next record is a time        */
    uint32_t next_t;
    int32_t  prev[TLOG_NFIELDS];
    uint8_t  run;
    bool     link;
    uint32_t active;
    uint8_t  codes[2][1 + CAR_DTC_MAX];   /* last written stored / pending lists: count, codes   */
    uint16_t code_v[2][CAR_DTC_MAX];
    /* counters for tests and the serial log */
    uint32_t bytes_written, sectors_used;
} tlog_t;

bool tlog_open(tlog_t *log, const tlog_flash_t *f);
void tlog_record(tlog_t *log, const tlog_snap_t *snap);
void tlog_flush(tlog_t *log);

/* The values of one snapshot as the whole numbers the log stores (also used by the tests). */
void tlog_fields(const tlog_snap_t *snap, int32_t out[TLOG_NFIELDS]);

/* ---- reading back (host tests; the laptop uses tools/triplog_decode.py) ---------------------- */
enum { TLOG_EV_WARN_ON = 1, TLOG_EV_WARN_OFF, TLOG_EV_LINK_LOST, TLOG_EV_LINK_FOUND,
       TLOG_EV_STORED, TLOG_EV_PENDING };

typedef struct {
    void *user;
    void (*session)(void *user, uint32_t session, bool partial);
    void (*row)(void *user, uint32_t t, const int32_t v[TLOG_NFIELDS]);
    void (*event)(void *user, uint32_t t, int type, int arg, const uint16_t *codes);
} tlog_reader_t;

/* Decodes every session still in flash, oldest first. Returns the number of sessions. */
int tlog_decode(const tlog_flash_t *f, const tlog_reader_t *r);

uint16_t tlog_crc16(const uint8_t *p, uint32_t n, uint16_t crc);

#ifdef __cplusplus
}
#endif
#endif
