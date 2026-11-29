#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
"""wavstat.py - where in a WAV file is there sound?

    tools/qemu/wavstat.py FILE.wav [--window S]

Prints the format, then one line per window (default 0.5 s) with the RMS and
peak of the samples (16-bit: in sample units, 8-bit: centred) and a bar, and
a summary: how many windows are louder than a threshold (RMS > 64).
QEMU's wav audiodev writes 16-bit stereo 44100 Hz by default.
"""
import argparse, struct, sys, wave, math

ap = argparse.ArgumentParser()
ap.add_argument("wav")
ap.add_argument("--window", type=float, default=0.5)
a = ap.parse_args()
w = wave.open(a.wav, "rb")
ch, sw, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
print("%s: %d ch, %d-bit, %d Hz, %.1f s" % (a.wav, ch, sw * 8, rate, n / rate))
per = int(rate * a.window)
loud = 0; i = 0
while True:
    data = w.readframes(per)
    if not data:
        break
    if sw == 2:
        s = struct.unpack("<%dh" % (len(data) // 2), data)
    else:
        s = [b - 128 for b in data]
    rms = math.sqrt(sum(v * v for v in s) / len(s)) if s else 0
    peak = max(abs(v) for v in s) if s else 0
    if rms > 64:
        loud += 1
    print("%7.1f s  rms %7.0f  peak %6d  %s" % (i * a.window, rms, peak, "#" * min(60, int(rms / 100))))
    i += 1
print("wavstat: %d of %d windows with sound (rms > 64)" % (loud, i))
