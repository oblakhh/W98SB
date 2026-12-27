/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * fmtest.c - FMTEST.EXE: is there an OPL chip and an MPU-401, and a note on each.
 *
 *   FMTEST [/A388] [/P330] [/N] [/R] [/K]
 *
 * OPL at /A (hex, default 388; 220 or 228 for the Sound Blaster's own
 * ports): the two-timer detection every AdLib driver uses (status E0h bits
 * 00h after a timer reset, C0h after timer 1 ran out), OPL3 or OPL2 from
 * status bits 1-2; then the note A (440 Hz) on channel 0 for one second,
 * then E (660 Hz) through the second register array's port when the chip
 * is an OPL3. MPU-401 at /P (default 330): reset (FFh -> FEh), UART mode
 * (3Fh -> FEh), then note on / off of middle C on channel 1. /N: no notes.
 * /K: the two OPL notes again by their keys alone (pitch and key-on), as a
 * game strikes a note whose instrument it wrote long ago: they sound only
 * where the chip still has what an FMTEST before wrote (the test of a helper
 * started in between, docs/testing.md). No MIDI note then.
 * /R: the OPL detection as Adlib Tracker II does it, waiting for the VGA's
 * vertical retrace (port 3DAh bit 3) after each register write instead of
 * two BIOS ticks, with 36 status reads after each data write; it prints how
 * many 3DAh reads the waits took (a faked retrace answers within a few).
 * Exit code 0: both found, 1: OPL missing, 2: MPU missing, 3: both.
 * Real mode, Open Watcom: wcl -bt=dos -ms.
 */
#include <stdio.h>
#include "../ownotice.h"
#include <stdlib.h>
#include <string.h>
#include <conio.h>
#include <dos.h>
#include <i86.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

static u16 opl = 0x388, mpu = 0x330;

static u32 ticks(void) { return *(volatile u32 __far *)MK_FP(0x40, 0x6c); }
static void wait_ticks(u32 n) { u32 t = ticks(); while (ticks() - t < n) ; }

static int at2;                             /* /R */
static u32 rt_reads;

static void wait_retrace(void)              /* Adlib Tracker II's WaitRetrace */
{
    while (rt_reads++, inp(0x3da) & 8) ;
    while (rt_reads++, !(inp(0x3da) & 8)) ;
}

static void opl_write(u16 base, u8 reg, u8 val)
{
    int i;
    outp(base, reg);
    for (i = 0; i < 6; i++) inp(base);       /* 3.3 us */
    outp(base + 1, val);
    for (i = 0; i < (at2 ? 36 : 35); i++) inp(base);      /* 23 us */
    if (at2) wait_retrace();
}

static int mpu_wait_out(void) { u32 n = 60000UL; while (n-- && (inp(mpu + 1) & 0x40)) ; return !(inp(mpu + 1) & 0x40); }
static int mpu_read(void) { u32 n = 60000UL; while (n-- && (inp(mpu + 1) & 0x80)) ; return (inp(mpu + 1) & 0x80) ? -1 : inp(mpu); }
static int mpu_cmd(u8 c) { if (!mpu_wait_out()) return -1; outp(mpu + 1, c); return mpu_read(); }
static void mpu_data(u8 d) { if (mpu_wait_out()) outp(mpu, d); }

int main(int argc, char **argv)
{
    int i, notes = 1, keys = 0, s1, s2, type = 0, a1, a2, rc = 0;
    for (i = 1; i < argc; i++) {
        if (!strnicmp(argv[i], "/A", 2)) opl = (u16)strtoul(argv[i] + 2, NULL, 16);
        else if (!strnicmp(argv[i], "/P", 2)) mpu = (u16)strtoul(argv[i] + 2, NULL, 16);
        else if (!stricmp(argv[i], "/N")) notes = 0;
        else if (!stricmp(argv[i], "/R")) at2 = 1;
        else if (!stricmp(argv[i], "/K")) { keys = 1; notes = 0; }
        else { printf("usage: FMTEST [/A388] [/P330] [/N] [/R] [/K]\n"); return 3; }
    }
    opl_write(opl, 4, 0x60); opl_write(opl, 4, 0x80);
    s1 = inp(opl);
    opl_write(opl, 2, 0xff); opl_write(opl, 4, 0x21);
    if (!at2) wait_ticks(2);
    s2 = inp(opl);
    opl_write(opl, 4, 0x60); opl_write(opl, 4, 0x80);
    if ((s1 & 0xe0) == 0 && (s2 & 0xe0) == 0xc0) type = (s2 & 0x06) ? 2 : 3;
    printf("fmtest: OPL at %x: status %02x then %02x: %s\n", opl, s1, s2,
           type == 3 ? "OPL3" : type == 2 ? "OPL2" : "none");
    if (at2) printf("fmtest: Adlib Tracker II's detection: %lu reads of 3DAh in 6 retrace waits\n", rt_reads);
    if (!type) rc |= 1;
    if (type && notes) {
        if (type == 3) opl_write(opl + 2, 5, 1);        /* OPL3 mode */
        opl_write(opl, 0x20, 0x01); opl_write(opl, 0x40, 0x10); opl_write(opl, 0x60, 0xf0); opl_write(opl, 0x80, 0x77);
        opl_write(opl, 0x23, 0x01); opl_write(opl, 0x43, 0x00); opl_write(opl, 0x63, 0xf0); opl_write(opl, 0x83, 0x77);
        opl_write(opl, 0xc0, 0x31);
        opl_write(opl, 0xa0, 0x44); opl_write(opl, 0xb0, 0x32);     /* 440 Hz, key on */
        wait_ticks(18);
        opl_write(opl, 0xb0, 0x12);
        wait_ticks(5);
        if (type == 3) {                                /* channel 9: the second array */
            opl_write(opl + 2, 0x20, 0x01); opl_write(opl + 2, 0x40, 0x10); opl_write(opl + 2, 0x60, 0xf0);
            opl_write(opl + 2, 0x80, 0x77); opl_write(opl + 2, 0x23, 0x01); opl_write(opl + 2, 0x43, 0x00);
            opl_write(opl + 2, 0x63, 0xf0); opl_write(opl + 2, 0x83, 0x77); opl_write(opl + 2, 0xc0, 0x31);
            opl_write(opl + 2, 0xa0, 0x66); opl_write(opl + 2, 0xb0, 0x33);     /* 660 Hz */
            wait_ticks(18);
            opl_write(opl + 2, 0xb0, 0x13);
            wait_ticks(5);
            opl_write(opl + 2, 5, 0);
        }
        printf("fmtest: notes played\n");
    }
    if (type && keys) {
        opl_write(opl, 0xa0, 0x44); opl_write(opl, 0xb0, 0x32);
        wait_ticks(18);
        opl_write(opl, 0xb0, 0x12);
        wait_ticks(5);
        if (type == 3) {
            opl_write(opl + 2, 5, 1);
            opl_write(opl + 2, 0xa0, 0x66); opl_write(opl + 2, 0xb0, 0x33);
            wait_ticks(18);
            opl_write(opl + 2, 0xb0, 0x13);
            wait_ticks(5);
            opl_write(opl + 2, 5, 0);
        }
        printf("fmtest: keys struck without their instruments\n");
    }
    a1 = mpu_cmd(0xff);
    if (a1 != 0xfe) a1 = mpu_cmd(0xff);                 /* in UART mode the first reset is not acknowledged */
    a2 = mpu_cmd(0x3f);
    printf("fmtest: MPU-401 at %x: reset -> %02x, UART mode -> %02x: %s\n", mpu, a1 & 0xff, a2 & 0xff,
           (a1 == 0xfe && a2 == 0xfe) ? "found" : "none");
    if (a1 != 0xfe || a2 != 0xfe) rc |= 2;
    else if (notes) {
        mpu_data(0x90); mpu_data(60); mpu_data(100);
        wait_ticks(9);
        mpu_data(0x80); mpu_data(60); mpu_data(0);
        mpu_cmd(0xff);
        printf("fmtest: MIDI note sent\n");
    }
    printf(rc ? "fmtest: FAIL (%d)\n" : "fmtest: PASS\n", rc);
    return rc;
}
