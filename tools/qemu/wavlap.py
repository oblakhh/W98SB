#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
"""wavlap.py - finds sound that plays twice in a recording (docs/testing.md).

    wavlap.py FILE.wav LAP_MS [LAP_MS ...]

A game that mixes into a looping DMA buffer leaves one lap of old sound in
it. When the emulated card runs ahead of the game's mixer, that old lap is
played again: the recording then holds a stretch that equals the sound one
lap (LAP_MS) earlier. The lap is the DMA buffer's length in time, e.g. 2048
bytes of 8-bit stereo at 16050 Hz = 63.8 ms. For each lap the script counts
the stretches of 10 ms or more that repeat the sound one lap before
(correlation above 0.98, silence left out), and adds up their length. Music
repeats itself now and then, so compare runs, and other lap values as a
control.
"""
import array, sys, wave


def main():
    w = wave.open(sys.argv[1])
    rate, ch, n = w.getframerate(), w.getnchannels(), w.getnframes()
    raw = array.array("h")
    raw.frombytes(w.readframes(n))
    x = raw[::ch]                       # the left channel
    win = rate // 100
    print("%s: %.1f s, %d Hz" % (sys.argv[1], len(x) / rate, rate))
    floor = win * 200.0 ** 2
    for lap_ms in [float(a) for a in sys.argv[2:]]:
        lag = int(round(lap_ms * rate / 1000.0))
        runs = hits = loud = 0
        prev = False
        for t in range(lag, len(x) - win, win):
            a, b = x[t:t + win], x[t - lag:t - lag + win]
            ma, mb = sum(a) / win, sum(b) / win
            ea = sum((v - ma) ** 2 for v in a)
            eb = sum((v - mb) ** 2 for v in b)
            hit = False
            if ea > floor and eb > floor:
                loud += 1
                c = sum((u - ma) * (v - mb) for u, v in zip(a, b)) / (ea * eb) ** 0.5
                hit = c > 0.98
            if hit:
                hits += 1
                if not prev:
                    runs += 1
            prev = hit
        print("  lap %.1f ms: %d stretches repeat the sound one lap before, %d ms in all, of %d ms with sound"
              % (lap_ms, runs, hits * 10, loud * 10))


if __name__ == "__main__":
    main()
