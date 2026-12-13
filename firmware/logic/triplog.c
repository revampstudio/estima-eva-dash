/* triplog.c - see triplog.h for the format. */
#include "triplog.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SECOND_MAX 170u     /* most bytes one second can need: time, run, link, 32 warnings, 2 code lists, sample */

uint16_t tlog_crc16(const uint8_t *p, uint32_t n, uint16_t crc)      /* CRC-16/CCITT-FALSE when crc = 0xFFFF */
{
    while (n--) {
        crc ^= (uint16_t)(*p++ << 8);
        for (int i = 0; i < 8; i++) crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* A valid sector header? Fills seq, session, flags. */
static bool header_ok(const uint8_t h[TLOG_HEADER], uint32_t *seq, uint32_t *session, uint8_t *flags)
{
    if (memcmp(h, "EVLG", 4) != 0 || h[4] != TLOG_VERSION) return false;
    if (tlog_crc16(h, 14, 0xFFFF) != (uint16_t)(h[14] | h[15] << 8)) return false;
    *flags = h[5]; *seq = get32(h + 6); *session = get32(h + 10);
    return true;
}

/* ------------------------------------------------------------------ writing */

static void fail(tlog_t *log) { log->ok = false; }

static void reset_encoder(tlog_t *log)
{
    memset(log->prev, 0, sizeof log->prev);
    log->run = 0;
    log->fresh = true;
}

static void put(tlog_t *log, uint8_t b) { log->frame[log->flen++] = b; }

static void put_var(tlog_t *log, uint32_t v)
{
    while (v >= 0x80) { put(log, (uint8_t)(v | 0x80)); v >>= 7; }
    put(log, (uint8_t)v);
}

static void put_run(tlog_t *log)
{
    if (log->run) { put(log, (uint8_t)(0x80 | (log->run - 1))); log->run = 0; }
}

/* Writes the frame buffered in RAM: one flash write of len, payload, crc. */
static void seal(tlog_t *log)
{
    put_run(log);
    if (!log->ok || log->flen == 0) return;
    uint8_t buf[TLOG_FRAME_MAX + 3];
    buf[0] = (uint8_t)log->flen;
    memcpy(buf + 1, log->frame, log->flen);
    uint16_t crc = tlog_crc16(buf, log->flen + 1, 0xFFFF);
    buf[log->flen + 1] = (uint8_t)crc; buf[log->flen + 2] = (uint8_t)(crc >> 8);
    if (log->f->write(log->f->user, log->sector * TLOG_SECTOR + log->wr, buf, log->flen + 3) != 0) { fail(log); return; }
    log->wr += log->flen + 3;
    log->bytes_written += log->flen + 3;
    log->flen = 0;
}

/* Erases the next sector and writes its header. */
static void new_sector(tlog_t *log, bool first)
{
    log->sector = (log->sector + 1) % log->f->sectors;
    uint8_t h[TLOG_HEADER];
    memcpy(h, "EVLG", 4);
    h[4] = TLOG_VERSION; h[5] = first ? 1 : 0;
    put32(h + 6, ++log->seq); put32(h + 10, log->session);
    uint16_t crc = tlog_crc16(h, 14, 0xFFFF);
    h[14] = (uint8_t)crc; h[15] = (uint8_t)(crc >> 8);
    const uint32_t off = log->sector * TLOG_SECTOR;
    if (log->f->erase(log->f->user, off) != 0 || log->f->write(log->f->user, off, h, TLOG_HEADER) != 0) { fail(log); return; }
    log->wr = TLOG_HEADER;
    log->bytes_written += TLOG_HEADER;
    log->sectors_used++;
    reset_encoder(log);
}

bool tlog_open(tlog_t *log, const tlog_flash_t *f)
{
    memset(log, 0, sizeof *log);
    log->f = f;
    if (!f || f->sectors < 2) return false;
    log->ok = true;
    bool any = false;
    uint32_t newest = 0;
    for (uint32_t s = 0; s < f->sectors; s++) {
        uint8_t h[TLOG_HEADER];
        uint32_t seq, session; uint8_t flags;
        if (f->read(f->user, s * TLOG_SECTOR, h, TLOG_HEADER) != 0) { log->ok = false; return false; }
        if (!header_ok(h, &seq, &session, &flags)) continue;
        if (!any || seq > log->seq) { log->seq = seq; newest = s; }
        if (!any || session > log->session) log->session = session;
        any = true;
    }
    log->sector = any ? newest : f->sectors - 1;    /* new_sector() steps on to the next one */
    log->session++;
    new_sector(log, true);
    return log->ok;
}

static int32_t r(float v) { return (int32_t)lroundf(v); }

void tlog_fields(const tlog_snap_t *snap, int32_t v[TLOG_NFIELDS])
{
    const car_data_t *c = &snap->car;
    /* field i is CAR_F_* bit i */
    v[0] = r(c->rpm / 10.0f);        v[1] = r(c->speed_kmh);      v[2] = r(c->coolant_c);
    v[3] = r(c->batt_v * 10.0f);     v[4] = r(c->iat_c);          v[5] = r(c->throttle_pct * 2.55f);
    v[6] = r(c->stft_pct * 1.28f);   v[7] = r(c->ltft_pct * 1.28f);
    v[8] = r(c->o2_v * 200.0f);
    v[9] = (c->mil ? 1 : 0) | (c->dtc_count & 15) << 1 | (c->pending_count & 15) << 5;
    v[10] = snap->link_ok ? (int32_t)(c->valid & CAR_F_ALL) : 0;
}

static void codes(tlog_t *log, int k, uint8_t n, const uint16_t *list)
{
    if (n > CAR_DTC_MAX) n = CAR_DTC_MAX;
    if (log->codes[k][0] == n && memcmp(log->code_v[k], list, n * sizeof *list) == 0) return;
    put_run(log);
    put(log, (uint8_t)(0xC5 + k)); put(log, n);
    for (int i = 0; i < n; i++) { put(log, (uint8_t)list[i]); put(log, (uint8_t)(list[i] >> 8)); }
    log->codes[k][0] = n;
    memcpy(log->code_v[k], list, n * sizeof *list);
}

void tlog_record(tlog_t *log, const tlog_snap_t *snap)
{
    if (!log->ok) return;
    if (!log->fresh && snap->t < log->next_t) return;            /* same second twice */
    if (log->flen + SECOND_MAX > TLOG_FRAME_MAX) seal(log);
    if (log->wr + 3 + log->flen + SECOND_MAX > TLOG_SECTOR) { seal(log); new_sector(log, false); }
    if (!log->ok) return;

    if (log->fresh || snap->t != log->next_t) { put_run(log); put(log, 0xC0); put_var(log, snap->t); log->fresh = false; }

    if (snap->link_ok != log->link) { put_run(log); put(log, snap->link_ok ? 0xC4 : 0xC3); log->link = snap->link_ok; }
    const uint32_t diff = snap->warn_active ^ log->active;
    for (int s = 0; s < 32; s++) {
        if (!((diff >> s) & 1u)) continue;
        put_run(log);
        put(log, ((snap->warn_active >> s) & 1u) ? 0xC1 : 0xC2); put(log, (uint8_t)s);
    }
    log->active = snap->warn_active;
    codes(log, 0, snap->car.dtc_count, snap->car.dtc);
    codes(log, 1, snap->car.pending_count, snap->car.pending);

    int32_t v[TLOG_NFIELDS];
    tlog_fields(snap, v);
    const uint16_t valid = (uint16_t)v[10];
    uint32_t mask = 0;
    for (uint32_t i = 0; i < TLOG_NFIELDS; i++) {
        if (i < CAR_FIELD_COUNT && !((valid >> i) & 1u)) v[i] = log->prev[i];   /* no reading: keep the old number */
        if (v[i] != log->prev[i]) mask |= 1u << i;
    }
    if (mask == 0) {
        if (++log->run == 64) put_run(log);
    } else {
        put_run(log);
        put(log, (uint8_t)((mask & 0x3F) | (mask >> 6 ? 0x40 : 0)));
        if (mask >> 6) put(log, (uint8_t)(mask >> 6));
        for (uint32_t i = 0; i < TLOG_NFIELDS; i++) {
            if (!((mask >> i) & 1u)) continue;
            const int32_t d = v[i] - log->prev[i];
            put_var(log, ((uint32_t)d << 1) ^ (uint32_t)(d >> 31));          /* zigzag */
            log->prev[i] = v[i];
        }
    }
    log->next_t = snap->t + 1;
}

void tlog_flush(tlog_t *log) { seal(log); }

/* ------------------------------------------------------------------ reading */

typedef struct { uint32_t seq, sector, session; uint8_t flags; } hdr_t;

static int by_seq(const void *a, const void *b)
{
    const hdr_t *x = a, *y = b;
    return x->seq < y->seq ? -1 : x->seq > y->seq;
}

typedef struct {
    const tlog_reader_t *r;
    uint32_t t;
    int32_t  v[TLOG_NFIELDS];
    int      link;               /* -1 unknown, 0 lost, 1 found */
    uint32_t active;
    uint8_t  n[2];
    uint16_t list[2][CAR_DTC_MAX];
} dec_t;

static bool get_var(const uint8_t *p, uint32_t n, uint32_t *i, uint32_t *out)
{
    uint32_t v = 0;
    for (int sh = 0; sh < 35; sh += 7) {
        if (*i >= n) return false;
        const uint8_t b = p[(*i)++];
        v |= (uint32_t)(b & 0x7F) << sh;
        if (!(b & 0x80)) { *out = v; return true; }
    }
    return false;
}

static void ev(dec_t *d, int type, int arg, const uint16_t *list)
{
    if (d->r->event) d->r->event(d->r->user, d->t, type, arg, list);
}

/* One frame's payload. false: something did not parse (the rest of the sector is skipped). */
static bool payload(dec_t *d, const uint8_t *p, uint32_t n)
{
    uint32_t i = 0;
    while (i < n) {
        const uint8_t op = p[i++];
        if (op < 0x80) {
            uint32_t mask = op & 0x3F;
            if (op & 0x40) { if (i >= n) return false; mask |= (uint32_t)p[i++] << 6; }
            for (uint32_t k = 0; k < TLOG_NFIELDS; k++) {
                if (!((mask >> k) & 1u)) continue;
                uint32_t z;
                if (!get_var(p, n, &i, &z)) return false;
                d->v[k] += (int32_t)(z >> 1) ^ -(int32_t)(z & 1);
            }
            if (d->r->row) d->r->row(d->r->user, d->t, d->v);
            d->t++;
        } else if (op < 0xC0) {
            for (int k = 0; k <= (op & 0x3F); k++) { if (d->r->row) d->r->row(d->r->user, d->t, d->v); d->t++; }
        } else if (op == 0xC0) {
            if (!get_var(p, n, &i, &d->t)) return false;
        } else if (op == 0xC1 || op == 0xC2) {
            if (i >= n) return false;
            const uint8_t s = p[i++];
            const bool on = op == 0xC1;
            if (s < 32 && (((d->active >> s) & 1u) != on)) {
                d->active ^= 1u << s;
                ev(d, on ? TLOG_EV_WARN_ON : TLOG_EV_WARN_OFF, s, NULL);
            }
        } else if (op == 0xC3 || op == 0xC4) {
            const int l = op == 0xC4;
            if (d->link != l) { d->link = l; ev(d, l ? TLOG_EV_LINK_FOUND : TLOG_EV_LINK_LOST, 0, NULL); }
        } else if (op == 0xC5 || op == 0xC6) {
            const int k = op - 0xC5;
            if (i >= n || p[i] > CAR_DTC_MAX || i + 1 + 2u * p[i] > n) return false;
            const uint8_t c = p[i++];
            uint16_t list[CAR_DTC_MAX];
            for (int j = 0; j < c; j++, i += 2) list[j] = (uint16_t)(p[i] | p[i + 1] << 8);
            if (c != d->n[k] || memcmp(list, d->list[k], c * sizeof *list) != 0) {
                d->n[k] = c; memcpy(d->list[k], list, sizeof list);
                ev(d, k ? TLOG_EV_PENDING : TLOG_EV_STORED, c, list);
            }
        } else {
            return false;
        }
    }
    return true;
}

static void sector(const tlog_flash_t *f, dec_t *d, uint32_t s)
{
    uint8_t buf[TLOG_SECTOR];
    if (f->read(f->user, s * TLOG_SECTOR, buf, TLOG_SECTOR) != 0) return;
    memset(d->v, 0, sizeof d->v);                    /* the encoder restarts at every sector */
    uint32_t i = TLOG_HEADER;
    while (i + 3 <= TLOG_SECTOR) {
        const uint32_t n = buf[i];
        if (n == 0 || n > TLOG_FRAME_MAX || i + n + 3 > TLOG_SECTOR) break;        /* 0xFF: erased */
        if (tlog_crc16(buf + i, n + 1, 0xFFFF) != (uint16_t)(buf[i + n + 1] | buf[i + n + 2] << 8)) break;
        if (!payload(d, buf + i + 1, n)) break;
        i += n + 3;
    }
}

int tlog_decode(const tlog_flash_t *f, const tlog_reader_t *r)
{
    hdr_t *h = malloc(f->sectors * sizeof *h);
    if (!h) return 0;
    uint32_t n = 0;
    for (uint32_t s = 0; s < f->sectors; s++) {
        uint8_t b[TLOG_HEADER];
        if (f->read(f->user, s * TLOG_SECTOR, b, TLOG_HEADER) != 0) continue;
        if (header_ok(b, &h[n].seq, &h[n].session, &h[n].flags)) h[n++].sector = s;
    }
    qsort(h, n, sizeof *h, by_seq);
    int sessions = 0;
    dec_t d;
    for (uint32_t i = 0; i < n; i++) {
        if (i == 0 || h[i].session != h[i - 1].session) {
            memset(&d, 0, sizeof d);
            d.r = r; d.link = -1;
            sessions++;
            if (r->session) r->session(r->user, h[i].session, !(h[i].flags & 1));
        }
        sector(f, &d, h[i].sector);
    }
    free(h);
    return sessions;
}
