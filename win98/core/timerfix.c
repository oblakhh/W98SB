/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/* timerfix.c - see timerfix.h and docs/design.md section 15, "The timer fix". */
#include "timerfix.h"

static int is_prefix(u8 b)
{
    return b == 0x66 || b == 0x67 || b == 0x26 || b == 0x2E || b == 0x36 || b == 0x3E || b == 0x64 || b == 0x65 ||
           b == 0xF0 || b == 0xF2 || b == 0xF3;
}

int tfx_out43(const u8 *code, u32 dx, u32 al)
{
    u32 i, port;
    for (i = 0; i < 4 && is_prefix(*code); i++) code++;     /* operand and address size, segments, lock, repeat */
    if (*code == 0xE6 || *code == 0xE7) port = code[1];     /* OUT imm8, AL or (E)AX: the low byte goes to the port */
    else if (*code == 0xEE || *code == 0xEF) port = dx & 0xFFFFu;   /* OUT DX */
    else return 0;
    if (port != 0x43) return 0;
    if ((al & 0xC0u) || !(al & 0x30u)) return 0;            /* another counter or read-back, the latch command */
    return (al & 0x04u) ? 1 : 2;                            /* modes 2, 3 and their second encodings 6, 7 */
}

int tfx_code_ok(u32 ip, u32 limit)
{
    return limit >= TFX_CODE_BYTES - 1u && ip <= limit - (TFX_CODE_BYTES - 1u);
}

s32 tfx_tod_step(s32 ahead_ms, s32 done_ms)
{
    s32 d = ahead_ms - done_ms;
    if (d > -1000 && d < 1000) return 0;
    return d > TFX_TOD_MAX ? TFX_TOD_MAX : d < -TFX_TOD_MAX ? -TFX_TOD_MAX : d;
}

int tfx_open(struct tfx *t, u64 base)
{
    if (t->open && base != t->base && base != t->base2) t->open = 0;
    return (int)t->open;
}

void tfx_start(struct tfx *t, const struct tfx_vtd *v, u32 left, u32 count, int ended)
{
    int open = tfx_open(t, v->base);
    u64 end = open ? t->s + t->count : v->base + v->period - t->err;    /* when the period VTD believes in ends */
    if (left > (open ? t->seen : v->seen) + TFX_MS) ended = 1;
    t->s = ended ? end + v->next - left : end - left;
    if (ended) t->base2 = v->base + v->period;              /* that period's IRQ 0 comes first, then ours */
    else if (!open || v->base == t->base2) t->base2 = v->base;
    t->base = v->base;
    t->count = t->seen = count;
    t->open = 1;
    t->err += (u64)(s32)(left - count);
}

u64 tfx_chip_time(struct tfx *t, u32 counter)
{
    /* more than was left before: the next period runs and its IRQ 0 is due. A little more is the
       same start once again (VTD's own write of the count, which restarts QEMU's chip). */
    if (counter > t->seen) counter = counter - t->seen > TFX_MS ? 0 : t->seen;
    t->seen = counter;
    return t->s + t->count - counter;
}

u64 tfx_real_time(const struct tfx *t, u64 raw)
{
    return raw - t->err;
}

u64 tfx_give(struct tfx *t, u64 v)
{
    if (t->have && ((v - t->last) >> 63)) { v = t->last; t->held++; }
    t->last = v;
    t->have = 1;
    return v;
}

u32 tfx_clock_ms(struct tfx *t, u32 ms, u64 ahead)
{
    u64 d = ahead - t->sys;
    u32 k;
    if (!(d >> 63)) {                       /* VTD is ahead: whole milliseconds of it are kept back */
        if (d < TFX_MS) return ms;
        k = d > 0x40000000u ? 0x40000000u / TFX_MS : (u32)d / TFX_MS;
        if (k > ms) k = ms;
        t->sys += (u64)k * TFX_MS;
        t->ms_out += k;
        return ms - k;
    }
    d = 0 - d;                              /* behind: a few are added */
    if (d < TFX_MS) return ms;
    k = d > TFX_ADD_MAX * TFX_MS ? TFX_ADD_MAX : (u32)d / TFX_MS;
    t->sys -= (u64)k * TFX_MS;
    t->ms_in += k;
    return ms + k;
}

s32 tfx_ahead_ms(const struct tfx *t)
{
    return (t->err >> 63) ? -(s32)((0 - t->err) / TFX_MS) : (s32)(t->err / TFX_MS);
}
