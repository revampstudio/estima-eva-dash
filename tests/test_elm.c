/* test_elm.c - unit tests of the ELM327 reply parser and the init / poll sequence
 * (firmware/logic/elm327.c). No sockets, no ESP-IDF.  Run:  ./run-tests.sh
 *
 * Where the replies come from: nothing here was recorded from the owner's adapter or car; neither
 * has been connected yet. The strings follow the reply formats in the ELM327 data sheet (v1.4b /
 * v1.5 command set: "SEARCHING...", "BUS INIT: ...OK", "NO DATA", "?", "STOPPED", the '>' prompt)
 * and the ISO 14230 frame layout in docs/RESEARCH-2026-11-10.md. Replace or add to them with real
 * captures once the adapter has been on the car.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "elm327.h"

static int s_checks, s_fails, s_tests;
static const char *s_test = "";

#define CHECK(cond) do { \
        s_checks++; \
        if (!(cond)) { s_fails++; printf("  FAIL %s (%s:%d): %s\n", s_test, __FILE__, __LINE__, #cond); } \
    } while (0)
#define TEST(name) do { s_test = name; s_tests++; } while (0)
#define NEAR(a, b) (fabs((double)(a) - (double)(b)) < 0.01)

static elm_reply_t parse(const char *raw, const char *sent)
{
    elm_reply_t r;
    elm_parse_reply(raw, strlen(raw), sent, &r);
    return r;
}

/* ------------------------------------------------------------------ 1. the reply parser */

static void test_parser(void)
{
    elm_reply_t r;
    const uint8_t *d;
    uint8_t n;
    car_data_t car;
    memset(&car, 0, sizeof car);

    TEST("parser: a plain data reply, with and without spaces, either case");
    r = parse("41 0C 1A F8 \r\r", "010C");
    CHECK(r.kind == ELM_R_DATA && r.frame_count == 1 && r.frame[0].len == 4 && !r.echo);
    CHECK(elm_reply_find(&r, 0x01, 0x0C, &d, &n) && n == 2 && d[0] == 0x1A && d[1] == 0xF8);
    CHECK(!elm_reply_find(&r, 0x01, 0x05, &d, &n));
    r = parse("410C1AF8\r\r", "010C");
    CHECK(r.kind == ELM_R_DATA && elm_reply_find(&r, 0x01, 0x0C, &d, &n) && n == 2);
    r = parse("41 0c 1a f8\r\n\r\n", "010C");                        /* ATL1: CR LF line ends */
    CHECK(r.kind == ELM_R_DATA && elm_reply_find(&r, 0x01, 0x0C, &d, &n) && d[1] == 0xF8);

    TEST("parser: the command's echo is dropped (before ATE0 takes hold)");
    r = parse("010C\r41 0C 1A F8 \r\r", "010C");
    CHECK(r.kind == ELM_R_DATA && r.frame_count == 1 && r.echo);
    r = parse("ATE0\rOK\r\r", "ATE0");
    CHECK(r.kind == ELM_R_OK && r.echo);
    r = parse("AT IB 96\rOK\r\r", "ATIB 96");                        /* echo with different spacing */
    CHECK(r.kind == ELM_R_OK && r.echo);
    r = parse("0100\r41 00 BE 3E B8 11 \r\r", "0100");               /* the echo is hex too: it must not be a frame */
    CHECK(r.frame_count == 1 && r.frame[0].b[0] == 0x41);

    TEST("parser: headers on (ATH1): KWP header and checksum checked and removed");
    r = parse("84 F1 13 41 0C 1A F8 E7 \r\r", "010C");
    CHECK(r.kind == ELM_R_DATA && r.frame[0].len == 4 && r.bad_lines == 0);
    CHECK(elm_reply_find(&r, 0x01, 0x0C, &d, &n) && n == 2 && d[0] == 0x1A);
    r = parse("86 F1 13 41 00 BE 3E B8 11 90 \r\r", "0100");
    CHECK(elm_reply_find(&r, 0x01, 0x00, &d, &n) && n == 4 && d[0] == 0xBE && d[3] == 0x11);
    r = parse("80 F1 13 03 41 05 7B 48 \r\r", "0105");               /* length in its own byte */
    CHECK(elm_reply_find(&r, 0x01, 0x05, &d, &n) && n == 1 && d[0] == 0x7B);
    r = parse("84 F1 13 41 0C 1A F8 E6 \r\r", "010C");               /* wrong checksum */
    CHECK(r.kind == ELM_R_EMPTY && r.frame_count == 0 && r.bad_lines == 1);
    r = parse("84 F1 13 41 0C 1A \r\r", "010C");                     /* cut short */
    CHECK(r.frame_count == 0 && r.bad_lines == 1);

    TEST("parser: several lines: SEARCHING..., BUS INIT, more than one frame");
    r = parse("SEARCHING...\r41 00 BE 3E B8 11 \r\r", "0100");
    CHECK(r.kind == ELM_R_DATA && r.searching && r.frame_count == 1);
    r = parse("BUS INIT: ...OK\r41 00 BE 3E B8 11 \r\r", "0100");
    CHECK(r.kind == ELM_R_DATA && r.bus_init_ok && elm_reply_find(&r, 0x01, 0x00, &d, &n));
    r = parse("BUS INIT: OK\r41 00 BE 3E B8 11 \r\r", "0100");
    CHECK(r.kind == ELM_R_DATA && r.bus_init_ok);
    r = parse("0100\rSEARCHING...\rBUS INIT: ...OK\r86 F1 13 41 00 BE 3E B8 11 90 \r\r", "0100");
    CHECK(r.kind == ELM_R_DATA && r.echo && r.searching && r.bus_init_ok && r.frame_count == 1 && r.frame[0].len == 6);
    r = parse("41 0C 1A F8 \r41 0C 1B 00 \r\r", "010C");             /* two answers: the first is used */
    CHECK(r.frame_count == 2 && elm_reply_find(&r, 0x01, 0x0C, &d, &n) && d[1] == 0xF8);

    TEST("parser: the adapter's complaints");
    r = parse("NO DATA\r\r", "010C");                    CHECK(r.kind == ELM_R_NO_DATA);
    r = parse("?\r\r", "ATIB 96");                       CHECK(r.kind == ELM_R_UNKNOWN_CMD);
    r = parse("BUS INIT: ...ERROR\r\r", "0100");         CHECK(r.kind == ELM_R_BUS_INIT_ERROR && !r.bus_init_ok);
    r = parse("BUS INIT: ERROR\r\r", "0100");            CHECK(r.kind == ELM_R_BUS_INIT_ERROR);
    r = parse("SEARCHING...\rUNABLE TO CONNECT\r\r", "0100"); CHECK(r.kind == ELM_R_UNABLE && r.searching);
    r = parse("STOPPED\r\r", "010C");                    CHECK(r.kind == ELM_R_STOPPED);
    r = parse("BUS ERROR\r\r", "010C");                  CHECK(r.kind == ELM_R_BUS_ERROR);
    r = parse("BUS BUSY\r\r", "010C");                   CHECK(r.kind == ELM_R_BUS_ERROR);
    r = parse("FB ERROR\r\r", "010C");                   CHECK(r.kind == ELM_R_BUS_ERROR);
    r = parse("BUFFER FULL\r\r", "03");                  CHECK(r.kind == ELM_R_BUS_ERROR);
    r = parse("41 0C 1A <DATA ERROR\r\r", "010C");       CHECK(r.kind == ELM_R_BUS_ERROR && r.frame_count == 0);
    r = parse("DATA ERROR\r\r", "010C");                 CHECK(r.kind == ELM_R_BUS_ERROR);
    r = parse("ERR94\r\r", "010C");                      CHECK(r.kind == ELM_R_BUS_ERROR);
    r = parse("NO DATA\r\r", "010C");
    CHECK(!elm_reply_find(&r, 0x01, 0x0C, &d, &n));
    r = parse("7F 01 12 \r\r", "0114");                  /* the ECU refuses the request: not an answer to it */
    CHECK(r.kind == ELM_R_DATA && !elm_reply_find(&r, 0x01, 0x14, &d, &n));

    TEST("parser: OK, version, battery voltage, empty, junk");
    r = parse("OK\r\r", "ATSP A4");                      CHECK(r.kind == ELM_R_OK);
    r = parse("\r\rELM327 v1.5\r\r", "ATZ");             CHECK(r.kind == ELM_R_ID && strcmp(r.text, "ELM327 V1.5") == 0);
    r = parse("ATZ\r\r\rELM327 v1.5\r\r", "ATZ");        CHECK(r.kind == ELM_R_ID && r.echo);
    r = parse("12.6V\r\r", "ATRV");                      CHECK(r.kind == ELM_R_VOLTS && NEAR(r.volts, 12.6));
    r = parse("9.8V\r\r", "ATRV");                       CHECK(r.kind == ELM_R_VOLTS && NEAR(r.volts, 9.8));
    r = parse("14.25 V\r\r", "ATRV");                    CHECK(r.kind == ELM_R_VOLTS && NEAR(r.volts, 14.25));
    r = parse("", "010C");                               CHECK(r.kind == ELM_R_EMPTY);
    r = parse("\r\r\r", "010C");                         CHECK(r.kind == ELM_R_EMPTY);
    r = parse("HELLO THERE\r", "010C");                  CHECK(r.kind == ELM_R_TEXT);
    r = parse("41 0C 1\r", "010C");                      CHECK(r.kind != ELM_R_DATA);           /* odd digit count */
    {
        const char nul[] = "\0" "41 05 7B \r\0\r";                   /* stray NUL bytes, as real ELM327s send */
        elm_parse_reply(nul, sizeof nul - 1, "0105", &r);
        CHECK(r.kind == ELM_R_DATA && elm_reply_find(&r, 0x01, 0x05, &d, &n) && d[0] == 0x7B);
    }
    r = parse("41 0C 1A F8 41 0C 1A F8 41 0C 1A F8 41 0C 1A F8 41 0C 1A F8 \r", "010C");   /* absurdly long line */
    CHECK(r.frame_count == 0 && r.bad_lines == 1);

    TEST("decoder: every value the dashboard uses");
    r = parse("41 0C 1A F8 \r", "010C"); elm_reply_find(&r, 1, 0x0C, &d, &n);
    CHECK(elm_decode_pid(0x0C, d, n, &car) == CAR_F_RPM && NEAR(car.rpm, 1726.0));
    r = parse("41 0C 5D C0 \r", "010C"); elm_reply_find(&r, 1, 0x0C, &d, &n);
    elm_decode_pid(0x0C, d, n, &car); CHECK(NEAR(car.rpm, 6000.0));
    r = parse("41 0D 40 \r", "010D"); elm_reply_find(&r, 1, 0x0D, &d, &n);
    CHECK(elm_decode_pid(0x0D, d, n, &car) == CAR_F_SPEED && NEAR(car.speed_kmh, 64));
    r = parse("41 05 7B \r", "0105"); elm_reply_find(&r, 1, 0x05, &d, &n);
    CHECK(elm_decode_pid(0x05, d, n, &car) == CAR_F_COOLANT && NEAR(car.coolant_c, 83));
    r = parse("41 05 00 \r", "0105"); elm_reply_find(&r, 1, 0x05, &d, &n);
    elm_decode_pid(0x05, d, n, &car); CHECK(NEAR(car.coolant_c, -40));       /* open circuit: warn.c rejects it */
    r = parse("41 0F 4A \r", "010F"); elm_reply_find(&r, 1, 0x0F, &d, &n);
    CHECK(elm_decode_pid(0x0F, d, n, &car) == CAR_F_IAT && NEAR(car.iat_c, 34));
    r = parse("41 11 2E \r", "0111"); elm_reply_find(&r, 1, 0x11, &d, &n);
    CHECK(elm_decode_pid(0x11, d, n, &car) == CAR_F_THROTTLE && NEAR(car.throttle_pct, 18.04));
    r = parse("41 06 83 \r", "0106"); elm_reply_find(&r, 1, 0x06, &d, &n);
    CHECK(elm_decode_pid(0x06, d, n, &car) == CAR_F_STFT && NEAR(car.stft_pct, 2.34));
    r = parse("41 07 7C \r", "0107"); elm_reply_find(&r, 1, 0x07, &d, &n);
    CHECK(elm_decode_pid(0x07, d, n, &car) == CAR_F_LTFT && NEAR(car.ltft_pct, -3.125));
    r = parse("41 14 5A FF \r", "0114"); elm_reply_find(&r, 1, 0x14, &d, &n);
    CHECK(elm_decode_pid(0x14, d, n, &car) == CAR_F_O2 && NEAR(car.o2_v, 0.45));
    r = parse("41 0C 1A \r", "010C"); elm_reply_find(&r, 1, 0x0C, &d, &n);
    CHECK(elm_decode_pid(0x0C, d, n, &car) == 0);                            /* one byte short */
    CHECK(elm_decode_pid(0x2F, d, n, &car) == 0);                            /* a PID we do not use */

    TEST("decoder: PID 00 bitmap to the values the ECU offers");
    r = parse("41 00 BE 3E B8 11 \r", "0100"); elm_reply_find(&r, 1, 0x00, &d, &n);
    CHECK(elm_supported_from_pid00(d, n) == (CAR_F_ALL & ~CAR_F_BATT));
    r = parse("41 00 08 18 00 00 \r", "0100"); elm_reply_find(&r, 1, 0x00, &d, &n);
    CHECK(elm_supported_from_pid00(d, n) == (CAR_F_COOLANT | CAR_F_RPM | CAR_F_SPEED));
    r = parse("41 00 08 18 \r", "0100"); elm_reply_find(&r, 1, 0x00, &d, &n);
    CHECK(elm_supported_from_pid00(d, n) == 0);

    TEST("decoder: fault codes, over several lines, padding and repeats dropped");
    uint16_t codes[CAR_DTC_MAX];
    r = parse("43 01 55 01 71 00 00 \r\r", "03");
    CHECK(elm_decode_dtcs(&r, 0x03, codes, CAR_DTC_MAX) == 2 && codes[0] == 0x0155 && codes[1] == 0x0171);
    r = parse("43 01 55 01 71 03 02 \r43 04 20 01 55 00 00 \r\r", "03");
    CHECK(elm_decode_dtcs(&r, 0x03, codes, CAR_DTC_MAX) == 4 && codes[2] == 0x0302 && codes[3] == 0x0420);
    r = parse("87 F1 13 43 01 55 00 00 00 00 24 \r\r", "03");        /* header on */
    CHECK(elm_decode_dtcs(&r, 0x03, codes, CAR_DTC_MAX) == 1 && codes[0] == 0x0155);
    r = parse("43 00 00 00 00 00 00 \r\r", "03");
    CHECK(elm_decode_dtcs(&r, 0x03, codes, CAR_DTC_MAX) == 0);
    r = parse("47 04 20 00 00 00 00 \r\r", "07");
    CHECK(elm_decode_dtcs(&r, 0x07, codes, CAR_DTC_MAX) == 1 && codes[0] == 0x0420);
    CHECK(elm_decode_dtcs(&r, 0x03, codes, CAR_DTC_MAX) == -1);              /* an answer to another mode */
    r = parse("NO DATA\r\r", "03");
    CHECK(elm_decode_dtcs(&r, 0x03, codes, CAR_DTC_MAX) == -1);
    r = parse("43 01 01 01 02 01 03 \r43 01 04 01 05 01 06 \r43 01 07 01 08 01 09 \r\r", "03");
    CHECK(elm_decode_dtcs(&r, 0x03, codes, CAR_DTC_MAX) == CAR_DTC_MAX);     /* more codes than there is room for */
}

/* ------------------------------------------------------------------ 2. a made-up adapter and car
 * It answers the way the data sheet says an ELM327 v1.5 does. `s_car` decides how the ECU behaves. */

static struct {
    int  ok_header;             /* 0x81 / 0x82 / 0x80: the ATSH that this ECU answers; 0 = never      */
    int  ok_ib;                 /* 96 or 10: the ATIB the ECU needs; 0 = any                          */
    bool clone;                 /* a fake v1.5: "?" to ATIB, ATIIA, ATSW                              */
    bool echo;                  /* echo is on until ATE0                                              */
    bool headers;               /* answer with KWP headers (as if ATH1 had been left on)              */
    bool ecu_dead;              /* ignition off: every request gets NO DATA                           */
    bool adapter_dead;          /* nothing comes back at all                                          */
    bool reject_suffix;
    bool no_rpm_reply;          /* the ECU ignores 010C only                                          */
    bool lf;                    /* CR LF line ends                                                    */
    int  hdr, ib;               /* what the adapter has been told                                     */
    bool bus_up;
} s_car;

#define CMDLOG 512
static char s_cmds[CMDLOG][ELM_CMD_MAX];
static int s_ncmd;

static int count_cmd(const char *c)
{
    int n = 0;
    for (int i = 0; i < s_ncmd; i++) if (strcmp(s_cmds[i], c) == 0) n++;
    return n;
}

static int first_cmd(const char *c)
{
    for (int i = 0; i < s_ncmd; i++) if (strcmp(s_cmds[i], c) == 0) return i;
    return -1;
}

/* a data line, with the KWP header and checksum if the fake adapter has headers on */
static void data_line(char *out, const char *hex)
{
    if (!s_car.headers) { sprintf(out, "%s \r", hex); return; }
    unsigned b[16], n = 0, v;
    int used;
    for (const char *p = hex; sscanf(p, "%2x%n", &v, &used) == 1; p += used) { b[n++] = v; while (p[used] == ' ') used++; }
    unsigned sum = (0x80u + n) + 0xF1u + 0x13u;
    char *o = out + sprintf(out, "%02X F1 13 ", 0x80u + n);
    for (unsigned i = 0; i < n; i++) { sum += b[i]; o += sprintf(o, "%02X ", b[i]); }
    sprintf(o, "%02X \r", sum & 0xFFu);
}

static const char *adapter(const char *cmd)
{
    static char out[256];
    char body[200] = "";
    char line[80];
    if (s_car.adapter_dead) return NULL;

    char pid[5];
    if (!strncmp(cmd, "01", 2) && strlen(cmd) == 5 && cmd[4] == '1') {
        if (s_car.reject_suffix) return "?\r>";
        memcpy(pid, cmd, 4); pid[4] = 0;
        cmd = pid;
    }
    if (!strncmp(cmd, "ATAT", 4) || !strncmp(cmd, "ATST", 4)) return "OK\r>";
    if (strcmp(cmd, "ATZ") == 0) {
        s_car.echo = true; s_car.hdr = 0; s_car.ib = 10; s_car.bus_up = false;
        strcpy(body, "\r\rELM327 v1.5\r");
    } else if (strcmp(cmd, "ATE0") == 0) {
        strcpy(body, "OK\r");
        snprintf(out, sizeof out, "ATE0\r%s\r>", body);          /* this one is still echoed */
        s_car.echo = false;
        return out;
    } else if (strncmp(cmd, "ATIB", 4) == 0) {
        if (s_car.clone) strcpy(body, "?\r"); else { sscanf(cmd + 4, "%d", &s_car.ib); strcpy(body, "OK\r"); }
    } else if (strncmp(cmd, "ATIIA", 5) == 0 || strncmp(cmd, "ATSW", 4) == 0) {
        strcpy(body, s_car.clone ? "?\r" : "OK\r");
    } else if (strncmp(cmd, "ATSH", 4) == 0) {
        unsigned h = 0; sscanf(cmd + 4, "%2x", &h); s_car.hdr = (int)h; strcpy(body, "OK\r");
    } else if (strncmp(cmd, "ATSP", 4) == 0) {
        strcpy(body, "OK\r");
    } else if (strcmp(cmd, "ATRV") == 0) {
        strcpy(body, "14.1V\r");
    } else if (cmd[0] == 'A') {
        strcpy(body, "?\r");
    } else {
        /* a request for the car */
        bool can_talk = !s_car.clone && !s_car.ecu_dead && s_car.ok_header && s_car.hdr == s_car.ok_header &&
                        (!s_car.ok_ib || s_car.ib == s_car.ok_ib);
        if (!s_car.bus_up) {
            if (!can_talk) strcpy(body, s_car.clone ? "SEARCHING...\rUNABLE TO CONNECT\r" : "BUS INIT: ...ERROR\r");
            else { s_car.bus_up = true; strcpy(body, "BUS INIT: ...OK\r"); }
        } else if (!can_talk) {
            s_car.bus_up = false;
            strcpy(body, "NO DATA\r");
        }
        if (s_car.bus_up) {
            const char *hex = NULL;
            if      (strcmp(cmd, "0100") == 0) hex = "41 00 BE 3E B8 11";
            else if (strcmp(cmd, "010C") == 0) hex = s_car.no_rpm_reply ? NULL : "41 0C 21 98";      /* 2150 r/min */
            else if (strcmp(cmd, "010D") == 0) hex = "41 0D 40";                                     /* 64 km/h    */
            else if (strcmp(cmd, "0105") == 0) hex = "41 05 84";                                     /* 92 C       */
            else if (strcmp(cmd, "010F") == 0) hex = "41 0F 4A";
            else if (strcmp(cmd, "0111") == 0) hex = "41 11 2E";
            else if (strcmp(cmd, "0106") == 0) hex = "41 06 83";
            else if (strcmp(cmd, "0107") == 0) hex = "41 07 84";
            else if (strcmp(cmd, "0114") == 0) hex = "41 14 24 FF";
            else if (strcmp(cmd, "0101") == 0) hex = "41 01 81 07 65 04";                            /* MIL on, 1 code */
            else if (strcmp(cmd, "03") == 0)   hex = "43 01 55 00 00 00 00";
            else if (strcmp(cmd, "07") == 0)   hex = "47 04 20 00 00 00 00";
            if (hex) { data_line(line, hex); strcat(body, line); }
            else strcat(body, "NO DATA\r");
        }
    }
    snprintf(out, sizeof out, "%s%s%s\r>", s_car.echo ? cmd : "", s_car.echo ? "\r" : "", body);
    if (s_car.lf) {                                             /* ATL1 style: every CR becomes CR LF */
        static char lf[512];
        char *o = lf;
        for (const char *p = out; *p; p++) { *o++ = *p; if (*p == '\r') *o++ = '\n'; }
        *o = 0;
        return lf;
    }
    return out;
}

/* Run the link against the made-up adapter for `ms`. Each answer arrives `latency` ms after its
 * command, `chunk` bytes at a time (0 = all at once). */
static void run(elm_link_t *l, car_data_t *car, uint32_t *now, uint32_t ms, uint32_t latency, size_t chunk)
{
    uint32_t end = *now + ms;
    while (*now < end) {
        const char *tx = elm_link_poll(l, car, *now);
        if (!tx) { *now += 10; continue; }
        char cmd[ELM_CMD_MAX + 2];
        strcpy(cmd, tx);
        size_t n = strlen(cmd);
        s_checks++;
        if (n == 0 || cmd[n - 1] != '\r') { s_fails++; printf("  FAIL %s: command not ended with CR\n", s_test); }
        else cmd[n - 1] = 0;
        if (s_ncmd < CMDLOG) strcpy(s_cmds[s_ncmd++], cmd);
        const char *ans = adapter(cmd);
        *now += latency;
        if (!ans) continue;
        size_t len = strlen(ans);
        if (!chunk) elm_link_rx(l, car, ans, len, *now);
        else for (size_t i = 0; i < len; i += chunk) elm_link_rx(l, car, ans + i, len - i < chunk ? len - i : chunk, *now);
    }
}

static void fresh(elm_link_t *l, car_data_t *car, uint32_t *now)
{
    memset(&s_car, 0, sizeof s_car);
    s_car.ok_header = 0x81;
    s_car.ok_ib = 96;
    s_car.echo = true;
    s_ncmd = 0;
    memset(car, 0, sizeof *car);
    *now = 1000;
    elm_link_start(l, car, *now);
}

static void test_link(void)
{
    static elm_link_t l;
    static car_data_t car;
    uint32_t now;

    TEST("link: the init script, in order, then polling");
    fresh(&l, &car, &now);
    CHECK(elm_link_state(&l) == ELM_LINK_INIT && car.link_stage == CAR_LINK_DOWN);
    run(&l, &car, &now, 1000, 100, 0);
    static const char *const want[] = { "ATZ", "ATE0", "ATIB 96", "ATIIA 13", "ATSH 8113F1", "ATSP A4", "ATSW00", "0100" };
    for (int i = 0; i < 8; i++) CHECK(i < s_ncmd && strcmp(s_cmds[i], want[i]) == 0);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL && l.profile == 0 && !l.clone_suspect);
    CHECK(car.link_stage == CAR_LINK_ECU && car.supported == CAR_F_ALL);
    CHECK(strcmp(l.version, "ELM327 V1.5") == 0);
    run(&l, &car, &now, 8000, 100, 0);
    CHECK(car.valid == CAR_F_ALL);
    CHECK(NEAR(car.rpm, 2150) && NEAR(car.speed_kmh, 64) && NEAR(car.coolant_c, 92) && NEAR(car.batt_v, 14.1));
    CHECK(NEAR(car.iat_c, 34) && NEAR(car.throttle_pct, 18.04) && NEAR(car.o2_v, 0.18));
    CHECK(car.mil && car.dtc_count == 1 && car.dtc[0] == 0x0155 && car.pending_count == 1 && car.pending[0] == 0x0420);
    CHECK(now - car.last_rx_ms <= 300);
    CHECK(count_cmd("ATZ") == 1);                                            /* no re-init while all is well */

    TEST("link: RPM and speed keep their cadence, throttle every pass, coolant and battery alternate");
    int rpm = count_cmd("010C1"), spd = count_cmd("010D1"), cool = count_cmd("01051"), batt = count_cmd("ATRV");
    CHECK(!strcmp(s_cmds[8], "ATAT2") && !strcmp(s_cmds[9], "ATST20"));
    CHECK(rpm == 30 && spd == 20 && count_cmd("01111") == 10 && cool == 5 && batt == 5);
    CHECK(count_cmd("01111") >= 1 && count_cmd("010F1") >= 1 && count_cmd("01061") >= 1 && count_cmd("01071") >= 1);
    CHECK(count_cmd("01141") >= 1 && count_cmd("01011") >= 1 && count_cmd("03") >= 1 && count_cmd("07") >= 1);

    CHECK(first_cmd("01051") == 14 && first_cmd("ATRV") == 22);
    TEST("link: slot and slow rotation rollover");
    l.poll_n = UINT32_MAX;
    l.rest_n = 6;
    s_ncmd = 0;
    run(&l, &car, &now, 900, 100, 0);
    CHECK(s_ncmd == 9 && !strcmp(s_cmds[0], "07") && !strcmp(s_cmds[1], "010C1"));
    CHECK(!strcmp(s_cmds[5], "01051") && !strcmp(s_cmds[8], "010F1"));

    TEST("link: suffix rejection retries only once and restores plain commands");
    fresh(&l, &car, &now);
    s_car.reject_suffix = true;
    run(&l, &car, &now, 9000, 100, 0);
    CHECK(count_cmd("010C1") == 1 && count_cmd("010C") >= 20 && l.bad == 0);
    CHECK(count_cmd("ATAT1") == 1 && count_cmd("ATST32") == 1 && car.valid == CAR_F_ALL);
    CHECK(count_cmd("0101") == 1 && count_cmd("03") == 1 && count_cmd("07") == 1);

    TEST("link: the same with the answers arriving one byte at a time, CR LF, headers on");
    fresh(&l, &car, &now);
    s_car.headers = true; s_car.lf = true;
    run(&l, &car, &now, 9000, 100, 1);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL && car.valid == CAR_F_ALL && NEAR(car.rpm, 2150) && car.dtc_count == 1);

    TEST("link: first fallback, ATSH 8213F1");
    fresh(&l, &car, &now);
    s_car.ok_header = 0x82;
    run(&l, &car, &now, 3000, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL && l.profile == 1 && car.link_stage == CAR_LINK_ECU);
    CHECK(count_cmd("ATSH 8113F1") == 1 && count_cmd("ATSH 8213F1") == 1 && count_cmd("ATSH 8013F1") == 0);
    CHECK(count_cmd("ATZ") == 2 && count_cmd("0100") == 2);

    TEST("link: second fallback, ATIB 10 with ATSH 8013F1");
    fresh(&l, &car, &now);
    s_car.ok_header = 0x80; s_car.ok_ib = 10;
    run(&l, &car, &now, 4000, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL && l.profile == 2);
    CHECK(count_cmd("ATIB 96") == 2 && count_cmd("ATIB 10") == 1 && count_cmd("ATSH 8013F1") == 1 && count_cmd("0100") == 3);
    CHECK(first_cmd("ATIB 10") < first_cmd("ATSH 8013F1"));

    TEST("link: no ECU with any setting: gives up, to be started again");
    fresh(&l, &car, &now);
    s_car.ok_header = 0;
    run(&l, &car, &now, 5000, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_FAILED && l.fail == ELM_FAIL_NO_ECU && l.last_error == ELM_R_BUS_INIT_ERROR);
    CHECK(car.link_stage == CAR_LINK_DOWN && count_cmd("0100") == 3);
    CHECK(elm_link_poll(&l, &car, now) == NULL);
    s_car.ok_header = 0x81;                                                  /* ignition on; the platform reconnects */
    elm_link_start(&l, &car, now);
    run(&l, &car, &now, 2000, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL && car.link_stage == CAR_LINK_ECU);

    TEST("link: a fake v1.5 (\"?\" to ATIB, ATIIA, ATSW) is noticed");
    fresh(&l, &car, &now);
    s_car.clone = true;
    run(&l, &car, &now, 5000, 100, 0);
    CHECK(l.clone_suspect && elm_link_state(&l) == ELM_LINK_FAILED && l.fail == ELM_FAIL_NO_ECU);
    CHECK(l.last_error == ELM_R_UNABLE);

    TEST("link: the adapter never answers ATZ");
    fresh(&l, &car, &now);
    s_car.adapter_dead = true;
    run(&l, &car, &now, ELM_TIMEOUT_RESET_MS - 200, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_INIT && car.link_stage == CAR_LINK_DOWN);
    run(&l, &car, &now, 400, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_FAILED && l.fail == ELM_FAIL_ADAPTER_SILENT && s_ncmd == 1);

    TEST("link: the first 0100 is given time for the 5-baud init");
    fresh(&l, &car, &now);
    run(&l, &car, &now, 9000, 1200, 0);                                      /* every answer takes 1.2 s */
    CHECK(elm_link_state(&l) == ELM_LINK_INIT || elm_link_state(&l) == ELM_LINK_POLL);
    run(&l, &car, &now, 3000, 1200, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL && l.profile == 0);

    TEST("link: the adapter goes silent while polling: failed at the request's timeout");
    fresh(&l, &car, &now);
    run(&l, &car, &now, 3000, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL);
    s_car.adapter_dead = true;
    uint32_t t0 = now;
    while (elm_link_state(&l) == ELM_LINK_POLL && now - t0 < 20000) run(&l, &car, &now, 100, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_FAILED && l.fail == ELM_FAIL_ADAPTER_SILENT);
    CHECK(now - t0 <= ELM_TIMEOUT_OBD_MS + 300 && car.link_stage == CAR_LINK_DOWN);
    CHECK(now - car.last_rx_ms >= 2500);                                     /* warn.c has shown LINK LOST by itself */

    TEST("link: the ECU stops answering (ignition off): lost after 3 s and 3 misses, values kept");
    fresh(&l, &car, &now);
    run(&l, &car, &now, 3000, 100, 0);
    s_car.ecu_dead = true;
    t0 = now;
    run(&l, &car, &now, 2500, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL);                              /* not before 3 s */
    while (elm_link_state(&l) == ELM_LINK_POLL && now - t0 < 20000) run(&l, &car, &now, 100, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_FAILED && l.fail == ELM_FAIL_ECU_LOST && now - t0 < 4000);
    CHECK(car.link_stage == CAR_LINK_DOWN && NEAR(car.rpm, 2150) && (car.valid & CAR_F_BATT));
    /* the platform backs off and starts again; the car is still off, then comes back */
    elm_link_start(&l, &car, now);
    run(&l, &car, &now, 5000, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_FAILED && l.fail == ELM_FAIL_NO_ECU);
    s_car.ecu_dead = false;
    int z = count_cmd("ATZ");
    elm_link_start(&l, &car, now);
    run(&l, &car, &now, 3000, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL && car.link_stage == CAR_LINK_ECU && count_cmd("ATZ") == z + 1);
    CHECK(now - car.last_rx_ms <= 300);

    TEST("link: one value the ECU stops giving is marked missing, the link stays up");
    fresh(&l, &car, &now);
    run(&l, &car, &now, 3000, 100, 0);
    CHECK(car.valid & CAR_F_RPM);
    s_car.no_rpm_reply = true;
    run(&l, &car, &now, 250, 100, 0);
    run(&l, &car, &now, 6000, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL && !(car.valid & CAR_F_RPM) && (car.valid & CAR_F_COOLANT));
    CHECK(now - car.last_rx_ms <= 400);
    s_car.no_rpm_reply = false;
    run(&l, &car, &now, 1000, 100, 0);
    CHECK(car.valid & CAR_F_RPM);

    TEST("link: one NO DATA does not blank a value");
    fresh(&l, &car, &now);
    run(&l, &car, &now, 3000, 100, 0);
    {
        /* answer the next 010C with NO DATA by hand */
        const char *tx;
        do {
            tx = elm_link_poll(&l, &car, now);
            if (tx && strcmp(tx, "010C1\r") != 0) { const char *a = adapter(l.cmd); elm_link_rx(&l, &car, a, strlen(a), now); tx = NULL; }
            now += 10;
        } while (!tx);
        elm_link_rx(&l, &car, "NO DATA\r\r>", 10, now);
        CHECK(l.plain_pid && l.bad == 0);
        run(&l, &car, &now, 200, 100, 0);
        CHECK(!strcmp(elm_link_poll(&l, &car, now), "010C\r"));
        elm_link_rx(&l, &car, "NO DATA\r\r>", 10, now);
        CHECK((car.valid & CAR_F_RPM) && elm_link_state(&l) == ELM_LINK_POLL && l.bad == 1);
    }

    TEST("link: a late answer to a timed-out request is not taken for the next one");
    fresh(&l, &car, &now);
    run(&l, &car, &now, 3000, 100, 0);
    {
        const char *tx;
        do {                                                                 /* run on until 0105 goes out */
            tx = elm_link_poll(&l, &car, now);
            if (tx && strcmp(tx, "01051\r") != 0) { const char *a = adapter(l.cmd); elm_link_rx(&l, &car, a, strlen(a), now); tx = NULL; }
            now += 10;
        } while (!tx);
        float before = car.coolant_c;
        elm_link_rx(&l, &car, "41 0C 5D C0 \r\r>", 15, now);                 /* an RPM answer turns up instead */
        CHECK(NEAR(car.coolant_c, before) && NEAR(car.rpm, 2150));
        elm_link_rx(&l, &car, "41 05 7B \r\r>", 12, now);                    /* nobody is waiting for this now */
        CHECK(NEAR(car.coolant_c, before));
    }

    TEST("link: an ECU that offers only some values is asked only for those");
    fresh(&l, &car, &now);
    run(&l, &car, &now, 900, 100, 0);
    CHECK(elm_link_state(&l) == ELM_LINK_POLL);
    car.supported = CAR_F_RPM | CAR_F_COOLANT | CAR_F_BATT;                  /* as if PID 00 had said so */
    s_ncmd = 0;
    run(&l, &car, &now, 6000, 100, 0);
    CHECK(count_cmd("010C1") > 10 && count_cmd("01051") > 3 && count_cmd("ATRV") > 3);
    CHECK(count_cmd("010D1") == 0 && count_cmd("01111") == 0 && count_cmd("01141") == 0 && count_cmd("010F1") == 0);

    TEST("link: an over-long answer does not overrun the buffer");
    fresh(&l, &car, &now);
    run(&l, &car, &now, 3000, 100, 0);
    {
        char junk[64];
        memset(junk, 'F', sizeof junk);
        for (int i = 0; i < 20; i++) elm_link_rx(&l, &car, junk, sizeof junk, now);
        elm_link_rx(&l, &car, "\r>", 2, now);
        CHECK(l.rx_len == 0 && elm_link_state(&l) == ELM_LINK_POLL);
    }

    TEST("reconnect back-off: 1, 2, 4, 8, then 15 s");
    CHECK(elm_backoff_ms(1) == 1000 && elm_backoff_ms(2) == 2000 && elm_backoff_ms(3) == 4000 && elm_backoff_ms(4) == 8000);
    CHECK(elm_backoff_ms(5) == 15000 && elm_backoff_ms(200) == 15000 && elm_backoff_ms(0) == 1000);
}

int main(void)
{
    test_parser();
    test_link();
    printf("%d tests, %d checks, %d failed\n", s_tests, s_checks, s_fails);
    return s_fails ? 1 : 0;
}
