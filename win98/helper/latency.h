/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * latency.h - how far the helper's output may fall behind the DOS program
 * (docs/design.md section 4, "Keeping the delay there"). Pure functions, so that
 * win98/tests/test_latency.c checks them on the host.
 *
 * When the helper does not get to run for longer than its waveOut queue
 * lasts, the sound card runs dry: that time is lost for the output, while
 * the DOS program goes on. Afterwards the PCM FIFO holds the backlog and
 * the FM render cursor lags its time stamps by the same amount, and since
 * input and output then run at the same rate, the delay would stay for
 * the rest of the session (FM's queue holds about 20 s of register
 * writes, and its resync only compared the oldest with the cursor). So
 * each path measures its own delay against its input once per window
 * (LAT_WIN_MS of output) and takes the excess out: a small excess
 * gradually (LAT_DRAIN_PPM of speed, a third of a semitone for a few
 * seconds), a large one at once (a starvation burst is
 * better skipped than played late). PCM and FM follow the same rule with
 * the same numbers, so neither moves against the other.
 */
#ifndef LATENCY_H
#define LATENCY_H

#define LAT_WIN_MS      250         /* one decision per this much output */
#define LAT_HYST_MS     10          /* an excess up to this stays (jitter) */
#define LAT_JUMP_MS     70          /* an excess beyond this goes at once */
#define LAT_DRAIN_PPM   20000       /* 2 %: 5 ms per window */

/* the smallest value seen in a window: PCM the FIFO's level after a block,
   FM how far an arriving event lands ahead of the render cursor. The
   smallest, because jitter (a block just taken, an event read late) only
   ever lowers them: what is left at the bottom is the delay for sure. */
struct lat_win {
    s32 v;
    int have;
};

static void lat_see_min(struct lat_win *w, s32 x)
{
    if (!w->have || x < w->v) w->v = x;
    w->have = 1;
}

enum { LAT_KEEP, LAT_DRAIN, LAT_JUMP };

/*
 * At a window's end: the delay seen (w->v) against the wanted one (target),
 * in any unit (PCM frames, FM ticks), with hyst, jump and the amount a
 * gradual window takes out (per_win) in the same unit. Returns what to do
 * and in *out how much to take out (LAT_JUMP: all of it now; LAT_DRAIN:
 * at most per_win, spread over the next window). The window starts anew.
 */
static int lat_decide(struct lat_win *w, s32 target, s32 hyst, s32 jump, s32 per_win, s32 *out)
{
    s32 e;
    int r = LAT_KEEP;
    *out = 0;
    if (w->have) {
        e = w->v - target;
        if (e > jump) { r = LAT_JUMP; *out = e; }
        else if (e > hyst) { r = LAT_DRAIN; *out = e < per_win ? e : per_win; }
    }
    w->have = 0;
    return r;
}

#endif
