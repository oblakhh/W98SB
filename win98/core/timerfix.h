/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * timerfix.h - the timer fix's two pieces of arithmetic (docs/design.md
 * section 15, "The timer fix"), portable C like the core, so that
 * win98/tests/test_timerfix.c can check them on the host: which
 * instruction is a control word for the timer chip's counter 0, and how
 * much of VTD's time is taken out of Windows' clocks. The VxD
 * (win98/vxd/main.c) calls both with interrupts off.
 */
#ifndef TIMERFIX_H
#define TIMERFIX_H

#include "w98sb.h"

#define TFX_MS      1193u       /* VTD's ticks to the millisecond */
#define TFX_ADD_MAX 8u          /* milliseconds added to one report at most */

/* The instruction a trapped port access faulted at. 1: an OUT to port 43h
 * that carries a control word for counter 0 in mode 2 or 3 (also as 6 and
 * 7, which the chip takes for them). 2: one for counter 0 in another mode. 0: anything else.
 * code: the instruction's bytes (prefixes and two more are read), dx and al
 * the program's registers. */
int tfx_out43(const u8 *code, u32 dx, u32 al);
#define TFX_CODE_BYTES 6u       /* four prefixes, the instruction, its port */
/* 1: TFX_CODE_BYTES at ip lie within a code segment of that limit */
int tfx_code_ok(u32 ip, u32 limit);

struct tfx {
    u64 err;                    /* ticks VTD's clock is ahead by the chip's starts (two's complement when behind) */
    u64 sys;                    /* of them, what the millisecond clock has had taken out */
    u64 last;                   /* the last time given */
    u32 have, held;             /* a time was given; times a step back was not */
    u64 s;                      /* the time (ours) of the chip's last start */
    u64 base, base2;            /* VTD's clock then: until it has moved on from both, its own reading is no use */
    u32 count, seen;            /* the count the chip started from, the lowest one read since */
    u32 open;                   /* a start whose period VTD has not counted yet */
    u32 ms_out, ms_in;          /* milliseconds kept from the millisecond clock, added to it */
    u32 part;                   /* what tfx_left has not given out yet, 1/65536 ticks */
};

/* VTD's books, as they are when the chip is started: its clock at the last
 * IRQ 0, the period it believes runs, the count it wrote last (the next
 * period), the lowest count it has read in this period. */
struct tfx_vtd { u64 base; u32 period, next, seen; };

/* The ticks left of the chip's period when it was started anew, for
 * tfx_start: counter is what it read before, took the time from that reading
 * to the start and lag the chip's own part (tfx_lag), both in 1/65536 ticks.
 * The part of a tick is kept for the next start: cut off each time it made
 * Windows' clock lose two seconds in an hour of a game that starts the chip
 * 200 times a second. */
u32 tfx_left(struct tfx *t, u32 counter, u32 took, s32 lag);
/* A start's lag, as a reading soon after it shows: the chip was started from
 * count, and took later its counter reads counter. Two's complement, 1/65536
 * ticks. One reading is good to a tick, so take the mean of several. */
s32 tfx_lag(u32 count, u32 counter, u32 took);
#define TFX_TICK 65536u

/* The chip was started anew from count with left ticks of its period to go:
 * VTD will credit that period whole, at the next IRQ 0. ended: the period
 * VTD believes in is over and left is of the one after it (its IRQ 0 is
 * still to come). */
void tfx_start(struct tfx *t, const struct tfx_vtd *v, u32 left, u32 count, int ended);
/* 1: the chip was started anew and VTD has not had the IRQ 0 of it. Until
 * then VTD takes the new count for a period that is over and is wrong by up
 * to the whole count, so the time comes from the chip (tfx_chip_time). */
int tfx_open(struct tfx *t, u64 base);
/* The time while tfx_open, from what the chip's counter reads. */
u64 tfx_chip_time(struct tfx *t, u32 counter);
/* VTD_Get_Real_Time's value in, the true one out (not while tfx_open). */
u64 tfx_real_time(const struct tfx *t, u64 raw);
/* A time on its way out: never behind the last one given. */
u64 tfx_give(struct tfx *t, u64 v);
/* The milliseconds VTD reports to Update_System_Clock in, those to pass on
 * out. ahead: how far VTD's clock is ahead now, in ticks (t->err when not
 * tfx_open). */
u32 tfx_clock_ms(struct tfx *t, u32 ms, u64 ahead);
/* The time of day: ahead_ms is tfx_ahead_ms, done_ms what has been taken out
 * of it so far. The milliseconds to take out now (negative: to add): none
 * below a second, and TFX_TOD_MAX at a time. */
#define TFX_TOD_MAX 5000
s32 tfx_tod_step(s32 ahead_ms, s32 done_ms);
/* What a step of step_ms really took out, in microseconds: the time of day read before it
 * and after it (FILETIMEs) and the time that passed between the readings.
 * Windows cuts the time it is given to whole ticks of 55 ms, so a step is
 * up to a tick off, always the same way. A figure that cannot be right
 * (something else set the clock in between) gives step_ms. */
s32 tfx_tod_moved(s32 step_ms, u64 before, u64 after, u32 passed_us);
/* how far VTD's clock is ahead, in milliseconds (negative: behind) */
s32 tfx_ahead_ms(const struct tfx *t);

#endif
