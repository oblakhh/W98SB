/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * test_timerfix.c - host test of win98/core/timerfix.c (docs/design.md
 * section 15, "The timer fix"): the instructions that count as a control
 * word for the timer's counter 0, and a model of VTD's books beside a chip
 * that is started anew, with the hooks' arithmetic keeping the time right.
 */
#include <stdio.h>
#include "timerfix.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static void test_decode(void)
{
    static const u8 imm[] = { 0xE6, 0x43 }, immw[] = { 0xE7, 0x43 }, dx[] = { 0xEE, 0x90 }, dxw[] = { 0x66, 0xEF, 0x90 },
                    other[] = { 0xE6, 0x40 }, in[] = { 0xE4, 0x43 }, pre[] = { 0x2E, 0x66, 0x67, 0xF3, 0xEE, 0 },
                    pre5[] = { 0x2E, 0x66, 0x67, 0xF3, 0x26, 0xEE }, outs[] = { 0xF3, 0x6E, 0x43 };
    CHECK(tfx_out43(imm, 0, 0x34) == 1, "out 43h, al with 34h");
    CHECK(tfx_out43(imm, 0, 0x36) == 1, "36h: mode 3");
    CHECK(tfx_out43(immw, 0, 0x34) == 1, "out 43h, ax");
    CHECK(tfx_out43(dx, 0x43, 0x34) == 1, "out dx, al");
    CHECK(tfx_out43(dx, 0x10043, 0x34) == 1, "only DX counts, not EDX's upper half");
    CHECK(tfx_out43(dxw, 0x43, 0x34) == 1, "out dx, eax with a prefix");
    CHECK(tfx_out43(pre, 0x43, 0x34) == 1, "four prefixes");
    CHECK(tfx_out43(pre5, 0x43, 0x34) == 0, "five prefixes are not read");
    CHECK(tfx_out43(dx, 0x40, 0x34) == 0, "port 40h");
    CHECK(tfx_out43(other, 0, 0x34) == 0, "out 40h, al");
    CHECK(tfx_out43(in, 0, 0x34) == 0, "in al, 43h");
    CHECK(tfx_out43(outs, 0x43, 0x34) == 0, "string output");
    CHECK(tfx_out43(imm, 0, 0x00) == 0, "the latch command");
    CHECK(tfx_out43(imm, 0, 0xB6) == 0, "counter 2");
    CHECK(tfx_out43(imm, 0, 0xC2) == 0, "read-back");
    CHECK(tfx_out43(imm, 0, 0x30) == 2, "counter 0, mode 0");
    CHECK(tfx_out43(imm, 0, 0x3C) == 1 && tfx_out43(imm, 0, 0x3E) == 1, "modes 6 and 7 are 2 and 3 to the chip");
    CHECK(tfx_out43(imm, 0, 0x32) == 2 && tfx_out43(imm, 0, 0x38) == 2 && tfx_out43(imm, 0, 0x3A) == 2, "modes 1, 4, 5");
    CHECK(tfx_out43(imm, 0, 0x14) == 1, "one byte, mode 2");
}

/* A chip in mode 2 and VTD's books (design.md section 15): at IRQ 0 VTD
 * credits the period it believes has ended and takes the count it wrote last
 * as the next. A start anew ends nothing for VTD. Its reading of the time
 * takes a counter above the lowest one seen for a period that is over. */
static u64 true_t;              /* ticks */
static u32 left, cr;            /* the chip: what is left of its period, the count it loads next */
static struct tfx_vtd vtd;
static u32 irqs, masked;        /* IRQ 0s that wait, interrupts are off */

static void irq0(void)
{
    if (!irqs || masked) return;
    irqs = 0;                   /* the interrupt controller keeps one */
    vtd.base += vtd.period; vtd.period = vtd.seen = vtd.next;
}
static void run(u32 ticks)
{
    while (ticks) {
        u32 n = ticks < left ? ticks : left;
        true_t += n; left -= n; ticks -= n;
        if (!left) { left = cr; irqs++; irq0(); }
    }
}
static u64 vtd_now(void)
{
    u32 c = left > vtd.seen ? 0 : left;
    vtd.seen = c;
    return vtd.base + vtd.period - c;
}
/* the hook's reading of the time, before the rule that it never steps back */
static u64 now(struct tfx *t)
{
    u64 raw = vtd_now();
    return tfx_open(t, vtd.base) ? tfx_chip_time(t, left) : tfx_real_time(t, raw);
}
/* the program writes a count with a control word: the chip starts, then VTD writes it too */
static void start(struct tfx *t, u32 count, int ended)
{
    tfx_start(t, &vtd, left, count, ended);
    left = cr = count;
    masked = 0; irq0();         /* VTD waits with interrupts on before it writes */
    vtd.next = count;
}

#define NEAR(t) do { u64 v_ = now(t); CHECK(v_ == true_t, "line %d: the time is %ld ticks off", __LINE__, (long)(v_ - true_t)); } while (0)

static void books(u32 count)
{
    true_t = 0; irqs = masked = 0;
    left = cr = count;
    vtd.base = 0; vtd.period = vtd.next = vtd.seen = count;
}

/* The time is right at every moment, the one between a start and VTD's next
 * IRQ 0 included: a driver that waits for 50 us then must not wait 55 ms. */
static void test_books(void)
{
    struct tfx t = { 0 };
    u64 sys = 0, given = 0, k;
    u32 frame, i, ms;
    books(6300);
    for (frame = 0; frame < 2000; frame++) {
        run(6300); run(6300); run(100);
        NEAR(&t);
        /* the program writes FFFEh with a control word, waits, and writes 6300 with one: two starts */
        start(&t, 0xFFFE, 0);
        NEAR(&t);
        run(60); NEAR(&t);
        if (frame % 3 == 0) { run(20000); NEAR(&t); }
        run(3000 + frame % 9000);
        start(&t, 6300, 0);
        NEAR(&t);
        for (i = 0; i < 4; i++) {
            run(1500);
            NEAR(&t);
            k = now(&t);
            /* what VTD hands on, from its own reading, and what comes out */
            ms = vtd_now() > given ? (u32)((vtd_now() - given) / TFX_MS) : 0;
            given += (u64)ms * TFX_MS;
            sys += tfx_clock_ms(&t, ms, tfx_open(&t, vtd.base) ? given - k : t.err);
            CHECK(sys * TFX_MS < true_t + 3 * TFX_MS, "frame %u: the millisecond clock is ahead, %lu of %lu", frame,
                  (unsigned long)sys, (unsigned long)(true_t / TFX_MS));
        }
    }
    CHECK(sys * TFX_MS + 20 * TFX_MS > true_t, "the millisecond clock made %lu ms of %lu", (unsigned long)sys,
          (unsigned long)(true_t / TFX_MS));
    CHECK(vtd_now() > true_t ? vtd_now() - true_t > 1000000 : true_t - vtd_now() > 1000000, "the model's VTD kept time by itself");
}

/* a period that ends with interrupts off, before the start and after it */
static void test_masked(void)
{
    struct tfx t = { 0 };
    u32 i;
    books(6300);
    for (i = 0; i < 500; i++) {
        run(1000 + i); NEAR(&t);
        masked = 1;
        run(left + 5);                          /* over, its IRQ 0 waits: the hook has seen it end */
        start(&t, 0xFFFE, 1);
        NEAR(&t);
        run(700); NEAR(&t);
        start(&t, 6300, 0); NEAR(&t);
        run(700); NEAR(&t);
        run(6300); NEAR(&t);
        start(&t, 2000, 0); NEAR(&t);
        masked = 1;
        run(1990); NEAR(&t);
        run(20); CHECK(now(&t) + 20 >= true_t && now(&t) <= true_t, "between a period's end and its IRQ 0");
        masked = 0; irq0(); NEAR(&t);
        start(&t, 6300, 0);
    }
}

/* VTD far ahead: milliseconds are only kept back as they come, and the sum agrees at the end */
static void test_ahead(void)
{
    struct tfx t = { 0 };
    struct tfx_vtd v = { 0, 0, 0, 0xFFFF };
    u32 i, sum = 0;
    tfx_start(&t, &v, 60000, 6300, 0);          /* 45 ms */
    CHECK(tfx_ahead_ms(&t) == 45, "ahead %d ms", (int)tfx_ahead_ms(&t));
    for (i = 0; i < 100; i++) sum += tfx_clock_ms(&t, 1, t.err);
    CHECK(sum == 55, "100 ms less 45 are 55, not %u", sum);
    tfx_start(&t, &v, 100, 0xFFFE, 0);          /* 54.8 ms the other way: 9.8 ms behind in all */
    CHECK(tfx_ahead_ms(&t) == -9, "behind %d ms", (int)tfx_ahead_ms(&t));
    CHECK(tfx_clock_ms(&t, 1, t.err) == 1 + TFX_ADD_MAX, "at most %u ms are added at a time", TFX_ADD_MAX);
    for (i = 0, sum = 0; i < 19; i++) sum += tfx_clock_ms(&t, 1, t.err);
    CHECK(sum == 19 + 54 - TFX_ADD_MAX, "the 45 ms kept back and the 9 it is behind come back: %u", sum);
    CHECK(tfx_clock_ms(&t, 1, t.err) == 1, "and no more");
}

/* where the instruction's bytes may be read, the clock's sum at its edges, the time of day's steps */
static void test_edges(void)
{
    struct tfx t = { 0 };
    struct tfx_vtd b = { 0, 0, 0, 0xFFFF };
    u64 v;
    CHECK(tfx_code_ok(0, 5) && !tfx_code_ok(1, 5) && !tfx_code_ok(0, 4) && !tfx_code_ok(0, 0), "a segment of six bytes");
    CHECK(tfx_code_ok(0xFFFA, 0xFFFF) && !tfx_code_ok(0xFFFB, 0xFFFF), "the end of 64 KB");
    CHECK(tfx_code_ok(0xFFFFFFFAu, 0xFFFFFFFFu) && !tfx_code_ok(0xFFFFFFFBu, 0xFFFFFFFFu), "the end of 4 GB");
    CHECK(!tfx_code_ok(0x12345, 0xFFFF), "an EIP beyond the limit");
    /* VTD's clock passes 2^32 ticks (an hour) and the sum is negative */
    tfx_start(&t, &b, 100, 0xFFFE, 0);
    v = tfx_give(&t, tfx_real_time(&t, 0xFFFFFF00u));
    CHECK(v == 0xFFFFFF00ull + 65434, "behind: the time is later, %lx", (unsigned long)v);
    v = tfx_give(&t, tfx_real_time(&t, 0x100000100ull));
    CHECK(v == 0x100000100ull + 65434, "across the hour");
    CHECK(tfx_ahead_ms(&t) == -54, "%d ms", (int)tfx_ahead_ms(&t));
    CHECK(tfx_give(&t, tfx_real_time(&t, 0x100000000ull)) == v && t.held == 1, "a step back is not given");
    CHECK(tfx_clock_ms(&t, 0, t.err) == TFX_ADD_MAX, "milliseconds are added to a report of none");
    tfx_start(&t, &b, 0xFFFE, 1193, 0); tfx_start(&t, &b, 0xFFFE, 1193, 0); tfx_start(&t, &b, 0xFFFE, 1193, 0);
    CHECK(tfx_clock_ms(&t, 3, t.err) == 0 && tfx_clock_ms(&t, 0, t.err) == 0, "no more is kept back than came");
    CHECK(tfx_tod_step(999, 0) == 0 && tfx_tod_step(-999, 0) == 0, "below a second the time of day is left");
    CHECK(tfx_tod_step(1000, 0) == 1000 && tfx_tod_step(-1500, 0) == -1500, "a second and more");
    CHECK(tfx_tod_step(63000, 62000) == 1000 && tfx_tod_step(63000, 63000) == 0, "only what is not done yet");
    CHECK(tfx_tod_step(63000, 0) == TFX_TOD_MAX && tfx_tod_step(-63000, 0) == -TFX_TOD_MAX, "five seconds at a time");
}

/* The chip's start with parts of a tick (1/256 here): a counter is latched at
 * any moment of a tick, the new count loads at a tick after a part of its own.
 * What is left of it and the lag measured the VxD's way keep the sum to a
 * tick, over an hour of a game that starts the chip 200 times a second. */
static void test_left(void)
{
    struct tfx t = { 0 };
    u64 at = 0, edge = 0;               /* 1/256 ticks: the time, and the end of the running period */
    s32 sum = 0, lag = TFX_TICK;
    u64 err = 0;
    u32 i, n = 0, count = 6300, rnd = 1, c, took, r, left0;
    s32 worst = 0, off;
    edge = (u64)count * 256;
    for (i = 0; i < 720000; i++) {
        rnd = rnd * 1103515245u + 12345u; r = rnd >> 16;
        at += 200000 + r % 1000000;                         /* 3 to 18 ms on */
        while (edge <= at) edge += (u64)count * 256;
        if (edge - at < 120u * 256u) at = edge + 1, edge += (u64)count * 256;
        c = (u32)((edge - at + 255) / 256);                 /* the counter: ticks that have begun */
        took = 1100 + r % 300;                              /* 4.3 to 5.5 ticks to the last byte */
        left0 = (u32)(edge - at) - took;                    /* what was really left then */
        at += took;
        count = i & 1 ? 6300 : 0xFFFE;
        /* loaded at the next tick, and a reload comes a tick after the count of 1 */
        edge = ((at >> 8) + 1) * 256 + (u64)count * 256;
        off = (s32)(u32)(edge - at);                        /* the new period as it really is */
        err += (u64)(s32)(left0 - (u32)off);
        c = tfx_left(&t, c, took << 8, lag);
        t.err += (u64)(s32)(c - count);
        if (n < 256) {                                      /* a reading some 10 ticks later */
            u32 e = 2560 + r % 256, c2 = (u32)((edge - at - e + 255) / 256);
            sum += tfx_lag(count, c2, e << 8);
            if (++n == 256) lag = sum / 256;
        }
        off = (s32)(u32)(t.err - (u64)((long long)err / 256));
        if (off < 0) off = -off;
        if (off > worst) worst = off;
    }
    CHECK(lag > (s32)TFX_TICK * 9 / 10 && lag < (s32)TFX_TICK * 11 / 10, "the lag measured is %ld/65536", (long)lag);
    CHECK(worst < 90000, "the sum is up to %ld ticks off in an hour (75 ms are 89500)", (long)worst);
    t.part = 0;
    CHECK(tfx_left(&t, 2, 5u * TFX_TICK, 0) == 0 && t.part == 0, "never less than nothing left");
    CHECK(tfx_left(&t, 100, TFX_TICK / 2, 0) == 99 && tfx_left(&t, 100, TFX_TICK / 2, 0) == 100, "half a tick is kept for the next start");
    CHECK(tfx_left(&t, 100, 0, -(s32)TFX_TICK) == 101, "a lag below nothing");
}

/* Windows' time of day: read in whole ticks of 54.925 ms cut to 10 ms, set in
 * whole ticks (design.md section 15, "How well the clock is kept"). */
#define WT 549254ull                    /* a tick in 100 ns */
static u64 win_t;                       /* what Windows counts, 100 ns */
static u64 win_read(void) { return win_t / WT * WT / 100000 * 100000; }
static void win_set(u64 v) { win_t = v / WT * WT + win_t % WT; }

static void test_tod(void)
{
    u32 pass, i, rnd = 7;
    for (pass = 0; pass < 5; pass++) {
        s32 ahead = 0, done = 0, step, left_ms, f0; long long us = 0;
        u32 n = 0;
        u64 real = 1000000000000ull, t0, t1;     /* a day and more, so that nothing falls below 0 */
        win_t = real;
        for (i = 0; i < 4000; i++) {
            /* a second and a bit, of which VTD loses 44 or 1400 ms, or gains 44. In the last two
               runs Windows holds the helper off in each step, for 250 and 400 ms */
            u32 ms, gap, lose = pass == 1 ? 1400 : 44;
            rnd = rnd * 1103515245u + 12345u; ms = 1000 + (rnd >> 16) % 30;
            real += ms * 10000ull;
            if (pass == 2) { ahead += 44; win_t += (ms + 44) * 10000ull; }
            else { ahead -= (s32)lose; win_t += ms * 10000ull; win_t -= lose * 10000ull; }
            step = tfx_tod_step(ahead, done);
            if (!step) continue;
            n++;
            t0 = win_read();
            gap = (rnd >> 8) % 3000 + (pass == 3 ? 2500000u : pass == 4 ? 4000000u : 0u);
            win_t += gap; real += gap;                                  /* up to 0.3 ms between the calls */
            f0 = ahead;
            if (pass > 2) { ahead -= (s32)(gap / 10000 / 22); win_t -= gap / 10000 / 22 * 10000ull; }   /* VTD loses then, too */
            win_set(t0 - (u64)((long long)step * 10000));
            t1 = win_read();
            us += tfx_tod_moved(step, t0, t1, gap / 10) + (ahead - f0) * 1000;
            done = (s32)(us / 1000);
        }
        /* what is not done yet is known, the rest must be right */
        left_ms = (s32)((long long)(win_t - real) / 10000) - (ahead - done);
        /* the cut to 10 ms leaves some tenths of a millisecond a step. Counting the steps as asked
           for loses 20 to 50 ms each. */
        CHECK(left_ms > -400 - (s32)n && left_ms < 400 + (s32)n, "run %u: the clock is %ld ms off after %u steps", pass,
              (long)left_ms, n);
    }
    CHECK(tfx_tod_moved(-1000, 0, 9800000, 0) == -980000, "980 ms of 1000");
    CHECK(tfx_tod_moved(1000, 20000000, 10000000, 1000) == 1001000, "the time in between counts");
    CHECK(tfx_tod_moved(-1000, 0, 36000000000ull, 0) == -1000000, "an hour: somebody set the clock");
    CHECK(tfx_tod_moved(1000, 100000000, 97000000, 0) == 1000000, "300 ms instead of a second: not ours");
}

int main(void)
{
    test_left();
    test_tod();
    test_decode();
    test_edges();
    test_books();
    test_masked();
    test_ahead();
    if (fails) { printf("test_timerfix: %d check(s) failed\n", fails); return 1; }
    puts("test_timerfix: all checks pass");
    return 0;
}
