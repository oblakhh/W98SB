/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * test_direct.c - host test of the direct path (win98/core/direct.c,
 * docs/design.md section 11): a model of a sound card that plays the
 * looping buffer on its own clock, a helper that reports cursor pairs, and
 * a writer that polls on the PC's clock, on time or late.
 *
 * The sound is a counter (16-bit mono, 1 to 20000, again and again), so
 * every frame the card plays is known: silence, the next value, or a step.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "direct.h"

#define HZ      W98SB_TICK_HZ
#define FRAMES  16384u
#define RATE    22050u
#define MS(x)   ((u32)((u64)(x) * HZ / 1000u))
#define GUARD   64

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static struct w98sb_direct st;
static u8 mixer[256];
static u8 mem[GUARD + FRAMES * 4 + GUARD];
static u8 *buf = mem + GUARD;
static u8 snap[FRAMES * 4];

/* the model */
static u32 t0, now;                 /* ticks: the attach, the present */
static s32 card_ppm;                /* the card's clock against the PC's */
static u64 card_pos;                /* frames the card has played since the attach */
static u32 src_n;                   /* frames of sound the DOS program has delivered */
static u32 src_t, src_rem;
static u32 pair_t, pair_hold;       /* the next pair is due; the helper is held off until */
static u32 played, played_sound, steps, last_v, max_silence, cur_silence;

static u64 card_at(u32 t)
{
    u64 a = (u64)(u32)(t - t0) * RATE, m = (u64)(1000000 + card_ppm), den = (u64)HZ * 1000000u;
    return a / den * m + a % den * m / den;     /* a * m would pass 64 bits after 700 s */
}

/* the card plays up to the present: look at each frame it takes */
static void card_run(void)
{
    u64 to = card_at(now);
    for (; card_pos < to; card_pos++) {
        s16 v = *(s16 *)(buf + (card_pos % FRAMES) * 4), r = *(s16 *)(buf + (card_pos % FRAMES) * 4 + 2);
        played++;
        if (v != r) { fails++; printf("FAIL: left %d right %d\n", v, r); }
        if (!v) { cur_silence++; if (cur_silence > max_silence) max_silence = cur_silence; continue; }
        cur_silence = 0;
        played_sound++;
        if (last_v && (u32)v != last_v % 20000u + 1) steps++;
        last_v = (u32)v;
    }
}

static void helper_run(void)
{
    u32 play;
    if ((s32)(now - pair_hold) < 0 || (s32)(now - pair_t) < 0) return;
    pair_t = now + MS(5);
    play = (u32)(card_pos % FRAMES);
    dsd_pair(now - 20, play * 4, ((play + RATE / 100) % FRAMES) * 4, now);
}

/* the VxD's poll: the frames due since the last one, then the time-out's part */
static int poll(int tick)
{
    static u8 chunk[1024];
    u64 acc = (u64)(now - src_t) * RATE + src_rem;
    u32 n = (u32)(acc / HZ), k, i;
    int took = 1;
    src_rem = (u32)(acc % HZ);
    src_t = now;
    while (n) {
        k = n > 512 ? 512 : n;
        for (i = 0; i < k; i++) {
            u32 v = (src_n + i) % 20000u + 1;
            chunk[i * 2] = (u8)v; chunk[i * 2 + 1] = (u8)(v >> 8);
        }
        took = dsd_pcm(W98SB_PCM_16BIT | W98SB_PCM_SIGNED, RATE, now, chunk, k * 2);
        src_n += k;
        n -= k;
    }
    if (tick) dsd_tick(now);
    return took;
}

/* ms of the model with a poll every step ticks (a program at the card's ports) and the time-out every ms */
static void run_fast(u32 ms, u32 step)
{
    u32 end = now + MS(ms), next = now + MS(1);
    while ((s32)(end - now) > 0) {
        now += step;
        card_run();
        if ((s32)(now - next) >= 0) { next += MS(1); helper_run(); poll(1); }
        else poll(0);
    }
}

/* ms of the model: a poll every millisecond, except from late_at for late_ms */
static void run(u32 ms, u32 late_at, u32 late_ms)
{
    u32 i;
    for (i = 0; i < ms; i++) {
        now += MS(1);
        card_run();
        helper_run();
        if (i >= late_at && i < late_at + late_ms) continue;
        poll(1);
    }
}

/* ms of the model with a poll only every period ms: a program whose sound comes in pieces */
static void run_period(u32 ms, u32 period)
{
    u32 i;
    for (i = 0; i < ms; i++) {
        now += MS(1);
        card_run();
        helper_run();
        if (i % period == period - 1) poll(1);
    }
}

/* ms of the model: a poll every millisecond, with a hole of hole ms every every ms */
static void run_holes(u32 ms, u32 every, u32 hole)
{
    u32 i;
    for (i = 0; i < ms; i++) {
        now += MS(1);
        card_run();
        helper_run();
        if (i % every >= every - hole) continue;
        poll(1);
    }
}

static void start(s32 ppm)
{
    memset(&st, 0, sizeof st);
    memset(mem, 0x5A, sizeof mem);
    memset(mixer, 0, sizeof mixer);
    mixer[0x30] = mixer[0x31] = mixer[0x32] = mixer[0x33] = 0xF8;
    card_ppm = ppm;
    card_pos = 0; src_n = 0; src_rem = 0; played = played_sound = steps = last_v = max_silence = cur_silence = 0;
    now = t0 = src_t = pair_t = pair_hold = 0xFFF00000u;       /* the clock wraps during the run */
    dsd_init(&st, mixer);
    CHECK(dsd_attach(buf, FRAMES, RATE, 5, 4096, now) == W98SB_DS_OK, "attach");
}

static void guards(const char *what)
{
    u32 i;
    for (i = 0; i < GUARD; i++)
        if (mem[i] != 0x5A || mem[GUARD + FRAMES * 4 + i] != 0x5A) { CHECK(0, "%s: wrote outside the buffer", what); return; }
}

int main(void)
{
    static u8 one[4];
    u32 lead = 5 * RATE / 1000, i, n;

    /* what attach refuses */
    dsd_init(&st, mixer);
    CHECK(dsd_attach(buf, FRAMES - 4, RATE, 5, 4096, 0) == W98SB_DS_ERR_FORMAT, "a length that is no power of two");
    CHECK(dsd_attach(buf, FRAMES, RATE, 0, 4096, 0) == W98SB_DS_ERR_FORMAT, "no lead");
    CHECK(dsd_attach(buf, 4096, 48000, 5, 4096, 0) == W98SB_DS_ERR_FORMAT, "a buffer shorter than 250 ms");
    CHECK(!dsd_attached() && !dsd_pcm(0, RATE, 0, one, 1), "nothing attached: the ring");

    /* on time, the same clock: every frame plays once, in order, lead beyond the write cursor */
    start(0);
    CHECK(st.state == W98SB_DS_WAIT, "waits for the first pair");
    CHECK(buf[0] == 0 && buf[FRAMES * 4 - 1] == 0, "attach clears the buffer");
    now += MS(1);
    CHECK(!poll(0), "no pair yet: the ring");
    run(10000, 0, 0);
    CHECK(st.state == W98SB_DS_ON, "writes after the first pair");
    CHECK(st.gaps == 0 && st.lost == 0 && st.resyncs == 0 && st.starts == 1, "clean run: gaps %u lost %u resyncs %u starts %u",
          st.gaps, st.lost, st.resyncs, st.starts);
    CHECK(steps == 0, "clean run: %u steps in the sound", steps);
    CHECK(st.unsafe == 0, "clean run: %u frames between the cursors", st.unsafe);
    CHECK(st.ahead_min >= (s32)lead - 30 && st.ahead_max <= (s32)lead + 30, "lead %d to %d frames, wanted %u",
          st.ahead_min, st.ahead_max, lead);
    CHECK(played_sound > 9900u * RATE / 1000u, "played %u frames of sound in 10 s", played_sound);
    guards("clean run");

    /* the card 500 ppm fast, then slow, 60 s each: the lead holds by single frames */
    for (i = 0; i < 2; i++) {
        start(i ? -500 : 500);
        run(60000, 0, 0);
        n = i ? st.drops : st.dups;
        CHECK(st.resyncs == 0 && st.lost == 0, "drift %d ppm: resyncs %u lost %u", card_ppm, st.resyncs, st.lost);
        CHECK(n > 300 && n < 1100, "drift %d ppm: %u frames %s (661 would be exact)", card_ppm, n, i ? "left out" : "repeated");
        CHECK(steps == n + (i ? st.dups : st.drops), "drift: %u steps in the sound, %u corrections", steps, st.drops + st.dups);
        CHECK(st.ahead_min >= (s32)lead / 2 && st.ahead_max <= 2 * (s32)lead, "drift: lead %d to %d frames", st.ahead_min, st.ahead_max);
        CHECK(max_silence < 400, "drift: no hole after the start (%u frames of silence)", max_silence);
        guards("drift");
    }

    /* a poll 54 ms late: a gap of silence, no old sound, and the delay stays */
    start(0);
    run(5000, 2000, 54);
    CHECK(st.gaps == 1 && st.resyncs == 0, "late poll: gaps %u resyncs %u", st.gaps, st.resyncs);
    CHECK(st.lost > 35u * RATE / 1000u && st.lost < 54u * RATE / 1000u, "late poll: %u frames lost", st.lost);
    CHECK(steps == 1, "late poll: %u steps", steps);
    CHECK(max_silence >= st.lost && max_silence < st.lost + 400, "late poll: %u frames of silence for %u lost", max_silence, st.lost);
    CHECK(st.ahead_min >= (s32)lead - 30 && st.ahead_max <= (s32)lead + 30, "late poll: lead %d to %d", st.ahead_min, st.ahead_max);
    CHECK(st.tick_max > MS(54) && st.tick_hist[7] == 1, "late poll: counted");

    /* a poll 8 ms late (longer than the lead): written between the cursors, nothing lost */
    start(0);
    run(3000, 1000, 7);
    CHECK(st.gaps == 0 && st.unsafe > 0 && st.unsafe < 8u * RATE / 1000u, "8 ms late: gaps %u, %u frames between the cursors",
          st.gaps, st.unsafe);

    /* the helper held off for 1.1 s: the cursor is extrapolated, nothing is heard */
    start(200);
    run(2000, 0, 0);
    pair_hold = now + MS(1100);
    run(3000, 0, 0);
    CHECK(st.state == W98SB_DS_ON && st.gaps == 0 && st.resyncs == 0, "helper held off 1.1 s: state %u gaps %u resyncs %u",
          st.state, st.gaps, st.resyncs);
    CHECK(st.pair_gap_max > MS(1000), "the pause is counted");

    /* a pause of the stream (the DOS program stops for 300 ms): it starts anew, no hole longer */
    start(0);
    run(1000, 0, 0);
    for (i = 0; i < 300; i++) { now += MS(1); card_run(); helper_run(); src_t = now; dsd_tick(now); }
    CHECK(buf[0] == 0 && max_silence >= 250u * RATE / 1000u, "paused: silence plays");
    for (i = 0; i < FRAMES * 4; i++) if (buf[i]) break;
    CHECK(i == FRAMES * 4, "paused: the whole buffer is silence");
    run(1000, 0, 0);
    CHECK(st.starts == 2 && st.gaps == 0 && st.resyncs == 0, "after the pause: starts %u gaps %u resyncs %u", st.starts, st.gaps,
          st.resyncs);

    /* another rate goes to the ring, and the buffer is not touched by it */
    CHECK(!dsd_pcm(0, 11025, now, one, 1) && st.ring_chunks == 1, "another rate: the ring");

    /* the helper gone for more than 3 s: the VxD lets go, and what loops is silence */
    start(0);
    run(1000, 0, 0);
    pair_hold = now + MS(60000);
    run(3500, 0, 0);
    CHECK(st.state == W98SB_DS_OFF && st.why == W98SB_DS_WHY_STALE && dsd_why() == W98SB_DS_WHY_STALE && !dsd_attached(),
          "stale: state %u why %u", st.state, st.why);
    memcpy(snap, buf, FRAMES * 4);
    now += MS(1);
    CHECK(!poll(1), "stale: the sound goes to the ring again");
    run(100, 0, 0);
    dsd_detach(W98SB_DS_WHY_HELPER, 1);
    CHECK(!memcmp(snap, buf, FRAMES * 4), "stale: the memory may be gone, nothing is written to it any more");
    CHECK(dsd_why() == W98SB_DS_WHY_STALE, "a detach with nothing attached changes nothing");
    guards("stale");

    /* the helper says the buffer is lost: let go without touching it */
    start(0);
    run(500, 0, 0);
    memcpy(snap, buf, FRAMES * 4);
    dsd_detach(W98SB_DS_WHY_HELPER, 0);
    CHECK(!memcmp(snap, buf, FRAMES * 4) && !dsd_attached(), "a detach without wipe leaves the memory alone");

    /* A program that reads the card's ports faster than the sample rate: chunks of one frame.
       The card 500 ppm slow for 300 s: the lead holds by frames left out, never by a new start. */
    start(-500);
    run_fast(300000, 48);
    CHECK(st.resyncs == 0 && st.lost == 0, "one-frame chunks: resyncs %u lost %u", st.resyncs, st.lost);
    CHECK(st.drops > 2500 && st.drops < 4500 && st.dups < 50, "one-frame chunks: %u frames left out, %u repeated (3307 exact)",
          st.drops, st.dups);
    CHECK(steps == st.drops + st.dups, "one-frame chunks: %u steps in the sound, %u corrections", steps, st.drops + st.dups);
    CHECK(st.ahead_max <= 2 * (s32)lead, "one-frame chunks: lead up to %d frames", st.ahead_max);

    /* The time-out rests while nothing plays (here 5 s): that pause is not a late time-out. */
    start(0);
    run(1000, 0, 0);
    for (i = 0; i < 100; i++) { now += MS(1); card_run(); helper_run(); src_t = now; dsd_tick(now); }
    for (i = 0; i < 5000; i++) { now += MS(1); card_run(); helper_run(); }
    src_t = now;
    run(1000, 0, 0);
    CHECK(st.tick_max < MS(3) && st.starts == 2, "pause of the time-out: longest %u ticks, starts %u", st.tick_max, st.starts);

    /* the cursor leaps (the buffer stood still for 100 ms): five pairs later it is believed, and all is silence */
    start(0);
    run(1000, 0, 0);
    t0 += MS(100);
    card_pos = card_at(now);
    run(3, 0, 0);
    CHECK(st.err_far == 0 && st.err_big >= 1, "one far pair is not believed (far %u, big %u)", st.err_far, st.err_big);
    run(60, 0, 0);
    CHECK(st.err_far == 1, "five far pairs are (far %u)", st.err_far);
    steps = 0; max_silence = cur_silence = 0; n = st.lost;
    run(2000, 0, 0);
    CHECK(st.err_far == 1 && st.lost == n && steps <= 1 + st.drops + st.dups, "after the leap: far %u, lost %u, steps %u",
          st.err_far, st.lost - n, steps);
    CHECK(st.ahead_max <= (s32)lead + 30 || st.resyncs, "after the leap the lead is back");

    /* pairs that say nothing: cursors outside the buffer, a pair that took too long, a time from the future */
    start(0);
    dsd_pair(now - 20, FRAMES * 4, 0, now);
    dsd_pair(now - 20, 0, FRAMES * 4 + 4, now);
    CHECK(st.pairs == 0 && st.state == W98SB_DS_WAIT, "cursors outside the buffer are left out");
    dsd_pair(now - MS(3), 0, 400, now);
    dsd_pair(now + 50, 0, 400, now);
    CHECK(st.pairs == 0 && st.pairs_slow == 2 && st.state == W98SB_DS_WAIT, "slow pairs: %u", st.pairs_slow);
    dsd_pair(now - 20, 0, 400, now);
    CHECK(st.pairs == 1 && st.state == W98SB_DS_ON && st.dist == 100, "a good pair: dist %u", st.dist);
    /* a pair whose time lies before the last poll does not move the cursor back */
    now += MS(10);
    one[0] = 0x00; one[1] = 0x10;
    dsd_pcm(W98SB_PCM_16BIT | W98SB_PCM_SIGNED, RATE, now, one, 2);
    dsd_pair(now - MS(1), ((10 * RATE / 1000) % FRAMES) * 4, ((10 * RATE / 1000 + 100) % FRAMES) * 4, now);
    CHECK(st.pairs == 2 && st.err_big == 0, "an older pair: big %u", st.err_big);

    /* a chunk longer than the buffer: what does not fit is lost and counted, nothing wraps over itself */
    start(0);
    run(100, 0, 0);
    {
        static u8 big[(FRAMES + 4000) * 2];
        for (i = 0; i < sizeof big; i += 2) { big[i] = 1; big[i + 1] = 1; }
        n = st.lost;
        now += MS(1);
        CHECK(dsd_pcm(W98SB_PCM_16BIT | W98SB_PCM_SIGNED, RATE, now, big, sizeof big), "a huge chunk is taken");
        CHECK(st.lost - n >= 4000 && st.lost - n < 4000 + 2000, "a huge chunk: %u frames lost", st.lost - n);
        guards("huge chunk");
    }

    /* attach while attached: the new buffer counts, the old one is not touched */
    start(0);
    run(200, 0, 0);
    memcpy(snap, buf, FRAMES * 4);
    {
        static u8 other[4096 * 4 + 2 * GUARD];
        memset(other, 0x5A, sizeof other);
        CHECK(dsd_attach(other + GUARD, 4096, 11025, 200, 65536, now) == W98SB_DS_OK, "4096 frames, lead 200 ms, gain 24 dB");
        CHECK(st.attaches == 2 && st.state == W98SB_DS_WAIT && st.rate == 11025, "attached anew: state %u", st.state);
        CHECK(!memcmp(snap, buf, FRAMES * 4), "the old buffer is left alone");
        dsd_pair(now - 20, 0, 440, now);
        /* formats: an odd byte at the end is left out, 8-bit stereo, signed 8-bit, signed 16-bit stereo */
        one[0] = 0x90; one[1] = 0x70; one[2] = 0xFF;
        CHECK(dsd_pcm(W98SB_PCM_STEREO, 11025, now, one, 3), "8-bit stereo, three bytes");
        one[0] = 0x10; one[1] = 0xF0;
        CHECK(dsd_pcm(W98SB_PCM_SIGNED, 11025, now, one, 2), "8-bit signed mono, two frames");
        one[0] = 0x00; one[1] = 0x01; one[2] = 0x00; one[3] = 0xFF;
        CHECK(dsd_pcm(W98SB_PCM_16BIT | W98SB_PCM_STEREO | W98SB_PCM_SIGNED, 11025, now, one, 4), "16-bit signed stereo");
        {
            s16 got[8];
            u32 k = 0;
            for (i = 0; i < 4096 && k < 8; i++) {
                s16 *q = (s16 *)(other + GUARD + i * 4);
                if (q[0] || q[1]) { got[k++] = q[0]; got[k++] = q[1]; }
            }
            CHECK(k == 8, "four frames written (%u samples)", k);
            /* gain 16: 4096 becomes 65536, far above the knee; the limiter keeps it below full scale */
            CHECK(got[0] > 30000 && got[1] < -30000 && got[2] == got[3] && got[2] > 30000 && got[4] == got[5] && got[4] < -30000,
                  "8-bit: %d %d, %d %d, %d %d", got[0], got[1], got[2], got[3], got[4], got[5]);
            CHECK(got[6] == 256 * 16 && got[7] == -256 * 16, "16-bit signed stereo: %d %d", got[6], got[7]);
        }
        for (i = 0; i < GUARD; i++) if (other[i] != 0x5A || other[GUARD + 4096 * 4 + i] != 0x5A) break;
        CHECK(i == GUARD, "the small buffer's bounds");
        CHECK(dsd_attach(other + GUARD, 4096, 11025, 5, 65537, now) == W98SB_DS_ERR_FORMAT, "a gain above 24 dB");
        CHECK(dsd_attach(other + GUARD, 4096, 11025, 201, 4096, now) == W98SB_DS_ERR_FORMAT, "a lead above 200 ms");
        CHECK(dsd_attached(), "a refused attach leaves the attached buffer");
        dsd_detach(W98SB_DS_WHY_HELPER, 1);
    }

    /* the largest buffer at the highest rate: 262144 frames, 100000 Hz, written right round */
    {
        u8 *m = malloc(DSD_MAX_FRAMES * 4 + 2 * GUARD);
        static u8 ch[1024];
        u32 f = 0, f0 = st.frames;
        memset(m, 0x5A, DSD_MAX_FRAMES * 4 + 2 * GUARD);
        memset(ch, 0x11, sizeof ch);
        CHECK(dsd_attach(m + GUARD, DSD_MAX_FRAMES, 100000, 5, 4096, now) == W98SB_DS_OK, "262144 frames at 100000 Hz");
        CHECK(dsd_attach(m + GUARD, DSD_MAX_FRAMES * 2, 100000, 5, 4096, now) == W98SB_DS_ERR_FORMAT, "a buffer too large");
        for (i = 0; i < 4000; i++) {            /* 4 s: one and a half times round */
            now += MS(1);
            f += 100;
            dsd_pair(now - 20, (f % DSD_MAX_FRAMES) * 4, ((f + 1000) % DSD_MAX_FRAMES) * 4, now);
            dsd_pcm(W98SB_PCM_16BIT | W98SB_PCM_STEREO | W98SB_PCM_SIGNED, 100000, now, ch, 400);
            dsd_tick(now);
        }
        CHECK(st.state == W98SB_DS_ON && st.lost == 0 && st.frames - f0 == 400000, "the large buffer: lost %u of %u", st.lost, st.frames - f0);
        for (i = 0; i < GUARD; i++) if (m[i] != 0x5A || m[GUARD + DSD_MAX_FRAMES * 4 + i] != 0x5A) break;
        CHECK(i == GUARD, "the large buffer's bounds");
        dsd_detach(W98SB_DS_WHY_HELPER, 1);
        free(m);
    }

    /* formats and levels: 8-bit unsigned mono, 16-bit unsigned stereo, the mixer, the gain, the limiter */
    start(0);
    run(100, 0, 0);                             /* pairs come, the counter stream runs */
    dsd_detach(W98SB_DS_WHY_HELPER, 1);
    CHECK(dsd_attach(buf, FRAMES, RATE, 5, 4096, now) == W98SB_DS_OK, "attach again");
    pair_t = now; helper_run();
    one[0] = 0xFF;
    CHECK(dsd_pcm(0, RATE, now, one, 1), "8-bit mono");
    one[0] = 0x00; one[1] = 0x00; one[2] = 0xFF; one[3] = 0x9F;
    CHECK(dsd_pcm(W98SB_PCM_16BIT | W98SB_PCM_STEREO, RATE, now, one, 4), "16-bit unsigned stereo");
    mixer[0x30] = 0xF0;                         /* master left 2 dB down */
    one[0] = 0x00; one[1] = 0x20;
    CHECK(dsd_pcm(W98SB_PCM_16BIT | W98SB_PCM_SIGNED, RATE, now, one, 2), "16-bit mono");
    {
        s16 got[6];
        u32 k = 0;
        for (i = 0; i < FRAMES && k < 6; i++) {
            s16 *p = (s16 *)(buf + i * 4);
            if (p[0] || p[1]) { got[k++] = p[0]; got[k++] = p[1]; }
        }
        CHECK(k == 6, "three frames written (%u samples found)", k);
        /* 127 * 256 = 32512 is above the knee: 24576 + 8191 * 7936 / 16127 */
        CHECK(got[0] == 28606 && got[1] == 28606, "8-bit FFh: %d %d", got[0], got[1]);
        /* 0000h unsigned is -32768: limited; 9FFFh unsigned is 1FFFh */
        CHECK(got[2] < -28000 && got[2] > -32768 && got[3] == 0x1FFF, "16-bit unsigned: %d %d", got[2], got[3]);
        CHECK(got[4] == (0x2000 * 26029 >> 15) && got[5] == 0x2000, "the master's left step: %d %d", got[4], got[5]);
        CHECK(st.limited == 3, "limited %u samples", st.limited);
    }
    guards("formats");

    /* a make-up gain of 12 dB: a quiet sample is four times as loud */
    dsd_detach(W98SB_DS_WHY_HELPER, 1);
    CHECK(st.state == W98SB_DS_OFF && st.why == W98SB_DS_WHY_HELPER, "detached");
    mixer[0x30] = 0xF8;
    CHECK(dsd_attach(buf, FRAMES, RATE, 5, 16306, now) == W98SB_DS_OK, "attach with gain");
    pair_t = now; helper_run();
    one[0] = 0x00; one[1] = 0x04;
    dsd_pcm(W98SB_PCM_16BIT | W98SB_PCM_SIGNED, RATE, now, one, 2);
    for (i = 0; i < FRAMES; i++) if (*(s16 *)(buf + i * 4)) break;
    CHECK(i < FRAMES && *(s16 *)(buf + i * 4) == (0x400 * 16306 >> 12), "gain: %d", i < FRAMES ? *(s16 *)(buf + i * 4) : 0);

    /* ---- the automatic lead (docs/design.md section 14). The write cursor is 10 ms ahead of the play
       cursor here, so with a lead of 5 ms a piece that comes more than 15 ms late leaves a gap. */
    {
        u32 ms1 = RATE / 1000u, g, l, sil;
        /* a poll every ms with a hole of 25 ms every 100 ms (a program that holds interrupts off):
           the fourth piece that begins behind the write cursor makes the lead grow by the 20 ms that were missing there
           and 2 more, and neither a gap nor a frame between the cursors follows */
        start(0);
        dsd_lead_max(40, now);
        CHECK(st.lead_limit == 40 * RATE / 1000 && st.lead == lead, "the limit %u, the lead %u", st.lead_limit, st.lead);
        run_holes(1000, 100, 25);
        g = st.gaps;
        CHECK(g == 3 && st.lead_ups == 1, "holes of 25 ms: %u gaps, grown %u times in the first second", g, st.lead_ups);
        CHECK(st.lead >= 25 * ms1 && st.lead <= 29 * ms1, "holes of 25 ms: the lead is %u frames (27 ms would be %u)", st.lead, 27 * ms1);
        steps = 0; max_silence = cur_silence = 0; n = st.drops + st.dups; sil = st.unsafe;
        run_holes(20000, 100, 25);
        CHECK(st.unsafe == sil, "and nothing is written between the cursors any more (%u frames)", st.unsafe - sil);
        CHECK(st.lead_downs == 0, "the lead stays while the pieces need it");
        run_holes(100000, 100, 25);
        CHECK(st.unsafe == sil && st.lead_downs == 0 && st.lead_ups == 1, "also after two minutes: %u frames, %u steps down, grown %u times",
              st.unsafe - sil, st.lead_downs, st.lead_ups);
        CHECK(st.gaps == g && st.resyncs == 0 && steps == st.drops + st.dups - n, "then 20 s without a gap: gaps %u resyncs %u steps %u",
              st.gaps - g, st.resyncs, steps);
        CHECK(max_silence == 0, "and without silence (%u frames)", max_silence);
        guards("automatic lead");
        /* calm again (a poll every ms): a step down every 30 s, taken out frame by frame, back to 5 ms */
        l = st.lead;
        steps = 0; max_silence = cur_silence = 0; n = st.drops + st.dups;
        run(900000, 0, 0);
        CHECK(st.lead == lead && st.lead_downs >= 21 && st.lead_downs <= 25, "calm for 15 min: the lead is %u again, %u steps down",
              st.lead, st.lead_downs);
        CHECK(st.gaps == g && st.resyncs == 0 && max_silence == 0 && steps == st.drops + st.dups - n,
              "coming down: gaps %u resyncs %u silence %u, %u steps in the sound for %u frames left out or repeated", st.gaps - g,
              st.resyncs, max_silence, steps, st.drops + st.dups - n);

        /* a game whose handler waits for the retrace with interrupts off in every frame: 20 ms without a poll in
           every 25. The pieces are 21 ms long: 6 ms of each come too late and 10 lie between the cursors, until the
           fourth makes the lead 23 ms. It stays, and nothing is written behind the write cursor again */
        start(0);
        dsd_lead_max(40, now);
        run_holes(200, 25, 20);
        CHECK(st.gaps == 3 && st.lead_ups == 1 && st.lead >= 22 * ms1 && st.lead <= 24 * ms1,
              "20 ms of every 25 without a poll: gaps %u, grown %u times to %u frames (23 ms is %u)", st.gaps, st.lead_ups, st.lead, 23 * ms1);
        sil = st.unsafe; steps = 0; n = st.drops + st.dups; g = st.gaps;
        run_holes(120000, 25, 20);
        CHECK(st.unsafe == sil && st.gaps == g && st.resyncs == 0 && st.lead_ups == 1 && st.lead_downs == 0 && steps == st.drops + st.dups - n,
              "then two minutes: %u frames between the cursors, gaps %u resyncs %u, grown %u, down %u", st.unsafe - sil, st.gaps - g,
              st.resyncs, st.lead_ups, st.lead_downs);
        /* a game that polls every millisecond keeps the lead it was given, hiccups of 8 ms every 5 s or not */
        start(0);
        dsd_lead_max(40, now);
        for (i = 0; i < 12; i++) run(5000, 2500, 8);
        CHECK(st.lead == lead && st.lead_ups == 0 && st.gaps == 0, "a poll every ms: the lead stays %u (grown %u times)", st.lead, st.lead_ups);
        /* so does one whose own timer makes pieces of 9 ms (Doom, Duke Nukem 3D on a real PC): they begin 4 ms
           behind the write cursor, which is 10 ms ahead of the play cursor, and that is let pass */
        start(0);
        dsd_lead_max(40, now);
        run_holes(60000, 9, 8);
        CHECK(st.lead == lead && st.lead_ups == 0 && st.gaps == 0 && st.unsafe > 0, "pieces of 9 ms: the lead stays %u (grown %u times)",
              st.lead, st.lead_ups);
        /* pieces of 12 ms begin 7 ms behind it: the lead grows to cover them */
        start(0);
        dsd_lead_max(40, now);
        run_holes(1000, 12, 11);
        CHECK(st.lead_ups == 1 && st.lead >= 13 * ms1 && st.lead <= 15 * ms1, "pieces of 12 ms: grown %u times to %u frames", st.lead_ups, st.lead);

        /* sound in pieces of 30 ms, each with the time-out (a program that runs the timer itself): the lead
           becomes what the pieces give, and they lie end to end instead of each being a new start */
        start(0);
        dsd_lead_max(40, now);
        run_period(1000, 30);
        CHECK(st.lead_ups == 1 && st.resyncs == 2 && st.gaps == 0, "pieces of 30 ms: grown %u times, resyncs %u gaps %u", st.lead_ups,
              st.resyncs, st.gaps);
        CHECK(st.lead >= 31 * ms1 && st.lead <= 33 * ms1, "pieces of 30 ms: the lead is %u frames (%u is 32 ms)", st.lead, 32 * ms1);
        steps = 0; max_silence = cur_silence = 0; n = st.drops + st.dups;
        run_period(20000, 30);
        CHECK(st.resyncs == 2 && st.gaps == 0 && max_silence == 0 && steps == st.drops + st.dups - n,
              "pieces of 30 ms for 20 s: resyncs %u gaps %u silence %u steps %u", st.resyncs, st.gaps, max_silence, steps);
        /* pieces longer than the limit: started anew each time, as without the automatic */
        start(0);
        dsd_lead_max(20, now);
        run_period(3000, 30);
        CHECK(st.lead == lead && st.lead_ups == 0 && st.resyncs > 50, "pieces beyond the limit: lead %u, resyncs %u", st.lead, st.resyncs);

        /* late polls now and then are hiccups: three within 2 s, and three more 3 s later, change nothing */
        start(0);
        dsd_lead_max(40, now);
        run(1000, 500, 54); run(500, 100, 54); run(500, 100, 54);
        run(3000, 0, 0);
        run(500, 100, 54); run(500, 100, 54); run(500, 100, 54);
        CHECK(st.gaps == 6 && st.lead_ups == 0 && st.lead == lead, "two times three hiccups: gaps %u, grown %u times", st.gaps, st.lead_ups);
        /* a fourth within the 2 s: it grows, to the limit when more is missing than that */
        run(300, 100, 54);
        CHECK(st.lead_ups == 1 && st.lead == st.lead_limit && st.lead_top == st.lead_limit, "four within 2 s: grown %u times to %u (limit %u)",
              st.lead_ups, st.lead, st.lead_limit);
        /* one long first piece (a stream that starts late) is no reason either */
        start(0);
        dsd_lead_max(40, now);
        now += MS(30); card_run(); helper_run(); poll(1);
        run(2000, 0, 0);
        CHECK(st.lead == lead && st.lead_ups == 0 && st.resyncs == 1, "one long piece: lead %u, grown %u, resyncs %u", st.lead,
              st.lead_ups, st.resyncs);

        /* holes longer than the limit covers: the lead is at the limit and the gaps go on (the helper's cue to fall back) */
        start(0);
        dsd_lead_max(20, now);
        run_holes(3000, 200, 80);
        g = st.gaps;
        run_holes(3000, 200, 80);
        CHECK(st.lead == 20 * RATE / 1000 && st.gaps >= g + 14, "beyond the limit: lead %u, %u more gaps in 3 s", st.lead, st.gaps - g);
        guards("beyond the limit");

        /* without the call the lead stays whatever comes (the fixed lead, and every test above) */
        start(0);
        run_holes(3000, 100, 25);
        CHECK(st.lead == lead && st.lead_ups == 0 && st.gaps >= 29, "no limit given: the lead stays %u (%u gaps)", st.lead, st.gaps);

        /* a new buffer goes on with what the last one had reached, less the calm time since; another rate too */
        start(0);
        dsd_lead_max(40, now);
        run_holes(1000, 100, 25);
        l = st.lead;
        CHECK(l > lead, "grown to %u", l);
        dsd_detach(W98SB_DS_WHY_HELPER, 1);
        now += MS(1000);
        CHECK(dsd_attach(buf, FRAMES, RATE, 5, 4096, now) == W98SB_DS_OK, "attach again");
        CHECK(st.lead == lead, "a new buffer starts with the lead it is given");
        dsd_lead_max(40, now);
        CHECK(st.lead + 1 >= l && st.lead <= l + 1, "and takes up %u frames again (%u)", l, st.lead);
        dsd_detach(W98SB_DS_WHY_HELPER, 1);
        now += MS(95000);
        CHECK(dsd_attach(buf, FRAMES, 11025, 5, 4096, now) == W98SB_DS_OK, "attach at another rate");
        dsd_lead_max(40, now);
        sil = (l * 1000u / RATE - 3u) * 11025u / 1000u;
        CHECK(st.lead + 12 >= sil && st.lead <= sil + 12, "95 s later at 11025 Hz: %u frames (three steps down: about %u)", st.lead, sil);
        dsd_detach(W98SB_DS_WHY_HELPER, 1);
        dsd_init(&st, mixer);
        CHECK(dsd_attach(buf, FRAMES, RATE, 5, 4096, now) == W98SB_DS_OK, "attach after init");
        dsd_lead_max(40, now);
        CHECK(st.lead == lead, "init forgets what was reached");
        run_holes(1000, 100, 25);
        CHECK(st.lead > lead, "grown again");
        dsd_detach(W98SB_DS_WHY_HELPER, 1);
        dsd_forget();
        CHECK(dsd_attach(buf, FRAMES, RATE, 5, 4096, now) == W98SB_DS_OK, "attach for another program");
        dsd_lead_max(40, now);
        CHECK(st.lead == lead, "another program starts with the lead it is given");
        dsd_detach(W98SB_DS_WHY_HELPER, 1);
    }

    if (fails) { printf("test_direct: %d checks FAILED\n", fails); return 1; }
    puts("test_direct: all checks pass");
    return 0;
}
