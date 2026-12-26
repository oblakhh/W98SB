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

/* A chip in mode 2 and VTD's books (design.md section 15): at each end of a
 * period VTD credits the period it believes has ended and takes the count
 * it wrote last as the next. A start anew ends nothing for VTD. */
static u64 true_t, vtd_t;       /* ticks */
static u32 left, period, believed, next;

static void run(u32 ticks)
{
    while (ticks) {
        u32 n = ticks < left ? ticks : left;
        true_t += n; left -= n; ticks -= n;
        if (!left) { vtd_t += believed; believed = next; left = period = next; }
    }
}
static u64 vtd_now(void) { return vtd_t + (believed - left); }

static void test_books(void)
{
    struct tfx t = { 0 };
    u64 sys = 0, got, lastgot = 0;
    u32 frame, i, ms, vtd_ms = 0;
    left = period = believed = next = 6300;
    for (frame = 0; frame < 2000; frame++) {
        run(6300); run(6300); run(100);
        /* the program writes FFFEh with a control word, waits, and writes 6300 with one: two starts */
        tfx_start(&t, left, 0xFFFE); left = period = next = 0xFFFE;
        run(3000 + frame % 9000);
        tfx_start(&t, left, 6300); left = period = next = 6300;
        for (i = 0; i < 4; i++) {
            run(1500);
            got = tfx_real_time(&t, vtd_now());
            CHECK(got >= lastgot, "the time stepped back in frame %u", frame);
            lastgot = got;
            ms = (u32)(vtd_now() / TFX_MS) - vtd_ms;        /* what VTD reports */
            vtd_ms += ms;
            sys += tfx_clock_ms(&t, ms);
        }
    }
    run(6300);
    got = tfx_real_time(&t, vtd_now());
    CHECK(got >= true_t ? got - true_t <= 6300 : true_t - got <= 6300, "the time is %ld ticks off", (long)(got - true_t));
    sys += tfx_clock_ms(&t, (u32)(vtd_now() / TFX_MS) - vtd_ms);
    CHECK(sys * TFX_MS + 20 * TFX_MS > true_t && sys * TFX_MS < true_t + 20 * TFX_MS, "the millisecond clock made %lu ms of %lu",
          (unsigned long)sys, (unsigned long)(true_t / TFX_MS));
    CHECK(vtd_now() > true_t ? vtd_now() - true_t > 1000000 : true_t - vtd_now() > 1000000, "the model's VTD kept time by itself");
    CHECK(t.ms_in > 1000, "milliseconds added: %u", t.ms_in);
}

/* VTD far ahead: milliseconds are only kept back as they come, and the sum agrees at the end */
static void test_ahead(void)
{
    struct tfx t = { 0 };
    u32 i, sum = 0;
    tfx_start(&t, 60000, 6300);                 /* 45 ms */
    CHECK(tfx_ahead_ms(&t) == 45, "ahead %d ms", (int)tfx_ahead_ms(&t));
    for (i = 0; i < 100; i++) sum += tfx_clock_ms(&t, 1);
    CHECK(sum == 55, "100 ms less 45 are 55, not %u", sum);
    tfx_start(&t, 100, 0xFFFE);                 /* 54.8 ms the other way: 9.8 ms behind in all */
    CHECK(tfx_ahead_ms(&t) == -9, "behind %d ms", (int)tfx_ahead_ms(&t));
    CHECK(tfx_clock_ms(&t, 1) == 1 + TFX_ADD_MAX, "at most %u ms are added at a time", TFX_ADD_MAX);
    for (i = 0, sum = 0; i < 19; i++) sum += tfx_clock_ms(&t, 1);
    CHECK(sum == 19 + 54 - TFX_ADD_MAX, "the 45 ms kept back and the 9 it is behind come back: %u", sum);
    CHECK(tfx_clock_ms(&t, 1) == 1, "and no more");
}

/* where the instruction's bytes may be read, the clock's sum at its edges, the time of day's steps */
static void test_edges(void)
{
    struct tfx t = { 0 };
    u64 v;
    CHECK(tfx_code_ok(0, 5) && !tfx_code_ok(1, 5) && !tfx_code_ok(0, 4) && !tfx_code_ok(0, 0), "a segment of six bytes");
    CHECK(tfx_code_ok(0xFFFA, 0xFFFF) && !tfx_code_ok(0xFFFB, 0xFFFF), "the end of 64 KB");
    CHECK(tfx_code_ok(0xFFFFFFFAu, 0xFFFFFFFFu) && !tfx_code_ok(0xFFFFFFFBu, 0xFFFFFFFFu), "the end of 4 GB");
    CHECK(!tfx_code_ok(0x12345, 0xFFFF), "an EIP beyond the limit");
    /* VTD's clock passes 2^32 ticks (an hour) and the sum is negative */
    tfx_start(&t, 100, 0xFFFE);
    v = tfx_real_time(&t, 0xFFFFFF00u);
    CHECK(v == 0xFFFFFF00ull + 65434, "behind: the time is later, %lx", (unsigned long)v);
    v = tfx_real_time(&t, 0x100000100ull);
    CHECK(v == 0x100000100ull + 65434, "across the hour");
    CHECK(tfx_ahead_ms(&t) == -54, "%d ms", (int)tfx_ahead_ms(&t));
    CHECK(tfx_real_time(&t, 0x100000000ull) == v && t.held == 1, "a step back is not given");
    CHECK(tfx_clock_ms(&t, 0) == TFX_ADD_MAX, "milliseconds are added to a report of none");
    tfx_start(&t, 0xFFFE, 1193); tfx_start(&t, 0xFFFE, 1193); tfx_start(&t, 0xFFFE, 1193);
    CHECK(tfx_clock_ms(&t, 3) == 0 && tfx_clock_ms(&t, 0) == 0, "no more is kept back than came");
    CHECK(tfx_tod_step(999, 0) == 0 && tfx_tod_step(-999, 0) == 0, "below a second the time of day is left");
    CHECK(tfx_tod_step(1000, 0) == 1000 && tfx_tod_step(-1500, 0) == -1500, "a second and more");
    CHECK(tfx_tod_step(63000, 62000) == 1000 && tfx_tod_step(63000, 63000) == 0, "only what is not done yet");
    CHECK(tfx_tod_step(63000, 0) == TFX_TOD_MAX && tfx_tod_step(-63000, 0) == -TFX_TOD_MAX, "five seconds at a time");
}

int main(void)
{
    test_decode();
    test_edges();
    test_books();
    test_ahead();
    if (fails) { printf("test_timerfix: %d check(s) failed\n", fails); return 1; }
    puts("test_timerfix: all checks pass");
    return 0;
}
