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
    u32 ms_out, ms_in;          /* milliseconds kept from the millisecond clock, added to it */
};

/* The chip was started anew from count with left ticks of its period to go:
 * VTD will credit that period whole. */
void tfx_start(struct tfx *t, u32 left, u32 count);
/* VTD_Get_Real_Time's value in, the true one out, never behind the last. */
u64 tfx_real_time(struct tfx *t, u64 raw);
/* The milliseconds VTD reports to Update_System_Clock in, those to pass on out. */
u32 tfx_clock_ms(struct tfx *t, u32 ms);
/* The time of day: ahead_ms is tfx_ahead_ms, done_ms what has been taken out
 * of it so far. The milliseconds to take out now (negative: to add): none
 * below a second, and TFX_TOD_MAX at a time. */
#define TFX_TOD_MAX 5000
s32 tfx_tod_step(s32 ahead_ms, s32 done_ms);
/* how far VTD's clock is ahead, in milliseconds (negative: behind) */
s32 tfx_ahead_ms(const struct tfx *t);

#endif
