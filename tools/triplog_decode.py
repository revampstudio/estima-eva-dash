#!/usr/bin/env python3
"""Decode a trip-log dump from the dashboard into one CSV per drive plus a summary.

    python3 tools/triplog_decode.py triplog.bin [outdir]

triplog.bin is the raw "triplog" partition read off the board (see FLASHING.md). For every
session (one per power-on) it writes outdir/session-N.csv, one row per second, and
outdir/session-N-summary.txt, and prints the summaries. outdir defaults to triplog-out.
Python 3, standard library only. The format is described in firmware/logic/triplog.h.
"""
import os
import struct
import sys

SECTOR, HEADER, VERSION, FRAME_MAX = 4096, 16, 1, 250
NFIELDS = 11
# warn_state_t, in order (firmware/logic/warn.h and the table in warn_config.h). run-tests.sh
# checks this list against the firmware.
STATES = ["BOOT", "NORMAL", "LINK_LOST", "COOLANT_ALARM", "OVER_VOLTAGE", "OVER_REV", "MISFIRE",
          "COOLANT_CAUTION", "CHARGING_FAULT", "LOW_BATTERY", "COLD_OVER_REV", "TPS_FAULT",
          "O2_SENSOR_FAULT", "FUEL_TRIM_LEAN", "FUEL_TRIM_RICH", "CHECK_ENGINE", "SENSOR_FAULT",
          "ENGINE_NOT_STARTED", "CODES_STORED", "PENDING_CODES", "ENGINE_COLD", "LONG_IDLE"]
F_RPM, F_SPEED, F_COOLANT, F_BATT, F_IAT, F_THROTTLE, F_STFT, F_LTFT, F_O2 = (1 << i for i in range(9))
# Field i of a sample is CAR_F_* bit i: rpm, speed, coolant, batt, iat, throttle, stft, ltft, o2,
# status, valid. CSV columns, in order: (field index, how to print the stored whole number).
I_RPM, I_SPEED, I_COOLANT, I_BATT, I_IAT = range(5)
COLUMNS = [(I_RPM, lambda v: "%d" % (v * 10)), (I_SPEED, lambda v: "%d" % v),
           (I_BATT, lambda v: "%.1f" % (v / 10.0)), (I_COOLANT, lambda v: "%d" % v),
           (4, lambda v: "%d" % v), (5, lambda v: "%.1f" % (v / 2.55)),
           (6, lambda v: "%.1f" % (v / 1.28)), (7, lambda v: "%.1f" % (v / 1.28)),
           (8, lambda v: "%.3f" % (v * 0.005))]
CSV_HEAD = "t_s,rpm,speed_kmh,batt_v,coolant_c,iat_c,throttle_pct,stft_pct,ltft_pct,o2_v,mil,stored,pending,events"


def crc16(data, crc=0xFFFF):
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def dtc_text(code):
    return "PCBU"[(code >> 14) & 3] + "%X%X%X%X" % ((code >> 12) & 3, (code >> 8) & 15, (code >> 4) & 15, code & 15)


def state_name(s):
    return STATES[s] if s < len(STATES) else "STATE_%d" % s


class Session:
    def __init__(self, number, partial):
        self.number, self.partial = number, partial
        self.rows = []            # (t, values[11], events[list of str])
        self.trailing = []        # events after the last row, with their time
        self.t, self.v = 0, [0] * NFIELDS
        self.link, self.active, self.lists = None, 0, [[], []]
        self.pending_ev, self.pending_t = [], None
        self.warn_log = []        # (t, "on"/"off", name)
        self.other_log = []       # (t, text)

    def event(self, text):
        if self.pending_ev and self.pending_t != self.t:
            self.rows.append((self.pending_t, None, self.pending_ev))
            self.pending_ev = []
        self.pending_t = self.t
        self.pending_ev.append(text)

    def row(self):
        if self.pending_ev and self.pending_t != self.t:
            self.rows.append((self.pending_t, None, self.pending_ev))
            self.pending_ev = []
        self.rows.append((self.t, list(self.v), self.pending_ev))
        self.pending_ev = []
        self.t += 1

    def end(self):
        if self.pending_ev:
            self.rows.append((self.pending_t, None, self.pending_ev))
            self.pending_ev = []


def varint(p, i):
    v, sh = 0, 0
    while sh < 35:
        if i >= len(p):
            raise ValueError
        b = p[i]
        i += 1
        v |= (b & 0x7F) << sh
        if not b & 0x80:
            return v, i
        sh += 7
    raise ValueError


def payload(s, p):
    i = 0
    while i < len(p):
        op = p[i]
        i += 1
        if op < 0x80:
            mask = op & 0x3F
            if op & 0x40:
                mask |= p[i] << 6
                i += 1
            for k in range(NFIELDS):
                if mask >> k & 1:
                    z, i = varint(p, i)
                    s.v[k] += (z >> 1) ^ -(z & 1)
            s.row()
        elif op < 0xC0:
            for _ in range((op & 0x3F) + 1):
                s.row()
        elif op == 0xC0:
            s.t, i = varint(p, i)
        elif op in (0xC1, 0xC2):
            st = p[i]
            i += 1
            on = op == 0xC1
            if st < 32 and bool(s.active >> st & 1) != on:
                s.active ^= 1 << st
                s.event(("on " if on else "off ") + state_name(st))
                s.warn_log.append((s.t, "on" if on else "off", state_name(st)))
        elif op in (0xC3, 0xC4):
            link = op == 0xC4
            if s.link != link:
                s.link = link
                s.event("link found" if link else "link lost")
                s.other_log.append((s.t, "link found" if link else "link lost"))
        elif op in (0xC5, 0xC6):
            k, n = op - 0xC5, p[i]
            if n > 8 or i + 1 + 2 * n > len(p):
                raise ValueError
            codes = [p[i + 1 + 2 * j] | p[i + 2 + 2 * j] << 8 for j in range(n)]
            i += 1 + 2 * n
            if codes != s.lists[k]:
                s.lists[k] = codes
                text = ("pending" if k else "stored") + "".join(" " + dtc_text(c) for c in codes)
                s.event(text)
                s.other_log.append((s.t, text if codes else text + " (none)"))
        else:
            raise ValueError


def sector(s, data):
    s.v = [0] * NFIELDS                     # the encoder restarts at every sector
    i = HEADER
    while i + 3 <= SECTOR:
        n = data[i]
        if n == 0 or n > FRAME_MAX or i + n + 3 > SECTOR:
            break                           # 0xFF: erased, the end of this sector
        if crc16(data[i:i + n + 1]) != data[i + n + 1] | data[i + n + 2] << 8:
            break                           # cut off mid-write
        try:
            payload(s, data[i + 1:i + n + 1])
        except (ValueError, IndexError):
            break
        i += n + 3


def decode(image):
    heads = []
    for k in range(len(image) // SECTOR):
        h = image[k * SECTOR:k * SECTOR + HEADER]
        if h[:4] != b"EVLG" or h[4] != VERSION or crc16(h[:14]) != h[14] | h[15] << 8:
            continue
        seq, session = struct.unpack_from("<II", h, 6)
        heads.append((seq, k, session, h[5]))
    heads.sort()
    sessions = []
    for seq, k, number, flags in heads:
        if not sessions or sessions[-1].number != number:
            if sessions:
                sessions[-1].end()
            sessions.append(Session(number, not flags & 1))
        sector(sessions[-1], image[k * SECTOR:(k + 1) * SECTOR])
    if sessions:
        sessions[-1].end()
    return sessions


def write_csv(s, path):
    with open(path, "w") as f:
        f.write(CSV_HEAD + "\n")
        for t, v, ev in s.rows:
            if v is None:
                f.write("%d,,,,,,,,,,,,,%s\n" % (t, "; ".join(ev)))
                continue
            cells = [fmt(v[k]) if v[10] >> k & 1 else "" for k, fmt in COLUMNS]
            f.write("%d,%s,%d,%d,%d,%s\n" % (t, ",".join(cells), v[9] & 1, v[9] >> 1 & 15, v[9] >> 5 & 15, "; ".join(ev)))


def hms(sec):
    return "%d:%02d:%02d" % (sec // 3600, sec // 60 % 60, sec % 60)


def stats(xs):
    if not xs:
        return "no readings"
    return "min %.1f  avg %.1f  max %.1f V  (%d s)" % (min(xs), sum(xs) / len(xs), max(xs), len(xs))


def summary(s):
    rows = [(t, v) for t, v, _ in s.rows if v is not None]
    out = ["Session %d%s" % (s.number, "  (partial: its start was overwritten)" if s.partial else "")]
    if rows:
        t0, t1 = rows[0][0], rows[-1][0]
        out.append("Length: %s (from %s to %s after power-on, %d seconds logged)" % (hms(t1 - t0 + 1), hms(t0), hms(t1), len(rows)))
    idle, drive, cool, iat = [], [], [], []
    for t, v in rows:
        ok = v[10]
        running = ok & F_RPM and v[I_RPM] * 10 >= 400
        if ok & F_BATT and running and ok & F_SPEED:
            (drive if v[I_SPEED] >= 1 else idle).append(v[I_BATT] / 10.0)
        if ok & F_COOLANT:
            cool.append(v[I_COOLANT])
        if ok & F_IAT:
            iat.append(v[I_IAT])
    out.append("Battery, engine idling (stopped): " + stats(idle))
    out.append("Battery, driving:                 " + stats(drive))
    out.append("Max coolant: %s" % ("%d C" % max(cool) if cool else "no readings"))
    out.append("Max intake air: %s" % ("%d C" % max(iat) if iat else "no readings"))
    warns = [(t, what, name) for t, what, name in s.warn_log if name not in ("NORMAL", "BOOT")]
    out.append("Warnings:" + ("" if warns else " none"))
    for t, what, name in warns:
        out.append("  %s  %-3s %s" % (hms(t), what, name))
    if s.other_log:
        out.append("Link and fault codes:")
        for t, text in s.other_log:
            out.append("  %s  %s" % (hms(t), text))
    return "\n".join(out) + "\n"


def main(argv):
    if len(argv) < 2 or argv[1] in ("-h", "--help"):
        print(__doc__.strip())
        return 2
    with open(argv[1], "rb") as f:
        image = f.read()
    outdir = argv[2] if len(argv) > 2 else "triplog-out"
    os.makedirs(outdir, exist_ok=True)
    sessions = decode(image)
    if not sessions:
        print("No trip-log data in %s (an erased or never-used partition)." % argv[1])
        return 0
    for s in sessions:
        write_csv(s, os.path.join(outdir, "session-%d.csv" % s.number))
        text = summary(s)
        with open(os.path.join(outdir, "session-%d-summary.txt" % s.number), "w") as f:
            f.write(text)
        print(text)
    print("%d session(s) written to %s/" % (len(sessions), outdir))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
