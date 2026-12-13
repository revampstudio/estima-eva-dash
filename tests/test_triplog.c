/* test_triplog.c - the trip log (firmware/logic/triplog.c) against a simulated NOR flash:
 * round trip, ring wrap-around, power cuts mid-write and mid-erase, an erased partition, and a
 * realistic one-hour drive that measures bytes per second. It also writes a sample image and the
 * CSVs the C decoder makes of it, for run-tests.sh to compare with tools/triplog_decode.py.
 *
 *   dash_triplog_tests [outdir]     (outdir: where triplog-sample.bin and triplog-c/ go)
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "triplog.h"
#include "warn.h"

/* the field order is the CAR_F_* bit order, so a field's valid bit is 1 << its index */
_Static_assert(CAR_F_RPM == 1 && CAR_F_SPEED == 2 && CAR_F_COOLANT == 4 && CAR_F_BATT == 8 && CAR_F_IAT == 16 &&
               CAR_F_THROTTLE == 32 && CAR_F_STFT == 64 && CAR_F_LTFT == 128 && CAR_F_O2 == 256, "field order");

static int s_checks, s_fails, s_tests;
static const char *s_test = "";
#define CHECK(cond) do { \
        s_checks++; \
        if (!(cond)) { s_fails++; printf("  FAIL %s (%s:%d): %s\n", s_test, __FILE__, __LINE__, #cond); } \
    } while (0)
#define TEST(name) do { s_test = name; s_tests++; } while (0)

/* ------------------------------------------------------------------ simulated NOR flash */
/* Writing can only clear bits; erasing sets a whole sector to 0xFF. `budget` is how many more
 * bytes may be written or erased before the power goes (-1: never); a cut erase leaves the
 * sector half erased. After a cut every call fails until the "board" restarts. */
typedef struct { uint8_t *mem; uint32_t sectors; long budget; int dead; } nor_t;

static int nor_read(void *u, uint32_t off, void *buf, uint32_t len)
{
    nor_t *n = u;
    if (off + len > n->sectors * TLOG_SECTOR) return -1;
    memcpy(buf, n->mem + off, len);
    return 0;
}

static int nor_write(void *u, uint32_t off, const void *buf, uint32_t len)
{
    nor_t *n = u;
    if (n->dead || off + len > n->sectors * TLOG_SECTOR) return -1;
    const uint8_t *b = buf;
    for (uint32_t i = 0; i < len; i++) {
        if (n->budget == 0) { n->dead = 1; return -1; }
        if (n->budget > 0) n->budget--;
        n->mem[off + i] &= b[i];
    }
    return 0;
}

static int nor_erase(void *u, uint32_t off)
{
    nor_t *n = u;
    if (n->dead || off % TLOG_SECTOR || off >= n->sectors * TLOG_SECTOR) return -1;
    if (n->budget >= 0 && n->budget < (long)TLOG_SECTOR) {          /* the power goes half way */
        if (n->budget & 1) memset(n->mem + off + TLOG_SECTOR - n->budget, 0xFF, (size_t)n->budget);  /* the header survives */
        else               memset(n->mem + off, 0xFF, (size_t)n->budget);
        n->budget = 0; n->dead = 1;
        return -1;
    }
    if (n->budget > 0) n->budget -= TLOG_SECTOR;
    memset(n->mem + off, 0xFF, TLOG_SECTOR);
    return 0;
}

static nor_t s_nor;
static tlog_flash_t s_flash = { &s_nor, 0, nor_read, nor_write, nor_erase };

static void nor_new(uint32_t sectors)
{
    free(s_nor.mem);
    s_nor.mem = malloc(sectors * TLOG_SECTOR);
    memset(s_nor.mem, 0xFF, sectors * TLOG_SECTOR);
    s_nor.sectors = s_flash.sectors = sectors;
    s_nor.budget = -1; s_nor.dead = 0;
}
static void nor_restart(void) { s_nor.budget = -1; s_nor.dead = 0; }

/* ------------------------------------------------------------------ a realistic drive */
/* One snapshot a second, read the way the board reads the car: rpm, speed, battery and coolant
 * fresh every second, the rest (throttle, intake, trims, O2, codes) one per second in turn, so
 * each of those changes at most every 8 s. Values in the ECU's own steps, with sensor noise. */
static uint32_t s_rng = 12345;
static float rnd(void) { s_rng ^= s_rng << 13; s_rng ^= s_rng >> 17; s_rng ^= s_rng << 5; return (float)(s_rng % 100000u) / 100000.0f; }
static float noise(float sd) { return sd * (rnd() + rnd() + rnd() - 1.5f) * 2.0f; }
static float q(float v, float step) { return roundf(v / step) * step; }

typedef struct { float speed, target, coolant, iat; int phase_left; int warm_rest; } drive_t;

static void drive_step(drive_t *d, uint32_t t, tlog_snap_t *s)
{
    car_data_t *c = &s->car;
    /* speed: a cold idle, town traffic, a motorway stretch, town again */
    if (--d->phase_left <= 0) {
        if (t < 120)       { d->target = 0;  d->phase_left = 120; }
        else if (t < 1600 || t > 3100) { d->target = d->target > 0 ? 0 : 35 + 25 * rnd(); d->phase_left = d->target > 0 ? 40 + (int)(50 * rnd()) : 15 + (int)(30 * rnd()); }
        else               { d->target = 95 + 15 * rnd(); d->phase_left = 120 + (int)(200 * rnd()); }
    }
    const float acc = d->target > d->speed ? 2.0f : -3.0f;
    if (fabsf(d->target - d->speed) <= fabsf(acc)) d->speed = d->target; else d->speed += acc;
    const float sp = d->speed > 0.5f ? d->speed + noise(0.4f) : 0.0f;

    d->coolant += d->coolant < 89 ? 0.13f : noise(0.05f);
    if (d->coolant > 93) d->coolant = 93;
    d->iat += (sp < 1 ? 0.02f : -0.03f) + noise(0.05f);
    if (d->iat < 24) d->iat = 24;
    if (d->iat > 48) d->iat = 48;

    float rpm;
    if (sp < 1) rpm = (d->coolant < 60 ? 1050.0f : 750.0f) + noise(12);
    else {
        const float k = sp < 20 ? 55 : sp < 40 ? 35 : sp < 65 ? 26 : 20;
        rpm = sp * k + (acc > 0 && d->speed < d->target ? 350 : 0) + noise(25);
        if (rpm < 800) rpm = 800 + noise(10);
    }
    c->rpm = q(rpm, 0.25f);
    c->speed_kmh = q(sp, 1);
    c->coolant_c = q(d->coolant, 1);
    c->batt_v = q((sp < 1 ? 13.9f : 14.1f) + noise(0.04f), 0.1f);
    switch (t % 8) {                                  /* the shared "rest" slot */
        case 0: c->throttle_pct = q((sp < 1 ? 13.0f : d->speed < d->target ? 32.0f : 19.0f) + noise(1.5f), 100.0f / 255); break;
        case 1: c->iat_c = q(d->iat, 1); break;
        case 2: c->stft_pct = q(noise(4), 100.0f / 128); break;
        case 3: c->ltft_pct = q(3.1f + (rnd() < 0.05f ? 0.8f : 0), 100.0f / 128); break;
        case 4: c->o2_v = q(0.1f + 0.75f * rnd(), 0.005f); break;
        default: break;
    }
    c->valid = CAR_F_ALL;
    c->supported = CAR_F_ALL;
    s->link_ok = true;
    s->t = t;
}

/* ------------------------------------------------------------------ expected vs decoded */
#define MAX_ROWS 40000
typedef struct { uint32_t t; int32_t v[TLOG_NFIELDS]; } row_t;
typedef struct { uint32_t t; int type, arg; } event_t;

typedef struct {
    uint32_t session[64]; bool partial[64]; int nsess;
    int first_row[64], first_ev[64];
    row_t *rows; int nrows;
    event_t ev[4000]; int nev;
} got_t;

static void cb_session(void *u, uint32_t session, bool partial)
{
    got_t *g = u;
    if (g->nsess < 64) { g->session[g->nsess] = session; g->partial[g->nsess] = partial; g->first_row[g->nsess] = g->nrows; g->first_ev[g->nsess] = g->nev; }
    g->nsess++;
}
static void cb_row(void *u, uint32_t t, const int32_t v[TLOG_NFIELDS])
{
    got_t *g = u;
    if (g->nrows < MAX_ROWS) { g->rows[g->nrows].t = t; memcpy(g->rows[g->nrows].v, v, sizeof g->rows[0].v); }
    g->nrows++;
}
static void cb_event(void *u, uint32_t t, int type, int arg, const uint16_t *codes)
{
    (void)codes;
    got_t *g = u;
    if (g->nev < 4000) { g->ev[g->nev].t = t; g->ev[g->nev].type = type; g->ev[g->nev].arg = arg; }
    g->nev++;
}

static got_t *decode(void)
{
    static got_t g;
    static row_t rows[MAX_ROWS];
    memset(&g, 0, sizeof g);
    g.rows = rows;
    tlog_reader_t r = { &g, cb_session, cb_row, cb_event };
    const int n = tlog_decode(&s_flash, &r);
    CHECK(n == g.nsess);
    return &g;
}

/* What the decoder should give back for a snapshot: invalid fields keep the last number written. */
typedef struct { row_t rows[MAX_ROWS]; int n; int32_t last[TLOG_NFIELDS]; } want_t;

static void want_add(want_t *w, const tlog_snap_t *s)
{
    row_t *r = &w->rows[w->n++];
    r->t = s->t;
    tlog_fields(s, r->v);
    for (unsigned i = 0; i < CAR_FIELD_COUNT; i++) if (!((r->v[10] >> i) & 1)) r->v[i] = w->last[i];
    memcpy(w->last, r->v, sizeof w->last);
}

/* Rows match where they are valid (a field without a reading carries no meaning). */
static bool same_row(const row_t *a, const row_t *b)
{
    if (a->t != b->t || a->v[9] != b->v[9] || a->v[10] != b->v[10]) return false;
    for (unsigned i = 0; i < CAR_FIELD_COUNT; i++) if (((a->v[10] >> i) & 1) && a->v[i] != b->v[i]) return false;
    return true;
}

static int rows_of(const got_t *g, int k) { return (k + 1 < g->nsess ? g->first_row[k + 1] : g->nrows) - g->first_row[k]; }

/* The decoded session k equals want, rows [from, from + rows_of) */
static bool session_matches(const got_t *g, int k, const want_t *w, int from)
{
    const int n = rows_of(g, k);
    if (from < 0 || from + n > w->n) return false;
    for (int i = 0; i < n; i++) if (!same_row(&g->rows[g->first_row[k] + i], &w->rows[from + i])) return false;
    return true;
}

/* Record `secs` seconds of driving into an open log, flushing every 5 s like the board. */
static want_t s_want[4];
static void drive(tlog_t *log, want_t *w, uint32_t t0, uint32_t secs, drive_t *d, bool events)
{
    tlog_snap_t s;
    memset(&s, 0, sizeof s);
    for (uint32_t t = t0; t < t0 + secs; t++) {
        drive_step(d, t, &s);
        if (events) {
            if (t >= 600 && t < 608) { s.link_ok = false; }                                  /* link drops 8 s */
            s.warn_active = (1u << WARN_NORMAL);
            if (t >= 1500 && t < 1620) s.warn_active = 1u << WARN_CHARGING_FAULT;
            if (t >= 2000) { s.car.pending_count = 1; s.car.pending[0] = 0x0171; }
            if (t >= 2500 && t < 2700) { s.car.dtc_count = 2; s.car.dtc[0] = 0x0171; s.car.dtc[1] = 0x0420; s.car.mil = true; }
            else { s.car.dtc_count = 0; s.car.mil = false; }
        }
        tlog_record(log, &s);
        if (w) want_add(w, &s);
        if ((t + 1) % 5 == 0) tlog_flush(log);
    }
}

/* ------------------------------------------------------------------ the tests */

static void test_erased(void)
{
    TEST("an erased partition: nothing to decode, the first session starts at sector 0");
    nor_new(64);
    got_t *g = decode();
    CHECK(g->nsess == 0 && g->nrows == 0);
    tlog_t log;
    CHECK(tlog_open(&log, &s_flash));
    CHECK(log.session == 1 && log.seq == 1 && log.sector == 0);

    TEST("random rubbish in the partition: the board still starts, and the log works");
    for (uint32_t i = 0; i < 64 * TLOG_SECTOR; i++) s_nor.mem[i] = (uint8_t)(rnd() * 256);
    g = decode();
    CHECK(g->nsess == 0);
    CHECK(tlog_open(&log, &s_flash));
    drive_t d = { 0 }; d.coolant = 20; d.iat = 25;
    s_want[0].n = 0;
    drive(&log, &s_want[0], 0, 300, &d, false);
    tlog_flush(&log);
    g = decode();
    CHECK(g->nsess == 1 && rows_of(g, 0) == 300 && session_matches(g, 0, &s_want[0], 0) && !g->partial[0]);

    TEST("no partition (too small): open fails, record and flush do nothing");
    tlog_flash_t tiny = s_flash; tiny.sectors = 1;
    CHECK(!tlog_open(&log, &tiny));
    tlog_snap_t s; memset(&s, 0, sizeof s);
    tlog_record(&log, &s); tlog_flush(&log);
    CHECK(!log.ok);
}

static double s_bps, s_flash_bps;

static void test_round_trip(void)
{
    TEST("round trip: a one-hour drive with warnings, a lost link and codes comes back exactly");
    nor_new(2048);                                    /* 8 MB, the real partition */
    tlog_t log;
    CHECK(tlog_open(&log, &s_flash));
    drive_t d = { 0 }; d.coolant = 20; d.iat = 25;
    s_want[0].n = 0; memset(s_want[0].last, 0, sizeof s_want[0].last);
    drive(&log, &s_want[0], 3, 3600, &d, true);
    tlog_flush(&log);
    CHECK(log.ok);
    got_t *g = decode();
    CHECK(g->nsess == 1 && g->session[0] == 1 && !g->partial[0]);
    CHECK(g->nrows == 3600);
    CHECK(session_matches(g, 0, &s_want[0], 0));
    /* the events, in order, at the right seconds */
    const event_t want_ev[] = {
        { 3, TLOG_EV_LINK_FOUND, 0 }, { 3, TLOG_EV_WARN_ON, WARN_NORMAL },
        { 600, TLOG_EV_LINK_LOST, 0 }, { 608, TLOG_EV_LINK_FOUND, 0 },
        { 1500, TLOG_EV_WARN_OFF, WARN_NORMAL }, { 1500, TLOG_EV_WARN_ON, WARN_CHARGING_FAULT },
        { 1620, TLOG_EV_WARN_ON, WARN_NORMAL }, { 1620, TLOG_EV_WARN_OFF, WARN_CHARGING_FAULT },
        { 2000, TLOG_EV_PENDING, 1 }, { 2500, TLOG_EV_STORED, 2 }, { 2700, TLOG_EV_STORED, 0 } };
    const int nwant = (int)(sizeof want_ev / sizeof want_ev[0]);
    CHECK(g->nev == nwant);
    for (int i = 0; i < nwant && i < g->nev; i++)
        CHECK(g->ev[i].t == want_ev[i].t && g->ev[i].type == want_ev[i].type && g->ev[i].arg == want_ev[i].arg);

    s_bps = (double)log.bytes_written / 3600.0;
    s_flash_bps = (double)log.sectors_used * TLOG_SECTOR / 3600.0;
    printf("  realistic 1 h drive: %u bytes written (%.2f B/s), %u sectors (%.2f B/s of flash); "
           "8 MB holds %.0f h of driving\n", (unsigned)log.bytes_written, s_bps, (unsigned)log.sectors_used,
           s_flash_bps, 2047.0 * TLOG_SECTOR / s_flash_bps / 3600.0);
    CHECK(s_flash_bps < 8.0);

    TEST("a second power-on: session 2 in a fresh sector, session 1 untouched");
    const uint32_t s1_last = log.sector;
    CHECK(tlog_open(&log, &s_flash));
    CHECK(log.session == 2 && log.sector == s1_last + 1);
    drive_t d2 = { 0 }; d2.coolant = 80; d2.iat = 30;
    s_want[1].n = 0; memset(s_want[1].last, 0, sizeof s_want[1].last);
    drive(&log, &s_want[1], 2, 200, &d2, false);
    tlog_flush(&log);
    g = decode();
    CHECK(g->nsess == 2 && g->session[1] == 2 && rows_of(g, 0) == 3600 && rows_of(g, 1) == 200);
    CHECK(session_matches(g, 0, &s_want[0], 0) && session_matches(g, 1, &s_want[1], 0));

    TEST("a time gap (the board was busy) and a repeated second are handled");
    CHECK(tlog_open(&log, &s_flash));
    tlog_snap_t s; memset(&s, 0, sizeof s);
    s.link_ok = true; s.car.valid = CAR_F_ALL; s.car.rpm = 800; s.car.batt_v = 14.0f;
    s.t = 10; tlog_record(&log, &s);
    s.t = 10; tlog_record(&log, &s);                  /* same second: ignored */
    s.t = 15; s.car.rpm = 820; tlog_record(&log, &s);
    tlog_flush(&log);
    g = decode();
    CHECK(g->nsess == 3 && rows_of(g, 2) == 2);
    CHECK(g->rows[g->first_row[2]].t == 10 && g->rows[g->first_row[2] + 1].t == 15 && g->rows[g->first_row[2] + 1].v[0] == 82);
}

static void test_valid_mask(void)
{
    TEST("only fresh readings are logged: battery valid, coolant not");
    nor_new(4);
    tlog_t log;
    CHECK(tlog_open(&log, &s_flash));
    tlog_snap_t s; memset(&s, 0, sizeof s);
    s.t = 1; s.link_ok = true; s.car.valid = CAR_F_BATT; s.car.batt_v = 12.3f; s.car.coolant_c = 90;
    tlog_record(&log, &s);
    s.t = 2; s.link_ok = false; s.car.batt_v = 12.9f;                 /* link down: nothing is fresh */
    tlog_record(&log, &s);
    tlog_flush(&log);
    got_t *g = decode();
    CHECK(g->nrows == 2);
    CHECK(g->rows[0].v[10] == CAR_F_BATT && g->rows[0].v[3] == 123 && g->rows[0].v[2] == 0);
    CHECK(g->rows[1].v[10] == 0 && g->rows[1].v[3] == 123);
}

static void test_wrap(void)
{
    TEST("ring wrap-around: the oldest sectors are overwritten, newer sessions stay whole");
    nor_new(12);                                      /* 12 sectors so it wraps many times */
    tlog_t log;
    drive_t d = { 0 }; d.coolant = 20; d.iat = 25;
    static want_t w[30];
    uint32_t sessions = 0;
    int partial_seen = 0;
    for (int k = 0; k < 30; k++) {
        CHECK(tlog_open(&log, &s_flash));
        CHECK(log.session == (uint32_t)k + 1);
        w[k].n = 0; memset(w[k].last, 0, sizeof w[k].last);
        drive(&log, &w[k], 1, 1500 + 700 * (uint32_t)(k % 4), &d, false);
        tlog_flush(&log);
        CHECK(log.ok);
        sessions = log.session;
        got_t *g = decode();
        for (int i = 0; i < g->nsess; i++) {         /* after every session: same checks as below */
            const int j = (int)g->session[i] - 1;
            if (g->partial[i]) { partial_seen++; CHECK(i == 0 && session_matches(g, 0, &w[j], w[j].n - rows_of(g, 0))); }
            else CHECK(rows_of(g, i) == w[j].n && session_matches(g, i, &w[j], 0));
        }
    }
    CHECK(partial_seen > 3);
    got_t *g = decode();
    CHECK(g->nsess >= 2);
    CHECK(g->session[g->nsess - 1] == sessions);
    for (int i = 0; i < g->nsess; i++) {
        const int k = (int)g->session[i] - 1;
        if (i == 0 && g->partial[0]) {               /* its start is gone: what is left is its end */
            const int n = rows_of(g, 0);
            CHECK(n > 0 && n < w[k].n && session_matches(g, 0, &w[k], w[k].n - n));
        } else {
            CHECK(!g->partial[i]);
            CHECK(rows_of(g, i) == w[k].n && session_matches(g, i, &w[k], 0));
        }
        if (i > 0) CHECK(g->session[i] == g->session[i - 1] + 1);
    }
    /* every sector holds a header, seq numbers all different */
    int headers = 0;
    for (uint32_t s = 0; s < 12; s++) headers += memcmp(s_nor.mem + s * TLOG_SECTOR, "EVLG", 4) == 0;
    CHECK(headers == 12);
    printf("  wrap: 30 sessions into 12 sectors, %d still readable at the end; a session cut short "
           "by the ring seen %d times, always decoding to its true end\n", g->nsess, partial_seen);
}

static void test_cut(void)
{
    TEST("power cut mid-write and mid-erase, at every point of a session: older sessions intact, "
         "at most the unflushed seconds lost, the next power-on works");
    const uint32_t N = 10;
    int tried = 0, bad = 0, max_lost = 0;
    for (long budget = 0; budget < 3 * (long)TLOG_SECTOR + 2600; budget += 11) {
        nor_new(N);
        tlog_t log;
        drive_t d = { 0 }; d.coolant = 20; d.iat = 25;
        /* fill the ring so the next session has to erase an old sector */
        static want_t old[8];
        for (int k = 0; k < 6; k++) {
            tlog_open(&log, &s_flash);
            old[k].n = 0; memset(old[k].last, 0, sizeof old[k].last);
            drive(&log, &old[k], 1, 900, &d, false);
            tlog_flush(&log);
        }
        /* the session that gets cut */
        nor_restart();
        s_nor.budget = budget;
        tlog_open(&log, &s_flash);
        static want_t cut;
        cut.n = 0; memset(cut.last, 0, sizeof cut.last);
        tlog_snap_t s; memset(&s, 0, sizeof s);
        uint32_t safe = 0;                            /* seconds known to be in flash */
        for (uint32_t t = 1; t < 2000 && !s_nor.dead; t++) {
            drive_step(&d, t, &s);
            tlog_record(&log, &s);
            want_add(&cut, &s);
            if (t % 5 == 0) { tlog_flush(&log); if (log.ok) safe = t; }
        }
        if (!s_nor.dead) continue;
        tried++;
        CHECK(!log.ok);                               /* the log noticed and stopped */
        /* restart: the board must come up and log again */
        nor_restart();
        CHECK(tlog_open(&log, &s_flash));
        static want_t after;
        after.n = 0; memset(after.last, 0, sizeof after.last);
        const uint32_t after_sn = log.session;      /* 8, or 7 if the cut came before session 7 had a header */
        drive(&log, &after, 1, 120, &d, false);
        tlog_flush(&log);
        got_t *g = decode();
        int ok = g->nsess >= 2 && (after_sn == 7 || after_sn == 8) && g->session[g->nsess - 1] == after_sn
                 && !g->partial[g->nsess - 1] && session_matches(g, g->nsess - 1, &after, 0);
        int lost = (int)cut.n;
        for (int i = 0; i < g->nsess; i++) {
            const uint32_t sn = g->session[i];
            if (sn <= 6) {                           /* older sessions: whole, or the oldest losing its start to the ring */
                const want_t *w = &old[sn - 1];
                if (g->partial[i]) ok &= i == 0 && session_matches(g, i, w, w->n - rows_of(g, i));
                else               ok &= rows_of(g, i) == w->n && session_matches(g, i, w, 0);
            }
            if (sn == 7 && after_sn == 8) {          /* the cut one: a clean beginning of it */
                ok &= session_matches(g, i, &cut, 0) && rows_of(g, i) >= (int)safe;
                lost = (int)cut.n - rows_of(g, i);
            }
        }
        if (safe > 0 && lost > max_lost) max_lost = lost;
        if (!ok) { bad++; if (bad < 4) printf("  cut at byte %ld: decoded wrong\n", budget); }
    }
    CHECK(tried > 1000 && bad == 0);
    printf("  power cuts: %d cut points tried (in erases, headers and frames), %d bad, at most %d s lost\n",
           tried, bad, max_lost);
}

/* ------------------------------------------------------------------ sample for the Python decoder */

static FILE *s_csv;
static char s_dir[600];
static char s_events[2000];
static uint32_t s_ev_t;

static void csv_flush_events_alone(void)
{
    if (s_csv && s_events[0]) { fprintf(s_csv, "%u,,,,,,,,,,,,,%s\n", (unsigned)s_ev_t, s_events); s_events[0] = 0; }
}

static void x_session(void *u, uint32_t session, bool partial)
{
    (void)u; (void)partial;
    csv_flush_events_alone();
    if (s_csv) fclose(s_csv);
    char p[700];
    snprintf(p, sizeof p, "%s/session-%u.csv", s_dir, (unsigned)session);
    s_csv = fopen(p, "w");
    fprintf(s_csv, "t_s,rpm,speed_kmh,batt_v,coolant_c,iat_c,throttle_pct,stft_pct,ltft_pct,o2_v,mil,stored,pending,events\n");
}

static void x_row(void *u, uint32_t t, const int32_t v[TLOG_NFIELDS])
{
    (void)u;
    char f[9][24];
    for (int i = 0; i < 9; i++) f[i][0] = 0;
    const int32_t ok = v[10];
    if (ok & CAR_F_RPM)      snprintf(f[0], 24, "%d", (int)v[0] * 10);
    if (ok & CAR_F_SPEED)    snprintf(f[1], 24, "%d", (int)v[1]);
    if (ok & CAR_F_BATT)     snprintf(f[2], 24, "%.1f", v[3] / 10.0);      /* CSV order: battery before coolant */
    if (ok & CAR_F_COOLANT)  snprintf(f[3], 24, "%d", (int)v[2]);
    if (ok & CAR_F_IAT)      snprintf(f[4], 24, "%d", (int)v[4]);
    if (ok & CAR_F_THROTTLE) snprintf(f[5], 24, "%.1f", v[5] / 2.55);
    if (ok & CAR_F_STFT)     snprintf(f[6], 24, "%.1f", v[6] / 1.28);
    if (ok & CAR_F_LTFT)     snprintf(f[7], 24, "%.1f", v[7] / 1.28);
    if (ok & CAR_F_O2)       snprintf(f[8], 24, "%.3f", v[8] * 0.005);
    if (s_events[0] && s_ev_t != t) csv_flush_events_alone();
    fprintf(s_csv, "%u,%s,%s,%s,%s,%s,%s,%s,%s,%s,%d,%d,%d,%s\n", (unsigned)t, f[0], f[1], f[2], f[3], f[4], f[5], f[6],
            f[7], f[8], (int)(v[9] & 1), (int)((v[9] >> 1) & 15), (int)((v[9] >> 5) & 15), s_events);
    s_events[0] = 0;
}

static void x_event(void *u, uint32_t t, int type, int arg, const uint16_t *codes)
{
    (void)u;
    if (s_events[0] && s_ev_t != t) csv_flush_events_alone();
    s_ev_t = t;
    char e[200];
    switch (type) {
        case TLOG_EV_WARN_ON:  snprintf(e, sizeof e, "on %s", warn_state_id((warn_state_t)arg)); break;
        case TLOG_EV_WARN_OFF: snprintf(e, sizeof e, "off %s", warn_state_id((warn_state_t)arg)); break;
        case TLOG_EV_LINK_LOST:  strcpy(e, "link lost"); break;
        case TLOG_EV_LINK_FOUND: strcpy(e, "link found"); break;
        default: {
            strcpy(e, type == TLOG_EV_STORED ? "stored" : "pending");
            for (int i = 0; i < arg; i++) { char c[6]; car_dtc_to_text(codes[i], c); strcat(e, " "); strcat(e, c); }
        }
    }
    if (s_events[0]) strcat(s_events, "; ");
    strcat(s_events, e);
}

static void write_sample(const char *outdir)
{
    TEST("sample image for the Python decoder");
    nor_new(9);
    tlog_t log;
    for (int k = 0; k < 5; k++) {                     /* wraps: the oldest session comes out partial */
        drive_t d = { 0 }; d.coolant = 20 + 15 * k; d.iat = 25;
        tlog_open(&log, &s_flash);
        drive(&log, NULL, 2, 1300 + 1500 * (uint32_t)(k == 3), &d, true);
        tlog_snap_t s; memset(&s, 0, sizeof s);
        s.t = 4000; s.link_ok = false; tlog_record(&log, &s);       /* key off: link lost, values blank */
        tlog_flush(&log);
    }
    tlog_open(&log, &s_flash);                        /* every warning state once: checks the decoder's names */
    for (uint32_t t = 1; t <= WARN_STATE_COUNT; t++) {
        tlog_snap_t s; memset(&s, 0, sizeof s);
        s.t = t; s.link_ok = true; s.car.valid = CAR_F_BATT; s.car.batt_v = 12.0f + 0.1f * (float)t;
        s.warn_active = 1u << (t - 1);
        tlog_record(&log, &s);
    }
    tlog_flush(&log);
    char p[700];
    snprintf(p, sizeof p, "%s/triplog-sample.bin", outdir);
    FILE *f = fopen(p, "wb");
    CHECK(f != NULL);
    if (!f) return;
    fwrite(s_nor.mem, 1, s_nor.sectors * TLOG_SECTOR, f);
    fclose(f);
    snprintf(s_dir, sizeof s_dir, "%s/triplog-c", outdir);
    mkdir(s_dir, 0755);
    tlog_reader_t r = { NULL, x_session, x_row, x_event };
    const int n = tlog_decode(&s_flash, &r);
    csv_flush_events_alone();
    if (s_csv) fclose(s_csv);
    s_csv = NULL;
    CHECK(n >= 2);
}

int main(int argc, char **argv)
{
    test_erased();
    test_round_trip();
    test_valid_mask();
    test_wrap();
    test_cut();
    write_sample(argc > 1 ? argv[1] : ".");
    printf("%d tests, %d checks, %d failed\n", s_tests, s_checks, s_fails);
    return s_fails ? 1 : 0;
}
