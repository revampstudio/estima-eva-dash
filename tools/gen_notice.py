"""Write sounds/notice.wav: the engine-not-started bing. Same formula as
chime(1046,.35,.12) / fit(.35) / peak .45 in tools/gen_tones.py, in plain Python (no numpy).
Usage: python3 tools/gen_notice.py [OUT.wav]"""
import math, struct, sys, wave
SR = 22050
F, D, DECAY, PEAK = 1046.0, 0.35, 0.12, 0.45
n = int(SR * D)
y = []
for i in range(n):
    ph = 2 * math.pi * (i + 1) / SR            # np.cumsum of a constant frequency starts at one step
    s = (math.sin(F * ph) + 0.5 * math.sin(F * 2.01 * ph) + 0.25 * math.sin(F * 3.0 * ph)
         + 0.12 * math.sin(F * 4.2 * ph)) / 1.87
    e = 1.0
    na, nr = max(1, int(0.003 * SR)), max(1, int(0.02 * SR))
    if i < na: e = i / (na - 1)                 # np.linspace(0, 1, na)
    if i >= n - nr: e *= 1 - (i - (n - nr)) / (nr - 1)
    e *= math.exp(-(i / SR) / DECAY)
    y.append(s * e)
k = int(SR * 0.02)                              # fit(): fade the last 20 ms again
for j in range(k): y[n - k + j] *= 1 - j / (k - 1)
m = max(abs(v) for v in y)
y = [v / m * PEAK for v in y]
out = sys.argv[1] if len(sys.argv) > 1 else "sounds/notice.wav"
w = wave.open(out, "wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, v)) * 32767)) for v in y)); w.close()
print("wrote %s: %d frames, %.2f s, peak %.2f" % (out, n, n / SR, PEAK))
