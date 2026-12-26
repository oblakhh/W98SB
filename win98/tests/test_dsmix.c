/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * test_dsmix.c - host test of the helper's mix in a DirectSound buffer
 * (win98/helper/dsmix.h, docs/design.md section 12): a card that plays a
 * looping buffer, and a helper that comes round every 5 ms, or later.
 * What the helper renders is a counter, so every frame the card plays is
 * known: silence, the next value, or sound that is too old.
 */
#include <stdio.h>
#include <string.h>
#include "w98sb.h"
#include "dsmix.h"

#define FRAMES  65536u
#define RATE    44100u
#define DIST    441u                /* write minus play cursor: 10 ms */
#define LEAD    882u                /* 20 ms */
#define BACK    441u

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static u32 buf[FRAMES];             /* 0: silence, else the counter */
static struct dsmix m;
static u64 us, card;                /* the time, and the frames the card has played */
static u32 seq, last, old, sound, silent, gaps, skipped, unsafe, wipes, maxn;

static void play_to(u64 to)
{
    for (; card < to; card++) {
        u32 v = buf[card % FRAMES];
        if (!v) { silent++; continue; }
        sound++;
        if (v <= last) old++;       /* the card played something again */
        last = v;
    }
}

/* the helper's round, after ms more */
static void round_after(u32 ms)
{
    struct dsmix_plan p;
    u32 i, pp;
    us += (u64)ms * 1000;
    play_to(us * RATE / 1000000);
    pp = (u32)(card % FRAMES);
    dsmix_round(&m, pp, (pp + DIST) % FRAMES, ms > FRAMES / 2 * 1000u / RATE, &p);
    if (p.wipe) { memset(buf, 0, sizeof buf); wipes++; }
    if (p.skip) { gaps++; skipped += p.skip; seq += p.skip; }
    unsafe += p.unsafe;
    if (p.n > maxn) maxn = p.n;
    CHECK(p.n <= FRAMES / 2 && p.clr_n <= FRAMES && p.at < FRAMES && p.clr_at < FRAMES, "a plan outside the buffer");
    for (i = 0; i < p.n; i++) buf[(p.at + i) % FRAMES] = ++seq;
    for (i = 0; i < p.clr_n; i++) buf[(p.clr_at + i) % FRAMES] = 0;
}

static void start(void)
{
    memset(buf, 0, sizeof buf);
    dsmix_init(&m, FRAMES, LEAD, BACK);
    us = 12345678; card = us * RATE / 1000000;
    seq = last = old = sound = silent = gaps = skipped = unsafe = wipes = maxn = 0;
}

int main(void)
{
    u32 i, s0;
    s32 cur, diff, worst;

    /* rounds every 5 ms for 60 s (40 times round the buffer): all of it plays, once, in order */
    start();
    for (i = 0; i < 12000; i++) round_after(5);
    CHECK(wipes == 1 && gaps == 0 && old == 0 && unsafe == 0, "on time: wipes %u gaps %u old %u unsafe %u", wipes, gaps, old, unsafe);
    CHECK(silent < 2000 && sound > 60u * RATE - 4000, "on time: %u frames of sound, %u of silence", sound, silent);
    CHECK(maxn <= LEAD + 1, "on time: at most the lead is rendered at once (%u)", maxn);
    CHECK(m.w - m.play == DIST + LEAD, "the mix ends lead beyond the write cursor");

    /* rounds 15 and 20 ms apart: still no gap, nothing between the cursors */
    for (i = 0; i < 200; i++) round_after(i & 1 ? 15 : 20);
    CHECK(gaps == 0 && old == 0 && unsafe == 0, "20 ms rounds: gaps %u old %u unsafe %u", gaps, old, unsafe);

    /* 28 ms: later than the lead, so some lands between the cursors, but the play cursor has not passed it */
    round_after(28);
    CHECK(gaps == 0 && unsafe > 300 && unsafe < 400 && old == 0, "28 ms: gaps %u unsafe %u", gaps, unsafe);

    /* 60 ms: a gap of 30 ms, and what the card played meanwhile was silence */
    s0 = silent;
    round_after(60);
    round_after(5);
    CHECK(gaps == 1 && skipped > 1250 && skipped < 1400 && old == 0, "60 ms: gaps %u, %u frames", gaps, skipped);
    CHECK(silent - s0 >= skipped && silent - s0 < skipped + 500, "60 ms: %u frames of silence for %u skipped", silent - s0, skipped);

    /* held off for 250 ms and for 700 ms, as when a game starts: silence, never old sound */
    round_after(250);
    for (i = 0; i < 100; i++) round_after(5);
    round_after(700);
    for (i = 0; i < 100; i++) round_after(5);
    CHECK(gaps == 3 && old == 0 && wipes == 1, "long pauses: gaps %u old %u wipes %u", gaps, old, wipes);

    /* longer than half the buffer: the cursor may have gone round, so everything starts anew */
    round_after(1000);
    CHECK(wipes == 2 && gaps == 4 && old == 0, "1 s: wipes %u gaps %u old %u", wipes, gaps, old);
    for (i = 0; i < 400; i++) round_after(5);
    CHECK(old == 0 && m.w - m.play == DIST + LEAD, "after 1 s: old %u", old);
    /* 3 s, twice round: up to lead + back of old sound plays again each time round, then silence */
    s0 = old;
    round_after(3000);
    for (i = 0; i < 400; i++) round_after(5);
    CHECK(wipes == 3 && old - s0 <= 2, "3 s: wipes %u, %u steps back", wipes, old - s0);

    /* a write cursor that is nonsense is taken as a quarter of the buffer at most */
    {
        struct dsmix_plan p;
        start();
        dsmix_round(&m, 100, (100 + FRAMES / 2) % FRAMES, 0, &p);
        CHECK(p.wipe && p.n == LEAD && p.at == 100 + FRAMES / 4, "a far write cursor: n %u at %u", p.n, p.at);
    }

    /* the FM cursor against the VxD's clock, in ticks: the card 500 ppm fast, a round every 5 ms.
       Each round the cursor moves by what was rendered, then a quarter of the difference is taken. */
    cur = 0; worst = 0;
    for (i = 1; i <= 12000; i++) {
        s32 t = (s32)(i * 5966u);
        cur += 5966 + 3;                        /* 500 ppm more frames than the clock */
        diff = t - cur;
        cur += dsmix_tie(diff, W98SB_TICK_HZ / 10);
        if (i > 100 && (diff < 0 ? -diff : diff) > worst) worst = diff < 0 ? -diff : diff;
    }
    CHECK(worst < 24, "drift: the cursor stays within %d ticks (20 us) of the clock", worst);
    /* a cursor 300 ms away is set at once, one 50 ms away comes back within a few rounds */
    CHECK(dsmix_tie(357954, W98SB_TICK_HZ / 10) == 357954 && dsmix_tie(-357954, W98SB_TICK_HZ / 10) == -357954, "far: taken whole");
    diff = 59659;
    for (i = 0; i < 20; i++) diff -= dsmix_tie(diff, W98SB_TICK_HZ / 10);
    CHECK(diff < 300, "50 ms away: %d ticks left after 20 rounds", diff);

    if (fails) { printf("test_dsmix: %d checks FAILED\n", fails); return 1; }
    puts("test_dsmix: all checks pass");
    return 0;
}
