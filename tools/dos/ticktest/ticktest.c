/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * ticktest.c - TICKTEST.EXE: a DOS program that treats the PC's timer the
 * ways games do, so that you can see what that does to a VxD's clock
 * (docs/design.md section 15, docs/testing.md "The clock test").
 *
 *   TICKTEST [/G] [/Sms] [/E] [/Lus] [/Dms]
 *
 * First it prints what a read of four ports costs, by the CPU's time stamp
 * counter. Then it runs these phases, about three seconds each, and names
 * each one on QEMU's debug console (port E9h), beside W98SB.VXD's log:
 *   idle        nothing but a loop that watches the BIOS tick count
 *   pit18       its own int 8 handler, the timer at 18.2 Hz
 *   pit60       ... at 60 Hz
 *   pit189      ... at 189 Hz (5.29 ms, Epic Pinball's rate in play)
 *   pit1000     ... at 1000 Hz
 *   cli5/20/60  interrupts disabled for 5, 20 and 60 ms, ten times each,
 *               with a read of the DMA count before and after
 *   isr10       60 Hz, and the handler stays 10 ms in every interrupt
 *   isr10sti    the same with interrupts enabled in the handler
 *   isr10eoi    the same with the end of interrupt sent before the 10 ms
 *   isr3da      189 Hz, and every third interrupt waits in the handler for
 *               the start of the vertical retrace (port 3DAh bit 3)
 *   frame       189 Hz as Epic Pinball does it: the handler reads the DMA
 *               count (port 03h) twice, and every third time it sets the
 *               timer to FFFEh, waits for the retrace and sets it to 6300
 *   epic        ep1.exe's handler and main loop, write for write: mode 2
 *               (control word 34h), 6300 at every tick, FFFEh before the
 *               wait for the retrace on the third, 6400 from the main loop
 *               when it sees the retrace itself. It prints how far apart the
 *               timer interrupts came, by the time stamp counter
 *   epicnl      the same without the long count FFFEh
 *   epicmiss    as epic, and every 16th frame waits for one more retrace
 *   epicnm      as epic, but the main loop never sets the timer
 *   epiceoi     as epic, with the end of interrupt sent when the handler begins
 *               After each of these: the first ten intervals of 25 ms and
 *               more, with what the tick before them did
 * /E runs only the epic phases, /L puts so many microseconds of work
 * into each tick's handler, /D sets the main loop's drawing time (default
 * 4 ms).
 * /G sets VGA mode 13h first (a full-screen DOS box in Windows), /S sets
 * the phases' length in ms (default 3000). It prints the interrupts each
 * phase got. Real mode, Open Watcom: wcl -bt=dos -ms.
 */
#include <stdio.h>
#include "../ownotice.h"
#include <stdlib.h>
#include <conio.h>
#include <dos.h>
#include <i86.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

static void (__interrupt __far *old8)(void);
static volatile u32 n8;             /* interrupts in this phase */
static volatile u32 acc;            /* PIT counts since the BIOS handler last ran */
static u32 divisor = 65536UL;
static volatile u8 mode;            /* 0 plain, 1 stay 10 ms, 2 wait for the retrace every third time */
static u32 unit_per_ms;             /* spin() calls per ms */
static u32 cyc_ms;                  /* the time stamp counter's cycles per ms */
static volatile u16 sink;

static u32 ticks(void) { return *(volatile u32 __far *)MK_FP(0x40, 0x6c); }

static void spin(void) { u16 i; for (i = 0; i < 200; i++) sink += i; }
static void delay_ms(u16 ms) { u32 n = unit_per_ms * ms; while (n--) spin(); }

/* the CPU's time stamp counter: its low 32 bits */
static u32 tsc(void);
#pragma aux tsc = ".586" "rdtsc" "mov edx, eax" "shr edx, 16" value [dx ax] modify exact [ax dx];

/* What one read of a port costs: 2000 reads between two readings of the
 * time stamp counter. A port Windows traps costs the way into the VxD and
 * back, an untrapped one almost nothing. */
static void port_cost(u16 port, const char *what)
{
    u32 t0, t1, c0, c1, hz;
    u16 i;
    t0 = ticks(); while (ticks() == t0) ;
    t0 = ticks(); c0 = tsc();
    while (ticks() - t0 < 4) ;
    hz = (tsc() - c0) / 220UL;                  /* 4 ticks are 219.7 ms: cycles per ms */
    cyc_ms = hz;
    c0 = tsc();
    for (i = 0; i < 2000; i++) inp(port);
    c1 = tsc();
    for (i = 0; i < 2000; i++) sink += i;
    t1 = tsc();
    c1 = (c1 - c0) - (t1 - c1);
    printf("port %03X (%s): %lu cycles a read, %lu.%02lu us (CPU %lu MHz)\n", port, what, c1 / 2000UL,
           c1 / 2 / hz, (c1 / 2 % hz) * 100UL / hz, hz / 1000UL);
}

static void say(const char *s)
{
    const char *p = "tt: ";
    while (*p) outp(0xE9, *p++);
    while (*s) outp(0xE9, *s++);
    outp(0xE9, '\r'); outp(0xE9, '\n');
}

/* Epic Pinball's frame as ep1.exe runs it (docs/design.md section 15) */
static volatile u8 sub, flag;       /* timer ticks left in this frame; the handler saw the retrace */
static volatile u32 e_last, e_max, e_h[5];  /* the time between two timer interrupts: <7, <12, <25, <45 ms, more */
static u16 e_frames, load_us;
/* what the tick before a long interval did: 0 nothing (no ticks left), 1 wrote 6300, 2 the frame's last tick
 * (FFFEh, the wait, 6300); how long its wait for the retrace took and how long it stayed in the handler (us);
 * whether the main loop set the timer after it, and how long after its entry (us) */
struct gap { u8 path, mainw; u16 ms; u32 wait, stay, mainat; };
static struct gap e_gap[10];
static volatile u8 e_ngap, e_path, e_mainw;
static volatile u32 e_wait, e_stay, e_mainat;
static u32 us_since(u32 t) { return (tsc() - t) / (cyc_ms / 1000UL); }

static u8 nocw;                     /* phase epicnc: the counts without a control word */
static void pit34(u16 d) { if (!nocw) outp(0x43, 0x34); outp(0x40, (u8)d); outp(0x40, (u8)(d >> 8)); }

static void epic_tick(void)
{
    u32 t = tsc(), d = (t - e_last) / (cyc_ms / 16), w;    /* 1/16 ms */
    if (e_last) {
        e_h[d < 112 ? 0 : d < 192 ? 1 : d < 400 ? 2 : d < 720 ? 3 : 4]++;
        if (d > e_max) e_max = d;
        if (d >= 400 && e_ngap < 10) {
            struct gap *g = &e_gap[e_ngap++];
            g->path = e_path; g->mainw = e_mainw; g->ms = (u16)(d / 16); g->wait = e_wait; g->stay = e_stay; g->mainat = e_mainat;
        }
    }
    e_last = t | 1;
    e_mainw = 0; e_wait = 0;
    if (mode == 10) outp(0x20, 0x20);                   /* mode 10: the end of interrupt first */
    inp(0x03); inp(0x03);                               /* the mixer reads the DMA count */
    if (load_us) { u32 n = unit_per_ms * load_us / 1000; while (n--) spin(); }
    if (!sub) { flag = 1; e_path = 0; e_stay = us_since(t); return; }   /* the main loop has not begun the next frame */
    e_path = 1;
    if (--sub == 0) {
        e_path = 2;
        if (mode != 7) pit34(0xFFFE);                   /* mode 7: without the long count */
        w = tsc();
        while (!(inp(0x3da) & 8)) ;
        if (mode == 8 && ++e_frames % 16 == 0) {        /* mode 8: every 16th frame misses a retrace */
            while (inp(0x3da) & 8) ;
            while (!(inp(0x3da) & 8)) ;
        }
        e_wait = us_since(w);
        flag = 1;
    }
    pit34(0x189C);
    e_stay = us_since(t);
}

static void __interrupt __far new8(void)
{
    n8++;
    if (mode >= 6) epic_tick();
    if (mode == 4) { _enable(); delay_ms(10); _disable(); }
    if (mode == 5) { outp(0x20, 0x20); delay_ms(10); return; }
    if (mode == 1) { inp(0x03); delay_ms(10); inp(0x03); }
    if (mode == 2 && n8 % 3 == 0) {
        while (inp(0x3da) & 8) ;
        while (!(inp(0x3da) & 8)) ;
    }
    if (mode == 3) {                        /* Epic Pinball's frame: the DMA count each tick, the timer set anew at the retrace */
        inp(0x03); inp(0x03);
        if (n8 % 3 == 0) {
            outp(0x43, 0x36); outp(0x40, 0xFE); outp(0x40, 0xFF);
            while (!(inp(0x3da) & 8)) ;
            outp(0x43, 0x36); outp(0x40, 0x9C); outp(0x40, 0x18);
        }
    }
    acc += divisor;
    if (mode == 10) return;
    if (acc >= 65536UL) { acc -= 65536UL; _chain_intr(old8); }
    outp(0x20, 0x20);
}

static void pit(u32 d)
{
    _disable();
    divisor = d;
    outp(0x43, 0x36);
    outp(0x40, (u8)d);
    outp(0x40, (u8)(d >> 8));
    _enable();
}

static u32 phase_ms = 3000;

static void phase(const char *name, u32 d, u8 m)
{
    u32 want = phase_ms * 1193UL / d + 1;
    say(name);
    pit(d);
    n8 = 0;
    mode = m;
    while (n8 < want) ;
    mode = 0;
    printf("%-8s divisor %5lu: %lu interrupts\n", name, d, (u32)n8);
}

/* The main loop of ep1.exe: wait until the handler has seen the retrace or
 * the loop sees it itself (then the timer is set to 1900h), three ticks for
 * the next frame, wait for the retrace to end, draw. */
static u16 draw_ms = 4;

static void epic_phase(const char *name, u8 m)
{
    u32 want = phase_ms * 1193UL / 6300UL + 1;
    u16 own = 0;
    say(name);
    _disable();
    sub = 3; flag = 0; e_last = 0; e_max = 0; e_frames = 0; e_ngap = 0;
    e_h[0] = e_h[1] = e_h[2] = e_h[3] = e_h[4] = 0;
    divisor = 6300; n8 = 0; mode = m;
    pit34(0x189C);
    nocw = m == 11;
    _enable();
    while (n8 < want) {
        for (;;) {
            if (inp(0x3da) & 8) {
                if (m != 9) { pit34(0x1900); e_mainat = us_since(e_last); e_mainw = 1; }   /* mode 9: the main loop leaves the timer alone */
                own++;
                break;
            }
            if (flag) break;
        }
        sub = 3; flag = 0;
        while (inp(0x3da) & 8) ;
        delay_ms(draw_ms);
    }
    mode = 0; nocw = 0;
    printf("%-8s %lu interrupts; apart <7 ms %lu, <12 %lu, <25 %lu, <45 %lu, more %lu; "
           "longest %lu ms; the main loop set the timer %u times\n", name, (u32)n8,
           (u32)e_h[0], (u32)e_h[1], (u32)e_h[2], (u32)e_h[3], (u32)e_h[4], (u32)e_max / 16, own);
    for (own = 0; own < e_ngap; own++) {
        struct gap *g = &e_gap[own];
        printf("  %u ms after a tick that %s, waited %lu us, stayed %lu us", g->ms,
               g->path == 2 ? "set FFFE and 6300" : g->path == 1 ? "set 6300" : "set nothing", g->wait, g->stay);
        if (g->mainw) printf("; the main loop set 6400 %lu us after that tick began", g->mainat);
        printf("\n");
    }
}

static void cli_phase(const char *name, u16 ms)
{
    int i;
    say(name);
    for (i = 0; i < 10; i++) {
        _disable();
        inp(0x03);
        delay_ms(ms);
        inp(0x03);
        _enable();
        delay_ms(100);
    }
    printf("%-8s done\n", name);
}

int main(int argc, char **argv)
{
    union REGS r;
    u32 t, n;
    int i, gfx = 0, epic = 0;
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '/' && (argv[i][1] == 'G' || argv[i][1] == 'g')) {
            gfx = argv[i][2] ? (int)strtoul(argv[i] + 2, NULL, 16) : 0x13;     /* /G: mode 13h (70 Hz), /G12: mode 12h (60 Hz) */
        }
        if (argv[i][0] == '/' && (argv[i][1] == 'S' || argv[i][1] == 's')) phase_ms = atol(argv[i] + 2);
        if (argv[i][0] == '/' && (argv[i][1] == 'E' || argv[i][1] == 'e')) epic = 1;
        if (argv[i][0] == '/' && (argv[i][1] == 'L' || argv[i][1] == 'l')) load_us = (u16)atol(argv[i] + 2);
        if (argv[i][0] == '/' && (argv[i][1] == 'D' || argv[i][1] == 'd')) draw_ms = (u16)atol(argv[i] + 2);
    }
    if (gfx) { r.x.ax = gfx; int86(0x10, &r, &r); }
    t = ticks(); while (ticks() == t) ;
    t = ticks(); n = 0;
    while (ticks() - t < 8) { spin(); n++; }            /* 8 ticks are 439.4 ms */
    unit_per_ms = n * 10 / 4394;
    if (!unit_per_ms) unit_per_ms = 1;
    port_cost(0x03, "DMA 1 count");
    port_cost(0x22E, "SB status at 220h");
    port_cost(0x3DA, "VGA status");
    port_cost(0x21, "interrupt mask");
    say(gfx ? "idle (graphics)" : "idle");
    t = ticks(); while (ticks() - t < phase_ms / 55) ;
    old8 = _dos_getvect(8);
    _dos_setvect(8, new8);
    if (epic) goto epic_only;
    phase("pit18", 65536UL, 0);
    phase("pit60", 19886UL, 0);
    phase("pit189", 6313UL, 0);
    phase("pit1000", 1193UL, 0);
    pit(65536UL);
    cli_phase("cli5", 5);
    cli_phase("cli20", 20);
    cli_phase("cli60", 60);
    phase("isr10", 19886UL, 1);
    phase("isr10sti", 19886UL, 4);
    phase("isr10eoi", 19886UL, 5);
    phase("isr3da", 6313UL, 2);
    phase("frame", 6300UL, 3);
epic_only:
    epic_phase("epic", 6);
    epic_phase("epicnl", 7);
    epic_phase("epicmiss", 8);
    epic_phase("epicnm", 9);
    epic_phase("epiceoi", 10);
    epic_phase("epicnc", 11);
    pit(65536UL);
    _dos_setvect(8, old8);
    say("end");
    t = ticks(); while (ticks() - t < 18) ;
    if (gfx) { r.x.ax = 3; int86(0x10, &r, &r); }
    printf("TICKTEST done, %lu spins per ms\n", unit_per_ms);
    return 0;
}
