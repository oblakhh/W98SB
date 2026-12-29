/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/* sbtest.c - SBTEST.EXE / SBTEST32.EXE: does a Sound Blaster (or an emulation) play?
 *
 *   SBTEST [mode]     settings from BLASTER (A, I, D, H)
 *
 * modes:
 *   /S8   (default) one second of 8-bit mono 11025 Hz, single-cycle DMA (DSP 14h)
 *         on the 8-bit channel; waits for the one end-of-block IRQ
 *   /A8   8-bit mono 22050 Hz, auto-init DMA (DSP 48h + 1Ch), 2 s; counts IRQs
 *         (SB 2.0 / SB Pro style)
 *   /A16  16-bit stereo 44100 Hz, auto-init DMA on the 16-bit channel
 *         (DSP 41h + B6h 30h), 2 s; counts IRQs (SB16 style, what Duke3D's
 *         sound library uses with a SB16 at 44 kHz)
 *   /P4, /P26, /P2   one second of a 441 Hz triangle as Creative ADPCM with 4,
 *         2.6 or 2 bits a sample, 11025 Hz mono, in two single-cycle blocks:
 *         the first with the reference byte (DSP 75h, 77h, 17h), the second
 *         without (74h, 76h, 16h), started when the first one's IRQ came. The
 *         blocks are encoded at build time (adpcmgen.c)
 *
 * 16-bit real-mode DOS (SBTEST.EXE), or 32-bit protected mode under DOS/4GW
 * 1.97 (SBTEST32.EXE, needs DOS4GW.EXE beside it or on the PATH): the
 * extender of Doom, Duke3D and most 1994-97 games, so the test meets an SB
 * emulation the way those games do: the IRQ handler in protected mode, the
 * DMA buffer DOS memory from DPMI 0100h.
 *
 * DSP reset (expects AAh), DSP version (E1h), a quiet ~460 Hz square wave,
 * the DMA count every ~110 ms. Exit 0: pass (single-cycle: the IRQ came;
 * auto-init: at least half the expected IRQs; ADPCM: both IRQs came, the
 * first not before 3/4 of the block's time); 1: fail; 2: no DSP / setup.
 */
#include <stdio.h>
#include "../ownotice.h"
#include <stdlib.h>
#include <string.h>
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <malloc.h>

typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long u32;
#include "adpcmtab.h"       /* the /P modes' ADPCM blocks, made by adpcmgen.c at build time (build.sh) */

static u16 base = 0x220; static int irq = 5, dma = 1, hdma = 5;
static volatile u16 irqs, insvc;
static void (__interrupt __far *oldvec)(void);
static u8 picport;

static void __interrupt __far isr(void)
{
    u8 st, pic = (irq >= 8) ? 0xa0 : 0x20;
    outp(pic, 0x0b);                        /* OCW3: read the in-service register, as a handler */
    if (inp(pic) & (1 << (irq & 7))) insvc++; /* that tells a spurious IRQ 7 from a real one does */
    outp(pic, 0x0a);                        /* back to the request register */
    outp(base + 0x04, 0x82);                /* mixer: interrupt status (SB16) */
    st = (u8)inp(base + 0x05);
    if (st & 2) inp(base + 0x0f);           /* ack 16-bit */
    if ((st & 1) || !(st & 3)) inp(base + 0x0e); /* ack 8-bit (or pre-SB16) */
    irqs++;
    if (irq >= 8) outp(0xa0, 0x20);
    outp(0x20, 0x20);
}

#ifdef __386__
#define FARP
static u32 ticks(void) { return *(volatile u32 *)0x46c; }
#else
#define FARP __far
static u32 ticks(void) { return *(volatile u32 __far *)MK_FP(0x40, 0x6c); }
#endif

static int dsp_write(u8 v)
{
    u32 t = ticks();
    while (inp(base + 0x0c) & 0x80) if (ticks() - t > 2) return 0;
    outp(base + 0x0c, v); return 1;
}
static int dsp_read(void)
{
    u32 t = ticks();
    while (!(inp(base + 0x0e) & 0x80)) if (ticks() - t > 2) return -1;
    return inp(base + 0x0a);
}

/* 8237 ports per channel 0-7 */
static const u8 dma_addr[8] = { 0x00, 0x02, 0x04, 0x06, 0xc0, 0xc4, 0xc8, 0xcc };
static const u8 dma_cnt[8]  = { 0x01, 0x03, 0x05, 0x07, 0xc2, 0xc6, 0xca, 0xce };
static const u8 dma_page[8] = { 0x87, 0x83, 0x81, 0x82, 0x8f, 0x8b, 0x89, 0x8a };

static void dma_mask(int ch, int on)
{
    if (ch < 4) outp(0x0a, (on ? 4 : 0) | ch);
    else        outp(0xd4, (on ? 4 : 0) | (ch - 4));
}

/* phys: byte address; bytes: transfer length in bytes */
static void dma_setup(int ch, u32 phys, u32 bytes, int autoinit)
{
    u8 mode = (u8)(0x48 | (autoinit ? 0x10 : 0));   /* single, read (mem->dev) */
    dma_mask(ch, 1);
    if (ch < 4) {
        u16 cnt = (u16)(bytes - 1);
        outp(0x0c, 0); outp(0x0b, mode | ch);
        outp(dma_addr[ch], (u8)phys); outp(dma_addr[ch], (u8)(phys >> 8));
        outp(dma_page[ch], (u8)(phys >> 16));
        outp(dma_cnt[ch], (u8)cnt); outp(dma_cnt[ch], (u8)(cnt >> 8));
    } else {
        u32 w = phys >> 1; u16 cnt = (u16)(bytes / 2 - 1);
        outp(0xd8, 0); outp(0xd6, mode | (ch - 4));
        outp(dma_addr[ch], (u8)w); outp(dma_addr[ch], (u8)(w >> 8));
        outp(dma_page[ch], (u8)(phys >> 16) & 0xfe);
        outp(dma_cnt[ch], (u8)cnt); outp(dma_cnt[ch], (u8)(cnt >> 8));
    }
    dma_mask(ch, 0);
}

static u16 dma_count(int ch)
{
    u8 lo, hi;
    _disable();
    outp(ch < 4 ? 0x0c : 0xd8, 0);
    lo = (u8)inp(dma_cnt[ch]); hi = (u8)inp(dma_cnt[ch]);
    _enable();
    return (u16)(lo | (hi << 8));
}

/* the current address register (words on a 16-bit channel) and the page register */
static u32 dma_address(int ch)
{
    u8 lo, hi, pg;
    _disable();
    outp(ch < 4 ? 0x0c : 0xd8, 0);
    lo = (u8)inp(dma_addr[ch]); hi = (u8)inp(dma_addr[ch]);
    pg = (u8)inp(dma_page[ch]);
    _enable();
    return ((u32)pg << 16) | ((u32)hi << 8) | lo;
}

#define POOL 0x10000u   /* a 32 KB buffer inside one 64 KB-aligned page, from 128 KB - 16 */
#define BUFMAX 0x8000u

int main(int argc, char **argv)
{
    char *b = getenv("BLASTER"), *p;
    int v1, v2, rc = 1, mode = 0, i;   /* 0 S8, 1 A8, 2 A16, 3 P4, 4 P26, 5 P2 */
    int kind = 0, early = 0;            /* ADPCM: 4, 3 or 2; the first IRQ came too early */
    u32 phys, t0, bytes, block, rate, expect, t_irq = 0, t_end = 0;
    u8 FARP *buf;
    u16 vec, lastc;
    u8 mask, mask1 = 0;
    static const char *name[6] = { "S8 (8-bit single-cycle 11025 Hz mono)",
                                   "A8 (8-bit auto-init 22050 Hz mono)",
                                   "A16 (16-bit auto-init 44100 Hz stereo)",
                                   "P4 (4-bit ADPCM single-cycle 11025 Hz mono)",
                                   "P26 (2.6-bit ADPCM single-cycle 11025 Hz mono)",
                                   "P2 (2-bit ADPCM single-cycle 11025 Hz mono)" };

    for (i = 1; i < argc; i++) {
        if (!stricmp(argv[i], "/S8")) mode = 0;
        else if (!stricmp(argv[i], "/A8")) mode = 1;
        else if (!stricmp(argv[i], "/A16")) mode = 2;
        else if (!stricmp(argv[i], "/P4")) { mode = 3; kind = 4; }
        else if (!stricmp(argv[i], "/P26")) { mode = 4; kind = 3; }
        else if (!stricmp(argv[i], "/P2")) { mode = 5; kind = 2; }
        else { printf("usage: SBTEST [/S8|/A8|/A16|/P4|/P26|/P2]\n"); return 2; }
    }
    if (b) for (p = b; *p; p++) {
        if (*p == 'A' || *p == 'a') base = (u16)strtoul(p + 1, NULL, 16);
        if (*p == 'I' || *p == 'i') irq = atoi(p + 1);
        if (*p == 'D' || *p == 'd') dma = atoi(p + 1);
        if (*p == 'H' || *p == 'h') hdma = atoi(p + 1);
    }
    if (irq == 2) irq = 9;
    printf("sbtest%s: BLASTER %s -> A%x I%d D%d H%d, mode %s\n",
#ifdef __386__
           "32 (DOS/4GW)",
#else
           "",
#endif
           b ? b : "(none)", base, irq, dma, hdma, name[mode]);
    if (dma < 0 || dma > 3 || hdma < 5 || hdma > 7 || irq < 2 || irq > 15) {
        printf("sbtest: bad settings\n"); return 2;
    }
    outp(base + 6, 1); delay(1); outp(base + 6, 0);
    if ((v1 = dsp_read()) != 0xaa) { printf("sbtest: DSP reset failed (%d)\n", v1); return 2; }
    dsp_write(0xe1); v1 = dsp_read(); v2 = dsp_read();
    printf("sbtest: DSP version %d.%02d\n", v1, v2);
    if (mode == 2 && v1 < 4) { printf("sbtest: /A16 needs a SB16 (DSP 4.xx)\n"); return 2; }

    /* a DMA buffer below 1 MB that does not cross a 64 KB page (128 KB for
     * 16-bit channels; a 64 KB-aligned 32 KB block satisfies both) */
#ifdef __386__
    {
        union REGS r;
        r.w.ax = 0x0100; r.w.bx = (u16)(((2UL * POOL) >> 4) - 1);
        int386(0x31, &r, &r);
        if (r.w.cflag) { printf("sbtest: DPMI 0100h failed\n"); return 2; }
        phys = (u32)r.w.ax << 4;
    }
#else
    {
        void __huge *pool = halloc(2L * POOL - 16, 1);
        if (!pool) { printf("sbtest: no memory\n"); return 2; }
        phys = ((u32)FP_SEG(pool) << 4) + FP_OFF(pool);
    }
#endif
    if ((phys & 0xffff) + BUFMAX > 0x10000UL) phys = (phys + 0xffffUL) & ~0xffffUL;
#ifdef __386__
    buf = (u8 *)phys;
#else
    buf = (u8 __far *)MK_FP((u16)(phys >> 4), (u16)(phys & 15));
#endif

    if (mode == 0)      { rate = 11025; bytes = 11025; block = bytes; }
    else if (mode == 1) { rate = 22050; bytes = 8192; block = 4096; }
    else if (mode == 2) { rate = 44100; bytes = 16384; block = 8192; }
    else {              /* two blocks of half a second: the reference byte and block - 1 bytes, then block bytes */
        const u8 *tab = kind == 4 ? adpcm_p4 : kind == 3 ? adpcm_p26 : adpcm_p2;
        u16 k;
        rate = 11025; block = kind == 4 ? adpcm_p4_block : kind == 3 ? adpcm_p26_block : adpcm_p2_block; bytes = 2 * block;
        for (k = 0; k < (u16)bytes; k++) buf[k] = tab[k];
    }
    if (mode > 2) {
    } else if (mode < 2) {
        u16 k, half = (u16)(rate / 920);
        for (k = 0; k < (u16)bytes; k++) buf[k] = ((k / half) & 1) ? 0xa0 : 0x60;
    } else {
        short FARP *s = (short FARP *)buf; u16 k;
        for (k = 0; k < (u16)(bytes / 2); k++) s[k] = (((k / 2) / 48) & 1) ? 0x0c00 : -0x0c00;
    }
    /* expected IRQs: single-cycle 1; auto-init: bytes per second * 2 s / block */
    expect = (mode == 0) ? 1 : mode > 2 ? 2 : (mode == 1 ? rate * 2 / block : rate * 4 * 2 / block);

    vec = (irq < 8) ? 8 + irq : 0x70 + irq - 8;
    picport = (irq < 8) ? 0x21 : 0xa1;
    oldvec = _dos_getvect(vec); _dos_setvect(vec, isr);
    mask = (u8)inp(picport); outp(picport, mask & ~(1 << (irq & 7)));
    if (irq >= 8) { mask1 = (u8)inp(0x21); outp(0x21, mask1 & ~4); }

    dsp_write(0xd1);                              /* speaker on */
    irqs = insvc = 0;
    if (mode == 0) {
        dma_setup(dma, phys, bytes, 0);
        dsp_write(0x40); dsp_write((u8)(256 - 1000000UL / rate));
        t0 = ticks();
        dsp_write(0x14); dsp_write((u8)(bytes - 1)); dsp_write((u8)((bytes - 1) >> 8));
    } else if (mode > 2) {
        dma_setup(dma, phys, block, 0);
        dsp_write(0x40); dsp_write((u8)(256 - 1000000UL / rate));
        t0 = ticks();
        dsp_write((u8)(kind == 2 ? 0x17 : kind == 3 ? 0x77 : 0x75));
        dsp_write((u8)(block - 1)); dsp_write((u8)((block - 1) >> 8));
    } else if (mode == 1) {
        dma_setup(dma, phys, bytes, 1);
        dsp_write(0x40); dsp_write((u8)(256 - 1000000UL / rate));
        dsp_write(0x48); dsp_write((u8)(block - 1)); dsp_write((u8)((block - 1) >> 8));
        t0 = ticks();
        dsp_write(0x1c);
    } else {
        u16 n = (u16)(block / 2 - 1);               /* 16-bit samples per block - 1 */
        dma_setup(hdma, phys, bytes, 1);
        dsp_write(0x41); dsp_write((u8)(rate >> 8)); dsp_write((u8)rate);
        t0 = ticks();
        dsp_write(0xb6); dsp_write(0x30); dsp_write((u8)n); dsp_write((u8)(n >> 8));
    }
    lastc = dma_count(mode == 2 ? hdma : dma);
    printf("sbtest: started, DMA count %04x addr %06lx, expecting %lu IRQ(s)%s\n", lastc,
           dma_address(mode == 2 ? hdma : dma), expect, mode == 1 || mode == 2 ? " in 2 s" : "");
    while (mode > 2 && ticks() - t0 < 55u) {      /* ADPCM: the second block as soon as the first has ended */
        u16 k;
        for (k = 0; k < 11 && irqs < (t_irq ? 2 : 1); k++) delay(10);
        if (irqs && !t_irq) {
            t_irq = ticks() - t0;                 /* half a second: 9 ticks */
            if (t_irq < 7) early = 1;
            dma_setup(dma, phys + block, block, 0);
            dsp_write((u8)(kind == 2 ? 0x16 : kind == 3 ? 0x76 : 0x74));
            dsp_write((u8)(block - 1)); dsp_write((u8)((block - 1) >> 8));
        }
        printf("  %4lu ms: DMA count %04x  addr %06lx  irqs %u\n", (ticks() - t0) * 55, dma_count(dma),
               dma_address(dma), irqs);
        if (irqs >= 2) { t_end = ticks() - t0; break; }
    }
    while (mode < 3 && ticks() - t0 < (mode ? 37u : 55u)) {   /* 2 s auto-init, up to 3 s single */
        u16 c;
        delay(110);
        c = dma_count(mode == 2 ? hdma : dma);
        printf("  %4lu ms: DMA count %04x  addr %06lx  irqs %u\n", (ticks() - t0) * 55, c,
               dma_address(mode == 2 ? hdma : dma), irqs);
        if (mode == 0 && irqs) break;
    }
    if (mode == 1) dsp_write(0xda);               /* exit 8-bit auto-init */
    if (mode == 2) dsp_write(0xd9);               /* exit 16-bit auto-init */
    delay(200);
    dsp_write(0xd3);                              /* speaker off */
    dma_mask(mode == 2 ? hdma : dma, 1);
    outp(picport, mask);
    if (irq >= 8) outp(0x21, mask1);
    _dos_setvect(vec, oldvec);
    if (mode > 2) {
        printf("sbtest: the first block of %lu bytes (%lu ms) ended after %lu ms, the second after %lu ms\n", block,
               (1 + (block - 1) * (kind == 4 ? 2 : kind == 3 ? 3 : 4)) * 1000UL / 11111UL, t_irq * 55, t_end * 55);
        rc = (irqs == 2 && !early) ? 0 : 1;
    } else
    if (mode == 0) rc = irqs ? 0 : 1;
    else rc = ((u32)irqs * 2u >= expect) ? 0 : 1;
    printf(rc == 0 ? "sbtest: PASS, %u IRQ(s) on IRQ %d (expected %lu)\n"
                   : "sbtest: FAIL, %u IRQ(s) on IRQ %d (expected %lu)\n", irqs, irq, expect);
    printf("sbtest: the PIC showed IRQ %d in service at %u of %u interrupts\n", irq, insvc, irqs);
    return rc;
}
