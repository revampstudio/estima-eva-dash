/* elm327.c - see elm327.h. NOT TESTED ON HARDWARE. */
#include "elm327.h"

#include <string.h>

/* ------------------------------------------------------------------ small text helpers */

static char up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
static int hexval(char c)
{
    c = up(c);
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* does the line start with / contain this (upper-case) word? */
static bool starts(const char *line, const char *word) { return strncmp(line, word, strlen(word)) == 0; }
static bool has(const char *line, const char *word) { return strstr(line, word) != NULL; }

/* the same text once spaces and case are ignored */
static bool same_squeezed(const char *a, const char *b)
{
    for (;;) {
        while (*a == ' ') a++;
        while (*b == ' ') b++;
        if (up(*a) != up(*b)) return false;
        if (!*a) return true;
        a++; b++;
    }
}

/* ------------------------------------------------------------------ one line of hex */

/* Hex digits (spaces allowed) into bytes. -1 if the line is not purely hex or has an odd digit. */
static int hex_line(const char *line, uint8_t *out, int max)
{
    int n = 0, hi = -1;
    for (; *line; line++) {
        if (*line == ' ') continue;
        int v = hexval(*line);
        if (v < 0) return -1;
        if (hi < 0) hi = v;
        else {
            if (n >= max) return -1;
            out[n++] = (uint8_t)(hi << 4 | v);
            hi = -1;
        }
    }
    return hi >= 0 ? -1 : n;
}

/* With headers on (ATH1) a KWP line is: format, target, source, [length,] data..., checksum.
 * A reply's own first data byte is 0x41..0x7F, so a first byte of 0x80..0xBF can only be a header.
 * Returns the data in *from / *n, or false if the line is cut short or the checksum is wrong. */
static bool strip_header(const uint8_t *b, int len, const uint8_t **from, int *n)
{
    if (len < 1 || (b[0] & 0xC0) != 0x80) { *from = b; *n = len; return true; }   /* no header */
    int dlen = b[0] & 0x3F, head = 3;
    if (dlen == 0) {                                /* length in its own byte */
        if (len < 5) return false;
        dlen = b[3];
        head = 4;
    }
    if (dlen == 0 || len != head + dlen + 1) return false;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++) sum = (uint8_t)(sum + b[i]);
    if (sum != b[len - 1]) return false;
    *from = b + head;
    *n = dlen;
    return true;
}

/* ------------------------------------------------------------------ the reply parser */

static float parse_volts(const char *line, bool *ok)
{
    /* "12.6V", "12.6 V", "9.8V" */
    float v = 0, scale = 0;
    int digits = 0;
    const char *p = line;
    for (; *p; p++) {
        if (*p >= '0' && *p <= '9') {
            digits++;
            if (scale > 0) { v += (float)(*p - '0') * scale; scale *= 0.1f; }
            else v = v * 10.0f + (float)(*p - '0');
        } else if (*p == '.' && scale == 0) scale = 0.1f;
        else break;
    }
    while (*p == ' ') p++;
    *ok = digits > 0 && scale > 0 && p[0] == 'V' && p[1] == 0;
    return v;
}

/* the first ELM_TEXT_MAX - 1 characters of a text line (r->text is already zeroed) */
static void keep_text(elm_reply_t *r, const char *line)
{
    for (int i = 0; i < ELM_TEXT_MAX - 1 && line[i]; i++) r->text[i] = line[i];
}

static void classify_line(char *line, const char *sent, elm_reply_t *r, elm_kind_t *err, elm_kind_t *info)
{
    uint8_t bytes[48];                  /* a whole line[] of hex: longer than any frame we keep */

    if (sent && *sent && same_squeezed(line, sent)) { r->echo = true; return; }

    int n = hex_line(line, bytes, (int)sizeof bytes);
    if (n > 0) {
        const uint8_t *from;
        int dn;
        if (!strip_header(bytes, n, &from, &dn) || dn > ELM_FRAME_MAX) { r->bad_lines++; return; }
        if (r->frame_count < ELM_MAX_FRAMES) {
            elm_frame_t *f = &r->frame[r->frame_count++];
            f->len = (uint8_t)dn;
            memcpy(f->b, from, (size_t)dn);
        }
        return;
    }

    if (starts(line, "SEARCHING")) { r->searching = true; return; }
    if (starts(line, "BUS INIT")) {
        /* "BUS INIT: ...OK", "BUS INIT: OK", "BUS INIT: ...ERROR", "BUS INIT: ERROR" */
        if (has(line, "ERROR")) *err = ELM_R_BUS_INIT_ERROR;
        else if (has(line, "OK")) r->bus_init_ok = true;
        return;
    }
    if (line[0] == '?' && line[1] == 0)      { *err = ELM_R_UNKNOWN_CMD; return; }
    if (starts(line, "NO DATA"))             { *err = ELM_R_NO_DATA; return; }
    if (starts(line, "UNABLE TO CONNECT"))   { *err = ELM_R_UNABLE; return; }
    if (starts(line, "STOPPED"))             { *err = ELM_R_STOPPED; return; }
    if (has(line, "ERROR") || starts(line, "BUS BUSY") || starts(line, "BUFFER FULL") || starts(line, "ERR") ||
        starts(line, "ACT ALERT") || starts(line, "LV RESET") || starts(line, "LP ALERT")) {
        /* includes "41 0C 1A <DATA ERROR": the bytes before the marker cannot be trusted */
        if (*err == ELM_R_EMPTY) *err = ELM_R_BUS_ERROR;
        return;
    }
    if (strcmp(line, "OK") == 0) { if (*info == ELM_R_EMPTY) *info = ELM_R_OK; return; }

    if (has(line, "ELM327") || has(line, "ELM 327")) {
        *info = ELM_R_ID;
        keep_text(r, line);
        return;
    }
    bool vok;
    float v = parse_volts(line, &vok);
    if (vok) { r->volts = v; *info = ELM_R_VOLTS; return; }

    if (*info == ELM_R_EMPTY) {
        *info = ELM_R_TEXT;
        keep_text(r, line);
    }
}

void elm_parse_reply(const char *raw, size_t len, const char *sent, elm_reply_t *r)
{
    char line[96];
    size_t ln = 0;
    elm_kind_t err = ELM_R_EMPTY, info = ELM_R_EMPTY;

    memset(r, 0, sizeof *r);
    for (size_t i = 0; i <= len; i++) {
        char c = i < len ? raw[i] : '\r';
        if (c == 0 || c == '>') continue;                   /* the ELM327 is known to send stray NULs */
        if (c != '\r' && c != '\n') {
            if (ln == 0 && c == ' ') continue;              /* leading spaces */
            if (ln < sizeof line - 1) line[ln++] = up(c);
            continue;
        }
        while (ln && line[ln - 1] == ' ') ln--;             /* trailing spaces */
        if (ln) {
            line[ln] = 0;
            classify_line(line, sent, r, &err, &info);
        }
        ln = 0;
    }
    /* data wins; then the adapter's complaint; then whatever else it said */
    r->kind = r->frame_count ? ELM_R_DATA : err != ELM_R_EMPTY ? err : info;
}

bool elm_reply_find(const elm_reply_t *r, uint8_t mode, int pid, const uint8_t **data, uint8_t *n)
{
    if (r->kind != ELM_R_DATA) return false;
    for (int i = 0; i < r->frame_count; i++) {
        const elm_frame_t *f = &r->frame[i];
        uint8_t head = pid < 0 ? 1 : 2;
        if (f->len < head || f->b[0] != (uint8_t)(mode + 0x40)) continue;
        if (pid >= 0 && f->b[1] != (uint8_t)pid) continue;
        *data = f->b + head;
        *n = (uint8_t)(f->len - head);
        return true;
    }
    return false;
}

uint16_t elm_decode_pid(uint8_t pid, const uint8_t *d, uint8_t n, car_data_t *car)
{
    if (n < 1) return 0;
    switch (pid) {
        case 0x05: car->coolant_c = (float)d[0] - 40.0f; return CAR_F_COOLANT;
        case 0x06: car->stft_pct = ((float)d[0] - 128.0f) * 100.0f / 128.0f; return CAR_F_STFT;
        case 0x07: car->ltft_pct = ((float)d[0] - 128.0f) * 100.0f / 128.0f; return CAR_F_LTFT;
        case 0x0C:
            if (n < 2) return 0;
            car->rpm = (float)((unsigned)d[0] << 8 | d[1]) / 4.0f;
            return CAR_F_RPM;
        case 0x0D: car->speed_kmh = (float)d[0]; return CAR_F_SPEED;
        case 0x0F: car->iat_c = (float)d[0] - 40.0f; return CAR_F_IAT;
        case 0x11: car->throttle_pct = (float)d[0] * 100.0f / 255.0f; return CAR_F_THROTTLE;
        case 0x14: car->o2_v = (float)d[0] / 200.0f; return CAR_F_O2;
        default: return 0;
    }
}

uint16_t elm_supported_from_pid00(const uint8_t *d, uint8_t n)
{
    static const struct { uint8_t pid; uint16_t bit; } map[] = {
        { 0x05, CAR_F_COOLANT }, { 0x06, CAR_F_STFT }, { 0x07, CAR_F_LTFT }, { 0x0C, CAR_F_RPM },
        { 0x0D, CAR_F_SPEED }, { 0x0F, CAR_F_IAT }, { 0x11, CAR_F_THROTTLE }, { 0x14, CAR_F_O2 } };
    uint16_t out = 0;
    if (n < 4) return 0;
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++) {
        unsigned k = map[i].pid - 1u;                       /* PID 01 is the top bit of byte A */
        if (d[k / 8u] & (0x80u >> (k % 8u))) out |= map[i].bit;
    }
    return out;
}

int elm_decode_dtcs(const elm_reply_t *r, uint8_t mode, uint16_t *codes, int max)
{
    int n = 0;
    bool any = false;
    if (r->kind != ELM_R_DATA) return -1;
    for (int i = 0; i < r->frame_count; i++) {
        const elm_frame_t *f = &r->frame[i];
        if (f->len < 1 || f->b[0] != (uint8_t)(mode + 0x40)) continue;
        any = true;
        for (int k = 1; k + 1 < f->len; k += 2) {
            uint16_t code = (uint16_t)(f->b[k] << 8 | f->b[k + 1]);
            bool dup = code == 0;
            for (int j = 0; j < n && !dup; j++) dup = codes[j] == code;
            if (!dup && n < max) codes[n++] = code;
        }
    }
    return any ? n : -1;
}

const char *elm_kind_name(elm_kind_t k)
{
    static const char *const name[] = { "empty", "OK", "data", "id", "volts", "?", "NO DATA", "BUS INIT ERROR",
                                        "UNABLE TO CONNECT", "STOPPED", "bus error", "text" };
    return (unsigned)k < sizeof name / sizeof name[0] ? name[k] : "?";
}

const char *elm_fail_name(elm_fail_t f)
{
    static const char *const name[] = { "none", "adapter silent", "ECU never answered", "ECU stopped answering" };
    return (unsigned)f < sizeof name / sizeof name[0] ? name[f] : "?";
}

uint32_t elm_backoff_ms(unsigned attempt)
{
    static const uint16_t s[] = { 1000, 2000, 4000, 8000 };
    if (attempt < 1) attempt = 1;
    return attempt <= 4 ? s[attempt - 1] : 15000u;
}

/* ------------------------------------------------------------------ init and poll sequence */

/* what the outstanding request is for */
enum {
    Q_NONE = 0, Q_AT, Q_RESET, Q_CONNECT, Q_TIMING,
    Q_RPM, Q_SPEED, Q_COOLANT, Q_IAT, Q_THROTTLE, Q_STFT, Q_LTFT, Q_O2,
    Q_BATT, Q_STATUS, Q_STORED, Q_PENDING
};

static const struct { uint8_t pid; uint16_t bit; } s_pid_q[] = {
    [Q_RPM] = { 0x0C, CAR_F_RPM }, [Q_SPEED] = { 0x0D, CAR_F_SPEED }, [Q_COOLANT] = { 0x05, CAR_F_COOLANT },
    [Q_IAT] = { 0x0F, CAR_F_IAT }, [Q_THROTTLE] = { 0x11, CAR_F_THROTTLE }, [Q_STFT] = { 0x06, CAR_F_STFT },
    [Q_LTFT] = { 0x07, CAR_F_LTFT }, [Q_O2] = { 0x14, CAR_F_O2 } };

/* Keep the original RPM and speed cadence. Read throttle every pass,
 * coolant on the first pass and battery on the second. The 16-slot cycle
 * divides 2^32 exactly, including a retry across poll_n rollover.
 * Mode 03 and 07 may return multiple lines and must stay unsuffixed. */
static const uint8_t s_slot[] = {
    Q_RPM, Q_SPEED, Q_THROTTLE, Q_RPM, Q_COOLANT, Q_SPEED, Q_RPM, Q_NONE,
    Q_RPM, Q_SPEED, Q_THROTTLE, Q_RPM, Q_BATT,    Q_SPEED, Q_RPM, Q_NONE
};
#define SLOT_COUNT (sizeof s_slot / sizeof s_slot[0])
static const uint8_t s_rest[] = { Q_IAT, Q_STFT, Q_LTFT, Q_O2, Q_STATUS, Q_STORED, Q_PENDING };
#define REST_COUNT ((uint8_t)(sizeof s_rest / sizeof s_rest[0]))

static const char *const s_profile_ib[ELM_PROFILE_COUNT] = { "ATIB 96", "ATIB 96", "ATIB 10" };
static const char *const s_profile_sh[ELM_PROFILE_COUNT] = { "ATSH 8113F1", "ATSH 8213F1", "ATSH 8013F1" };

enum { STEP_ATZ = 0, STEP_ATE0, STEP_ATIB, STEP_ATIIA, STEP_ATSH, STEP_ATSP, STEP_ATSW, STEP_0100, STEP_COUNT };

static int field_index(uint16_t bit)
{
    int i = 0;
    while (bit > 1u) { bit >>= 1; i++; }
    return i;
}

static const char *send(elm_link_t *l, const char *cmd, uint8_t what, uint32_t timeout, uint32_t now)
{
    size_t n = strlen(cmd);
    if (n > ELM_CMD_MAX - 1) n = ELM_CMD_MAX - 1;
    memcpy(l->cmd, cmd, n);
    l->cmd[n] = 0;
    memcpy(l->tx, l->cmd, n);
    l->tx[n] = '\r';
    l->tx[n + 1] = 0;
    l->cur = what;
    l->awaiting = true;
    l->sent_ms = now;
    l->timeout_ms = timeout;
    l->rx_len = 0;
    return l->tx;
}

static void fail(elm_link_t *l, car_data_t *car, elm_fail_t why)
{
    l->state = ELM_LINK_FAILED;
    l->fail = why;
    l->awaiting = false;
    car->link_stage = CAR_LINK_DOWN;
}

void elm_link_start(elm_link_t *l, car_data_t *car, uint32_t now)
{
    memset(l, 0, sizeof *l);
    l->state = ELM_LINK_INIT;
    l->last_good_ms = now;
    car->link_stage = CAR_LINK_DOWN;
}

static const char *init_step(elm_link_t *l, uint32_t now)
{
    switch (l->step) {
        case STEP_ATZ:   return send(l, "ATZ", Q_RESET, ELM_TIMEOUT_RESET_MS, now);
        case STEP_ATE0:  return send(l, "ATE0", Q_AT, ELM_TIMEOUT_AT_MS, now);
        case STEP_ATIB:  return send(l, s_profile_ib[l->profile], Q_AT, ELM_TIMEOUT_AT_MS, now);
        case STEP_ATIIA: return send(l, "ATIIA 13", Q_AT, ELM_TIMEOUT_AT_MS, now);
        case STEP_ATSH:  return send(l, s_profile_sh[l->profile], Q_AT, ELM_TIMEOUT_AT_MS, now);
        case STEP_ATSP:  return send(l, "ATSP A4", Q_AT, ELM_TIMEOUT_AT_MS, now);
        case STEP_ATSW:  return send(l, "ATSW00", Q_AT, ELM_TIMEOUT_AT_MS, now);
        default:         return send(l, "0100", Q_CONNECT, ELM_TIMEOUT_CONNECT_MS, now);
    }
}

static const char *poll_step(elm_link_t *l, const car_data_t *car, uint32_t now)
{
    static const char hex[] = "0123456789ABCDEF";
    /* Leave 5-baud init alone. Tighten the adapter timeout to 128 ms only once
     * connected. If advertised data then fails, restore normal timing (200 ms)
     * and plain requests for the remainder of this connection. */
    static const char *const timing[] = { "ATAT2", "ATST20", "ATAT1", "ATST32" };
    if (l->timing_step < (l->plain_pid ? 4 : 2))
        return send(l, timing[l->timing_step++], Q_TIMING, ELM_TIMEOUT_AT_MS, now);
    for (unsigned tries = 0; tries < SLOT_COUNT; tries++) {
        uint8_t q = s_slot[l->poll_n++ % SLOT_COUNT];
        if (q == Q_NONE) {
            q = s_rest[l->rest_n];
            l->rest_n = (l->rest_n + 1u) % REST_COUNT;
        }
        switch (q) {
            case Q_BATT:    return send(l, "ATRV", q, ELM_TIMEOUT_AT_MS, now);
            case Q_STATUS:  return send(l, l->plain_pid ? "0101" : "01011", q, ELM_TIMEOUT_OBD_MS, now);
            case Q_STORED:  return send(l, "03", q, ELM_TIMEOUT_OBD_MS, now);
            case Q_PENDING: return send(l, "07", q, ELM_TIMEOUT_OBD_MS, now);
            default: {
                if (!(car->supported & s_pid_q[q].bit)) continue;      /* the ECU does not offer it */
                char c[6] = { '0', '1', hex[s_pid_q[q].pid >> 4], hex[s_pid_q[q].pid & 15], l->plain_pid ? 0 : '1', 0 };
                return send(l, c, q, ELM_TIMEOUT_OBD_MS, now);
            }
        }
    }
    return send(l, "ATRV", Q_BATT, ELM_TIMEOUT_AT_MS, now);
}

/* an ECU request got its answer */
static void ecu_good(elm_link_t *l, car_data_t *car, uint32_t now)
{
    l->good++;
    l->fail_streak = 0;
    l->last_good_ms = now;
    car->last_rx_ms = now;
    car->link_stage = CAR_LINK_ECU;
}

/* an ECU request went unanswered while polling */
static void ecu_bad(elm_link_t *l, car_data_t *car, uint16_t bit, uint32_t now)
{
    l->bad++;
    if (l->fail_streak < 255) l->fail_streak++;
    if (bit) {
        int i = field_index(bit);
        if (l->miss[i] < 255) l->miss[i]++;
        if (l->miss[i] >= ELM_FIELD_MISSES) car->valid &= (uint16_t)~bit;
    }
    if (l->fail_streak >= ELM_LOST_FAILS && (uint32_t)(now - l->last_good_ms) >= ELM_LOST_MS)
        fail(l, car, ELM_FAIL_ECU_LOST);
}

/* the first 0100 failed with this K-line setting: try the next, or give up */
static void next_profile(elm_link_t *l, car_data_t *car)
{
    if (l->profile + 1 < ELM_PROFILE_COUNT) {
        l->profile++;
        l->step = STEP_ATZ;
        car->link_stage = CAR_LINK_DOWN;
    } else {
        fail(l, car, ELM_FAIL_NO_ECU);
    }
}

static void handle_reply(elm_link_t *l, car_data_t *car, const elm_reply_t *r, uint32_t now)
{
    const uint8_t *d;
    uint8_t n;
    uint8_t q = l->cur;

    if (r->kind != ELM_R_DATA && r->kind != ELM_R_OK && r->kind != ELM_R_ID && r->kind != ELM_R_VOLTS)
        l->last_error = r->kind;

    if (!l->plain_pid && ((q == Q_STATUS && r->kind == ELM_R_UNKNOWN_CMD) || (q >= Q_RPM && q <= Q_O2)) &&
        (r->kind == ELM_R_UNKNOWN_CMD || r->kind == ELM_R_NO_DATA || r->kind == ELM_R_EMPTY)) {
        l->plain_pid = true;
        l->poll_n--;  /* retry this slot once without suffix before counting a miss */
        if (q == Q_STATUS) l->rest_n = (l->rest_n + REST_COUNT - 1u) % REST_COUNT;
        return;
    }

    switch (q) {
        case Q_TIMING:                      /* optional on clones */
            break;
        case Q_RESET:                       /* any prompt will do; keep the version if it gave one */
            if (r->kind == ELM_R_ID) memcpy(l->version, r->text, sizeof l->version);
            car->link_stage = CAR_LINK_ADAPTER;
            l->step++;
            break;

        case Q_AT:
            /* a fake "v1.5" answers "?" to the three commands the Toyota init needs */
            if (r->kind == ELM_R_UNKNOWN_CMD && (l->step == STEP_ATIB || l->step == STEP_ATIIA || l->step == STEP_ATSW))
                l->clone_suspect = true;
            l->step++;
            break;

        case Q_CONNECT:
            if (r->bus_init_ok && car->link_stage < CAR_LINK_BUS) car->link_stage = CAR_LINK_BUS;
            if (elm_reply_find(r, 0x01, 0x00, &d, &n) && n >= 4) {
                car->supported = (uint16_t)(elm_supported_from_pid00(d, n) | CAR_F_BATT);  /* ATRV: always there */
                car->valid = 0;
                memset(l->miss, 0, sizeof l->miss);
                l->state = ELM_LINK_POLL;
                ecu_good(l, car, now);
            } else {
                next_profile(l, car);
            }
            break;

        case Q_BATT:                        /* the adapter's own reading: says nothing about the ECU */
            if (r->kind == ELM_R_VOLTS) { car->batt_v = r->volts; car->valid |= CAR_F_BATT; l->miss[field_index(CAR_F_BATT)] = 0; }
            else {
                int i = field_index(CAR_F_BATT);
                if (l->miss[i] < 255) l->miss[i]++;
                if (l->miss[i] >= ELM_FIELD_MISSES) car->valid &= (uint16_t)~CAR_F_BATT;
            }
            break;

        case Q_STATUS:
            if (elm_reply_find(r, 0x01, 0x01, &d, &n) && n >= 1) { car->mil = (d[0] & 0x80) != 0; ecu_good(l, car, now); }
            else ecu_bad(l, car, 0, now);
            break;

        case Q_STORED:
        case Q_PENDING: {
            uint16_t codes[CAR_DTC_MAX];
            int k = elm_decode_dtcs(r, q == Q_STORED ? 0x03 : 0x07, codes, CAR_DTC_MAX);
            if (k < 0) {
                /* Not counted against the link: an ECU with nothing to report may stay silent here. */
                break;
            }
            if (q == Q_STORED) { memcpy(car->dtc, codes, sizeof codes[0] * (size_t)k); car->dtc_count = (uint8_t)k; }
            else               { memcpy(car->pending, codes, sizeof codes[0] * (size_t)k); car->pending_count = (uint8_t)k; }
            ecu_good(l, car, now);
            break;
        }

        default:
            if (q >= Q_RPM && q <= Q_O2) {
                uint16_t bit = s_pid_q[q].bit;
                if (elm_reply_find(r, 0x01, s_pid_q[q].pid, &d, &n) && elm_decode_pid(s_pid_q[q].pid, d, n, car) == bit) {
                    car->valid |= bit;
                    l->miss[field_index(bit)] = 0;
                    ecu_good(l, car, now);
                } else {
                    ecu_bad(l, car, bit, now);
                }
            }
            break;
    }
}

void elm_link_rx(elm_link_t *l, car_data_t *car, const char *bytes, size_t n, uint32_t now)
{
    for (size_t i = 0; i < n; i++) {
        char c = bytes[i];
        if (c != '>') {
            if (l->rx_len < ELM_RX_MAX) l->rx[l->rx_len++] = c;    /* over-long replies lose their tail */
            continue;
        }
        if (l->awaiting && (l->state == ELM_LINK_INIT || l->state == ELM_LINK_POLL)) {
            elm_reply_t r;
            elm_parse_reply(l->rx, l->rx_len, l->cmd, &r);
            l->awaiting = false;
            handle_reply(l, car, &r, now);
        }
        l->rx_len = 0;      /* a prompt nobody was waiting for (a late answer) is dropped */
    }
}

const char *elm_link_poll(elm_link_t *l, car_data_t *car, uint32_t now)
{
    if (l->state != ELM_LINK_INIT && l->state != ELM_LINK_POLL) return NULL;

    if (l->awaiting) {
        if ((uint32_t)(now - l->sent_ms) < l->timeout_ms) return NULL;
        /* no prompt in time */
        l->awaiting = false;
        l->last_error = ELM_R_EMPTY;
        if (l->cur == Q_CONNECT) {
            /* the adapter is still busy with the bus; a new ATZ interrupts it */
            next_profile(l, car);
        } else {
            fail(l, car, ELM_FAIL_ADAPTER_SILENT);
        }
        if (l->state == ELM_LINK_FAILED) return NULL;
    }

    return l->state == ELM_LINK_INIT ? init_step(l, now) : poll_step(l, car, now);
}
