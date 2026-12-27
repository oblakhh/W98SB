/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * test_oplload.c - host test of what a starting helper does with the FM
 * chip's registers the VxD kept (win98/helper/oplload.h, docs/design.md
 * section 12): the order they are written in, the key-on bits left out,
 * and with Nuked OPL3 as the helper uses it, that a synthesizer started
 * this way plays a game's next note as the one that heard every write.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "w98sb.h"
#include "nuked/opl3.h"
#include "oplload.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

#define RATE 44100

/* a game: its writes go to its synthesizer and to the copy, as the core keeps it */
static opl3_chip game, late;
static u8 regs[W98SB_OPL_REGS];
static void gw(unsigned reg, u8 v) { OPL3_WriteReg(&game, (u16)reg, v); regs[reg] = v; }

static struct { unsigned reg; u8 v; } seq[1024];
static unsigned nseq;
static void rec(void *ctx, unsigned reg, unsigned char v)
{
    (void)ctx;
    if (nseq < 1024) { seq[nseq].reg = reg; seq[nseq].v = v; }
    nseq++;
}
static void to_late(void *ctx, unsigned reg, unsigned char v) { (void)ctx; OPL3_WriteReg(&late, (u16)reg, v); }
static int where(unsigned reg)
{
    unsigned i;
    for (i = 0; i < nseq && i < 1024; i++) if (seq[i].reg == reg) return (int)i;
    return -1;
}

/* n frames: the level (RMS of both sides) and the left side's zero crossings */
static double play(opl3_chip *c, unsigned n, unsigned *cross)
{
    static s16 buf[RATE * 2];
    double sum = 0;
    unsigned i, z = 0;
    memset(buf, 0, sizeof buf);
    OPL3_GenerateStream(c, buf, n);
    for (i = 0; i < n; i++) {
        sum += (double)buf[i * 2] * buf[i * 2] + (double)buf[i * 2 + 1] * buf[i * 2 + 1];
        if (i && (buf[i * 2] < 0) != (buf[i * 2 - 2] < 0)) z++;
    }
    if (cross) *cross = z;
    return sqrt(sum / (2.0 * n));
}

/* a two-operator instrument on a channel of a register set, as FMTEST's */
static void instrument(unsigned set, u8 out)
{
    gw(set | 0x20, 0x01); gw(set | 0x40, 0x10); gw(set | 0x60, 0xF0); gw(set | 0x80, 0x77);
    gw(set | 0x23, 0x01); gw(set | 0x43, 0x00); gw(set | 0x63, 0xF0); gw(set | 0x83, 0x77);
    gw(set | 0xC0, out);
}

int main(void)
{
    unsigned i, n, zg, zl;
    double g, l;

    /* ---- the order, and what is left out */
    memset(regs, 0, sizeof regs);
    regs[0x105] = 1; regs[0x104] = 0x3F; regs[0x001] = 0x20; regs[0x008] = 0x40;
    regs[0x002] = 0xFF; regs[0x004] = 0x21;             /* the timers */
    regs[0x020] = 0x21; regs[0x135] = 0x02; regs[0x0F5] = 0x07; regs[0x0C8] = 0x31;
    regs[0x0A0] = 0x44; regs[0x0B0] = 0x32; regs[0x1B8] = 0x2A;    /* two keys held */
    regs[0x0BD] = 0xFF;                                 /* rhythm mode, both depths, every drum struck */
    regs[0x036] = 0x55; regs[0x0C9] = 0x55; regs[0x0A9] = 0x55;    /* no registers of the chip */
    n = opl_load(regs, rec, NULL);
    CHECK(nseq <= 1024);
    CHECK(seq[0].reg == 0x105 && seq[0].v == 1);        /* OPL3 mode before anything it gives a meaning to */
    CHECK(seq[1].reg == 0x104 && seq[1].v == 0x3F);
    CHECK(where(0x001) >= 0 && where(0x008) >= 0);
    CHECK(where(0x002) < 0 && where(0x003) < 0 && where(0x004) < 0);
    CHECK(where(0x036) < 0 && where(0x0C9) < 0 && where(0x0A9) < 0 && where(0x1BD) < 0);
    CHECK(where(0x020) > 1 && where(0x135) > 1 && where(0x0F5) > 1 && where(0x0C8) > 1);
    CHECK(where(0x0B0) > where(0x0C8) && where(0x0B0) > where(0x1F5));  /* the pitch after the instruments */
    CHECK(seq[where(0x0A0)].v == 0x44);
    CHECK(seq[where(0x0B0)].v == 0x12);                 /* block and pitch, the key not struck */
    CHECK(seq[where(0x1B8)].v == 0x0A);
    CHECK(seq[nseq - 1].reg == 0x0BD && seq[nseq - 1].v == 0xE0);       /* the modes, no drum */
    for (i = 0; i < nseq; i++) {                        /* each register once */
        unsigned j;
        for (j = i + 1; j < nseq; j++) CHECK(seq[i].reg != seq[j].reg);
    }
    CHECK(n == 11);                                     /* 105 104 01 08 20 135 F5 C8, A0/B0, B8, BD */
    /* every operator and channel register of both sets is written, also those at 0 */
    CHECK(nseq == 4 + 2 * (5 * 22 + 9) + 2 * 18 + 1);

    /* ---- with the synthesizer: a game in OPL3 mode plays two notes, one of them on the second register set */
    memset(regs, 0, sizeof regs);
    OPL3_Reset(&game, RATE);
    gw(0x105, 1);
    instrument(0x000, 0x31);                            /* channel 0, both sides */
    instrument(0x100, 0x11);                            /* channel 9, the left side only */
    gw(0x0A0, 0x44); gw(0x0B0, 0x32);                   /* 440 Hz, key on */
    gw(0x1A0, 0x66); gw(0x1B0, 0x33);                   /* 660 Hz, key on */
    g = play(&game, RATE / 2, &zg);
    CHECK(g > 500);
    /* a helper starts now, while both keys are held: nothing sounds from the held keys */
    OPL3_Reset(&late, RATE);
    n = opl_load(regs, to_late, NULL);
    CHECK(n == 1 + 2 * 8 + 2);
    l = play(&late, RATE / 2, &zl);
    printf("held keys after the start: level %.1f (a synthesizer at rest is not exactly 0)\n", l);
    CHECK(l < 4);
    /* the game releases them and, a second later, strikes channel 0 again without writing the instrument */
    gw(0x0B0, 0x12); gw(0x1B0, 0x13);
    OPL3_WriteReg(&late, 0x0B0, 0x12); OPL3_WriteReg(&late, 0x1B0, 0x13);
    play(&game, RATE, NULL); play(&late, RATE, NULL);
    gw(0x0B0, 0x32); OPL3_WriteReg(&late, 0x0B0, 0x32);
    g = play(&game, RATE / 2, &zg); l = play(&late, RATE / 2, &zl);
    printf("the note after the start: level %.0f against %.0f, %u crossings against %u in 0.5 s\n", l, g, zl, zg);
    CHECK(g > 500 && fabs(l - g) < g * 0.02);
    CHECK(zg > 400 && zl + 2 >= zg && zl <= zg + 2);
    gw(0x0B0, 0x12); OPL3_WriteReg(&late, 0x0B0, 0x12);
    play(&game, RATE, NULL); play(&late, RATE, NULL);
    /* and channel 9: the second register set and its one-sided output need the OPL3 mode that was loaded first */
    gw(0x1B0, 0x33); OPL3_WriteReg(&late, 0x1B0, 0x33);
    g = play(&game, RATE / 2, &zg); l = play(&late, RATE / 2, &zl);
    printf("the note on the second register set: level %.0f against %.0f, %u crossings against %u\n", l, g, zl, zg);
    CHECK(g > 300 && fabs(l - g) < g * 0.02);
    CHECK(zg > 600 && zl + 2 >= zg && zl <= zg + 2);
    /* a synthesizer that starts empty, as before, plays nothing for the same key */
    OPL3_Reset(&late, RATE);
    OPL3_WriteReg(&late, 0x0A0, 0x44); OPL3_WriteReg(&late, 0x0B0, 0x32);
    l = play(&late, RATE / 2, NULL);
    printf("the same key on an empty synthesizer: level %.1f\n", l);
    CHECK(l < 4);

    if (fails) { printf("test_oplload: %d check(s) failed\n", fails); return 1; }
    puts("test_oplload: all checks pass");
    return 0;
}
