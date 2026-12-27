/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * oplload.h - a starting helper gives its OPL3 synthesizer the registers the
 * programs have written so far (docs/design.md section 12, "A new helper
 * takes the chip over"). A pure function, so that win98/tests/test_oplload.c
 * checks it on the host, with Nuked OPL3 as the helper uses it.
 *
 * The VxD keeps the last value written to each register (w98sb.h, opl_reg).
 * The order a game wrote them in is lost, so they are written in an order
 * that is right for any game:
 *   1. the modes: OPL3 enable (105h) first, because it decides what the
 *      second register set, the waveforms above 3 and the output bits of
 *      C0h mean, then the 4-operator pairs (104h), then 01h and 08h;
 *   2. the operators (20h-35h, 40h-55h, 60h-75h, 80h-95h, E0h-F5h) and each
 *      channel's feedback, connection and outputs (C0h-C8h);
 *   3. the pitch (A0h-A8h, B0h-B8h) and BDh, without their key-on bits.
 * The key-on bits are left to the game. A set bit says that the game has
 * struck a note and not released it, not that the note still sounds: most
 * instruments die away under a held key, and a game that has ended or
 * paused may have left its bits set. Written again, every one of them would
 * strike its note anew, all at once, as a chord nobody played. Left out, a
 * note that was sounding is missing until the game strikes the next one,
 * and that one has its instrument. The timers (02h-04h) are the port
 * side's business (sbcore.c) and are no registers of the synthesizer.
 */
#ifndef OPLLOAD_H
#define OPLLOAD_H

/* regs: W98SB_OPL_REGS bytes, [set * 256 + register]. wr writes one
 * register (set << 8 | register). Returns how many of the registers
 * written hold something (not 0), for the log. */
static unsigned opl_load(const unsigned char *regs, void (*wr)(void *ctx, unsigned reg, unsigned char v), void *ctx)
{
    unsigned set, r, n = 0;
    wr(ctx, 0x105, regs[0x105]);
    wr(ctx, 0x104, regs[0x104]);
    wr(ctx, 0x001, regs[0x001]);
    wr(ctx, 0x008, regs[0x008]);
    n += (regs[0x105] != 0) + (regs[0x104] != 0) + (regs[0x001] != 0) + (regs[0x008] != 0);
    for (set = 0; set < 2; set++)
        for (r = 0x20; r < 0x100; r++) {
            if (r >= 0xA0 && r < 0xC0) continue;
            if (r >= 0xC9 && r < 0xE0) continue;
            if (r < 0xA0 && (r & 0x1F) > 0x15) continue;
            if (r >= 0xE0 && (r & 0x1F) > 0x15) continue;
            wr(ctx, set << 8 | r, regs[set << 8 | r]);
            n += regs[set << 8 | r] != 0;
        }
    for (set = 0; set < 2; set++)
        for (r = 0; r < 9; r++) {
            wr(ctx, set << 8 | (0xA0 + r), regs[set << 8 | (0xA0 + r)]);
            wr(ctx, set << 8 | (0xB0 + r), (unsigned char)(regs[set << 8 | (0xB0 + r)] & 0xDF));    /* no key-on */
            n += regs[set << 8 | (0xA0 + r)] != 0 || (regs[set << 8 | (0xB0 + r)] & 0xDF) != 0;
        }
    wr(ctx, 0x0BD, (unsigned char)(regs[0x0BD] & 0xE0));   /* tremolo and vibrato depth, rhythm mode: no drum struck */
    n += (regs[0x0BD] & 0xE0) != 0;
    return n;
}

#endif
