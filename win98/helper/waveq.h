/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * waveq.h - does the card play all the time, and is the waveOut queue long
 * enough for its driver? (docs/design.md section 4, "The queue grows by
 * itself".) Pure functions, so that win98/tests/test_waveq.c checks them on
 * the host.
 *
 * A driver may need more sound queued than the helper gives it: with the
 * WDM driver WDMHDA Windows takes blocks well before they play and hands
 * them back late, in lots. The card then plays silence although the helper always
 * runs in time and never finds the whole queue played. What such a gap
 * cannot hide is time: a card that plays without a break finishes 10 ms of
 * blocks in 10 ms. So the helper compares the blocks finished with the
 * CPU's clock. That lag swings as blocks come back in lots, but its smallest
 * value per window stays the same, and a gap raises it for good.
 */
#ifndef WAVEQ_H
#define WAVEQ_H

#define WQ_WIN_US       250000u     /* one look per this much time */
#define WQ_LOSS_US      7000        /* a lag that grew by this much is a gap (a block is 10000) */
#define WQ_DRIFT_US     125         /* per window: the card's clock may differ by 0.05 % */
#define WQ_DRIFT_MAX    10000       /* blocks finish whole, so a drift shows as one step of a block after a long time */
#define WQ_HITS         2u          /* the queue grows when this many windows with gaps ... */
#define WQ_HITS_WIN     16u         /* ... come within this many windows (4 s) */
#define WQ_STEP         2           /* blocks it grows by */

struct waveq {
    int seen, n_win;                /* a value in this window; windows since the start, up to 2 */
    s32 lo, prev, base;             /* smallest lag: this window, the one before, the one that counts as normal */
    s32 drift;                      /* what the clocks may have drifted apart and base has not followed yet, us */
    u32 t0;                         /* this window's start, us */
    int held;                       /* the helper itself came too late: bit 0 this window, bit 1 the one before */
    u32 hits, age;                  /* windows with gaps that count, and windows since the first of them */
};

static void waveq_start(struct waveq *q, u32 now_us)
{
    q->seen = q->n_win = q->held = 0;
    q->lo = q->prev = q->base = q->drift = 0;
    q->hits = q->age = 0;
    q->t0 = now_us;
}

/*
 * Once per round: now_us the CPU's clock, lag_us the time since the start less
 * the time of the blocks finished, held: this round came later than the queue
 * lasts, so a gap is the helper's and no longer queue is called for. Returns
 * the time lost in us when a window ends that shows a gap, else 0, and in
 * *grow whether the queue should become longer. A gap counts once two windows
 * show it, because a single low or high value may be the driver's lots. One
 * gap of a single block after 20 calm seconds looks like the clocks' drift and
 * is not counted, the next one is.
 */
static u32 waveq_see(struct waveq *q, u32 now_us, s32 lag_us, int held, int *grow)
{
    s32 m, d;
    u32 lost = 0;
    *grow = 0;
    if (!q->seen || lag_us < q->lo) q->lo = lag_us;
    q->seen = 1;
    if (held) q->held |= 1;
    if (now_us - q->t0 < WQ_WIN_US) return 0;
    q->t0 = now_us;
    if (q->n_win < 2) {                         /* the driver fills its own buffer first */
        if (++q->n_win == 2) q->base = q->lo;
    } else {
        m = q->lo < q->prev ? q->lo : q->prev;
        d = m - q->base;
        q->drift += WQ_DRIFT_US;
        if (q->drift > WQ_DRIFT_MAX) q->drift = WQ_DRIFT_MAX;
        if (d > 0) {                            /* as much of it as may be drift is */
            s32 k = d < q->drift ? d : q->drift;
            q->base += k; q->drift -= k; d -= k;
        } else q->base = m;
        if (d >= WQ_LOSS_US) {
            lost = (u32)d;
            q->base = m;
            if (!q->held) {
                if (!q->hits++) q->age = 0;
                if (q->hits >= WQ_HITS) { *grow = 1; q->hits = 0; }
            }
        }
    }
    if (q->hits && ++q->age >= WQ_HITS_WIN) q->hits = 0;
    q->prev = q->lo;
    q->seen = 0;
    q->held = q->held << 1 & 2;
    return lost;
}

#endif
