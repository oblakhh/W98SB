#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
"""wavtone.py FILE.wav [--min-rms N] - the stretches of sound in a WAV file.

One line per stretch (windows of 50 ms louder than --min-rms, default 64,
joined when adjacent): start, length, RMS, peak and the frequency estimated
from the zero crossings of the left channel. For checking that a test tone
(SBTEST plays a 460 Hz square wave) arrives with the right pitch and length.
"""
import argparse, math, struct, wave

ap = argparse.ArgumentParser()
ap.add_argument("wav")
ap.add_argument("--min-rms", type=float, default=64)
a = ap.parse_args()
w = wave.open(a.wav, "rb")
ch, sw, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
data = w.readframes(n)
if sw == 2:
    s = struct.unpack("<%dh" % (len(data) // 2), data)[::ch]
else:
    s = [(b - 128) * 256 for b in data[::ch]]
print("%s: %d ch, %d-bit, %d Hz, %.2f s" % (a.wav, ch, sw * 8, rate, n / rate))
win = rate // 20
runs = []
cur = None
for i in range(0, len(s) - win + 1, win):
    seg = s[i:i + win]
    rms = math.sqrt(sum(v * v for v in seg) / win)
    if rms > a.min_rms:
        if cur is None:
            cur = [i, i + win]
        else:
            cur[1] = i + win
    elif cur is not None:
        runs.append(cur)
        cur = None
if cur is not None:
    runs.append(cur)
for b, e in runs:
    seg = s[b:e]
    mean = sum(seg) / len(seg)
    zc = sum(1 for j in range(1, len(seg)) if (seg[j - 1] - mean < 0) != (seg[j] - mean < 0))
    rms = math.sqrt(sum((v - mean) ** 2 for v in seg) / len(seg))
    print("%7.2f s  %6.2f s  rms %6.0f  peak %6d  ~%5.0f Hz" % (b / rate, (e - b) / rate, rms, max(abs(v) for v in seg),
                                                              zc * rate / (2.0 * len(seg))))
print("wavtone: %d stretch(es) of sound" % len(runs))
