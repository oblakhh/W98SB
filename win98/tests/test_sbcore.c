/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * test_sbcore.c - the SB core on the host: a fake clock, a fake DMA channel
 * and checks of what a DOS program would see. `make test`.
 */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include "sbcore.h"

static u8 mixer[256];
static u8 dmabuf[65536];
static u32 dma_pos, dma_count, dma_base_count, dma_auto, dma_masked = 1;
static int irq_line, irq_edges;
static u32 pcm_bytes, pcm_rate, opl_recs, midi_recs, stops, wakes;
static u8 pcm_flags, last_opl[4], last_midi;
static volatile u8 opl_regs[W98SB_OPL_REGS];
static int fails;
static u8 capbuf[1 << 20];             /* the PCM as it leaves the card, while cap is set */
static u32 cap, cap_n;

u32 sbh_dma_read(u32 chan, u8 *dst, u32 n)
{
    u32 done = 0;
    (void)chan;
    if (dma_masked) return 0;
    while (done < n) {
        if (!dma_count) { if (!dma_auto) break; dma_count = dma_base_count; dma_pos = 0; }
        dst[done++] = dmabuf[dma_pos++];
        dma_count--;
    }
    if (!dma_count && dma_auto) { dma_count = dma_base_count; dma_pos = 0; }
    return done;
}
void sbh_dma_prepare(u32 chan) { (void)chan; }
u32 sbh_dma_lap(u32 chan) { (void)chan; return dma_auto ? dma_base_count : 0; }
void sbh_irq(int level) { if (level && !irq_line) irq_edges++; irq_line = level; }  /* edges: a repeated request is none */
void sbh_out(u8 type, u8 flags, u32 time, const void *a, u32 alen, const void *b, u32 blen)
{
    (void)time; (void)alen;
    if (type == W98SB_REC_PCM) {
        pcm_bytes += blen; pcm_flags = flags; memcpy(&pcm_rate, a, 4);
        if (cap && cap_n + blen <= sizeof capbuf) { memcpy(capbuf + cap_n, b, blen); cap_n += blen; }
    }
    if (type == W98SB_REC_OPL) { opl_recs++; memcpy(last_opl, a, 4); }
    if (type == W98SB_REC_MIDI) { midi_recs++; last_midi = *(const u8 *)a; }
    if (type == W98SB_REC_STOP) stops++;
}
int sbh_pcm(u8 flags, u32 rate, u32 now, const u8 *data, u32 n) { (void)flags; (void)rate; (void)now; (void)data; (void)n; return 0; }
void sbh_wake(void) { wakes++; }
static int brief_defer, briefs;
int sbh_brief(void) { briefs++; return brief_defer; }
void sbh_log(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); puts(""); }

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static u32 now;
static void ms(u32 n) { u32 i; for (i = 0; i < n; i++) { now += W98SB_TICK_HZ / 1000; sb_poll(now); } }
static void dsp(u8 v) { sb_write(0x0C, v, now); }
static void reset(void) { sb_write(6, 1, now); sb_write(6, 0, now); }

int main(void)
{
    struct sb_cfg cfg = { 5, 1, 5 };
    u32 i, j, e, a0, l0;
    sb_init(&cfg, mixer);
    sb_opl_regs(opl_regs);
    now = 12345;

    /* reset and version */
    reset();
    CHECK(sb_read(0x0E, now) & 0x80);
    CHECK(sb_read(0x0A, now) == 0xAA);
    CHECK(!(sb_read(0x0E, now) & 0x80));
    CHECK(!(sb_read(0x0C, now) & 0x80));
    dsp(0xE1);
    CHECK(sb_read(0x0A, now) == 4);
    CHECK(sb_read(0x0A, now) == 5);
    dsp(0xE0); dsp(0x55);
    CHECK(sb_read(0x0A, now) == 0xAA);

    /* mixer: resources, SB Pro views */
    sb_write(4, 0x80, now); CHECK(sb_read(5, now) == 0x02);
    sb_write(4, 0x81, now); CHECK(sb_read(5, now) == 0x22);
    sb_write(4, 0x22, now); sb_write(5, 0xA5, now); CHECK(sb_read(5, now) == 0xA5);
    sb_write(4, 0x30, now); CHECK(sb_read(5, now) == 0xA0);
    sb_write(4, 0x31, now); CHECK(sb_read(5, now) == 0x50);

    /* single cycle, 8 bit, 11025 Hz, 1000 bytes: the interrupt after ~90.7 ms */
    for (i = 0; i < sizeof dmabuf; i++) dmabuf[i] = (u8)i;
    dma_pos = 0; dma_count = dma_base_count = 1000; dma_auto = 0; dma_masked = 0;
    dsp(0xD1); dsp(0x40); dsp(165);         /* 1000000 / 91 = 10989 Hz */
    dsp(0x14); dsp(0xE7); dsp(0x03);        /* 1000 bytes */
    ms(85);
    CHECK(irq_edges == 0);
    CHECK(pcm_bytes > 900 && pcm_bytes < 960);
    ms(10);
    CHECK(irq_edges == 1 && irq_line == 1);
    CHECK(pcm_bytes == 1000 && dma_count == 0);
    CHECK(pcm_rate == 10989 && pcm_flags == 0);
    sb_write(4, 0x82, now); CHECK(sb_read(5, now) == 1);
    sb_read(0x0E, now);
    CHECK(irq_line == 0);
    sb_write(4, 0x82, now); CHECK(sb_read(5, now) == 0);
    CHECK(sb_poll(now) == 0);
    CHECK(stops == 1);

    /* auto-init 16-bit stereo 44100 Hz, blocks of 4096 samples (8192 bytes): 2 s = 43 interrupts */
    pcm_bytes = 0; irq_edges = 0;
    dma_pos = 0; dma_count = dma_base_count = 16384; dma_auto = 1;
    dsp(0x41); dsp(0xAC); dsp(0x44);
    dsp(0xB6); dsp(0x30); dsp(0xFF); dsp(0x0F);
    e = 0; a0 = sb_stats.ack[0]; l0 = sb_stats.late;
    for (i = 0; i < 2000; i++) {
        ms(1);
        if (irq_line) { e++; sb_read(0x0F, now); CHECK(irq_line == 0); }
    }
    CHECK(e == 43 && irq_edges == 43);
    CHECK(sb_stats.ack[0] - a0 == 43 && sb_stats.late == l0);      /* each acknowledged at once, none late */
    CHECK(pcm_flags == (W98SB_PCM_16BIT | W98SB_PCM_STEREO | W98SB_PCM_SIGNED) && pcm_rate == 44100);
    CHECK(pcm_bytes > 352000 && pcm_bytes <= 352800);
    dsp(0xD9);                              /* leave auto-init: one more block end, then it stops */
    ms(100);
    CHECK(irq_edges == 44);
    CHECK(sb_poll(now) == 0);
    sb_read(0x0F, now);

    /* a masked channel stalls the transfer: no interrupt */
    irq_edges = 0; dma_masked = 1; dma_count = 100; dma_auto = 0;
    dsp(0x14); dsp(99); dsp(0);
    ms(50);
    CHECK(irq_edges == 0);
    dma_masked = 0;
    ms(15);
    CHECK(irq_edges == 1);
    sb_read(0x0E, now);

    /* a single block shorter than 1 ms (the interrupt test of Sierra's and
       Creative's drivers: one byte at 6410 Hz) ends within the command; one
       of 1.1 ms does not; a masked channel holds even the short one back */
    irq_edges = 0; pcm_bytes = 0; dma_count = 1; dma_pos = 0;
    dsp(0x40); dsp(100);
    dsp(0x14); dsp(0); dsp(0);
    CHECK(irq_edges == 1 && irq_line == 1 && pcm_bytes == 1 && dma_count == 0);
    CHECK(sb_poll(now) == 0);
    sb_read(0x0E, now);
    irq_edges = 0; dma_count = 7; dma_pos = 0;
    dsp(0x14); dsp(6); dsp(0);
    CHECK(irq_edges == 0);
    ms(1); CHECK(irq_edges == 0);
    ms(1); CHECK(irq_edges == 1);
    sb_read(0x0E, now);
    irq_edges = 0; dma_masked = 1; dma_count = 1; dma_pos = 0;
    dsp(0x14); dsp(0); dsp(0);
    CHECK(irq_edges == 0);
    dma_masked = 0;
    ms(1); CHECK(irq_edges == 1);
    sb_read(0x0E, now);
    /* the environment lets the program run on first: the end when it says so, or by the clock */
    irq_edges = 0; brief_defer = 1; dma_count = 1; dma_pos = 0;
    dsp(0x14); dsp(0); dsp(0);
    CHECK(irq_edges == 0);
    sb_brief_end(now); CHECK(irq_edges == 1 && dma_count == 0);
    sb_brief_end(now); CHECK(irq_edges == 1);
    sb_read(0x0E, now);
    irq_edges = 0; dma_count = 1; dma_pos = 0;
    dsp(0x14); dsp(0); dsp(0);
    ms(1); CHECK(irq_edges == 1);
    sb_brief_end(now); CHECK(irq_edges == 1);
    sb_read(0x0E, now);
    brief_defer = 0;
    irq_edges = 0;
    dsp(0x80); dsp(0); dsp(0);              /* silence for one sample */
    CHECK(irq_edges == 1);
    sb_read(0x0E, now);
    dsp(0x40); dsp(165);

    /* a late poll (120 ms) still ends the block and loses no interrupt */
    irq_edges = 0; dma_count = 500; dma_pos = 0;
    dsp(0x14); dsp(0xF3); dsp(1);
    now += W98SB_TICK_HZ / 1000 * 120; sb_poll(now);
    CHECK(irq_edges == 1);
    sb_read(0x0E, now);

    /* a poll that finds three block ends: three interrupts, one after each acknowledge */
    irq_edges = 0; dma_count = dma_base_count = 4096; dma_pos = 0; dma_auto = 1;
    dsp(0x41); dsp(0xAC); dsp(0x44);
    dsp(0xB6); dsp(0x30); dsp(0xFF); dsp(0x00);     /* 256 words = 512 bytes: 2.9 ms */
    now += W98SB_TICK_HZ / 1000 * 9; sb_poll(now);
    CHECK(irq_edges == 1 && irq_line == 1);
    sb_read(0x0F, now); CHECK(irq_edges == 2 && irq_line == 1);
    sb_read(0x0F, now); CHECK(irq_edges == 3 && irq_line == 1);
    sb_read(0x0F, now); CHECK(irq_edges == 3 && irq_line == 0);
    CHECK(sb_stats.late - l0 == 2);                     /* two block ends found the first unacknowledged */
    i = sb_stats.ack_idle; sb_read(0x0F, now); CHECK(sb_stats.ack_idle == i + 1);  /* nothing pending */
    now += W98SB_TICK_HZ / 1000 * 3; sb_poll(now);      /* the next block end (at 11.6 ms), acknowledged 5 ms later */
    if (irq_line) { a0 = sb_stats.ack[2]; now += W98SB_TICK_HZ / 1000 * 5; sb_read(0x0F, now); CHECK(sb_stats.ack[2] == a0 + 1); }
    else CHECK(0);
    reset(); sb_read(0x0A, now); dma_auto = 0;

    /* DSP F2h: the interrupt alone */
    irq_edges = 0; dsp(0xF2); CHECK(irq_edges == 1); sb_read(0x0E, now);

    /* OPL: the timer detection sequence, and registers reach the helper */
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x60, now);
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x80, now);
    CHECK((sb_opl_read(0, now) & 0xE0) == 0);
    sb_opl_write(0, 2, now); sb_opl_write(1, 0xFF, now);
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x21, now);
    now += W98SB_TICK_HZ / 1000;            /* 1 ms > 80 us */
    CHECK((sb_opl_read(0, now) & 0xE0) == 0xC0);
    CHECK((sb_opl_read(0, now) & 0x06) == 0);
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x60, now);
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x80, now);
    CHECK((sb_opl_read(0, now) & 0xE0) == 0);
    /* Adlib Tracker II on a fast host with a faked retrace: no time passes,
       but 36 status reads after the write that starts timer 1 */
    sb_opl_write(0, 2, now); sb_opl_write(1, 0xFF, now);
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x21, now);
    for (i = 0; i < 30; i++) sb_opl_read(0, now);
    CHECK((sb_opl_read(0, now) & 0xE0) == 0);           /* 31 reads: 77 us */
    for (i = 0; i < 6; i++) sb_opl_read(0, now);
    CHECK((sb_opl_read(0, now) & 0xE0) == 0xC0);        /* 38 reads */
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x60, now);
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x80, now);
    CHECK((sb_opl_read(0, now) & 0xE0) == 0);
    sb_opl_write(2, 5, now); sb_opl_write(3, 1, now);
    CHECK(last_opl[0] == 1 && last_opl[1] == 5 && last_opl[2] == 1);
    sb_write(8, 0xB0, now); sb_write(9, 0x2A, now);
    CHECK(last_opl[0] == 0 && last_opl[1] == 0xB0 && last_opl[2] == 0x2A);

    /* The chip's registers as last written, for a helper that starts later
       (sb_opl_regs): both register sets, the card's own ports, the last value. */
    CHECK(opl_regs[0x105] == 1 && opl_regs[0x0B0] == 0x2A && opl_regs[0x005] == 0);
    CHECK(opl_regs[0x004] == 0x80);                     /* the timer register too: the helper leaves it out */
    sb_write(8, 0xB0, now); sb_write(9, 0x0A, now);
    CHECK(opl_regs[0x0B0] == 0x0A);
    sb_opl_write(2, 0xB0, now); sb_opl_write(3, 0x31, now);
    CHECK(opl_regs[0x1B0] == 0x31 && opl_regs[0x0B0] == 0x0A);
    sb_opl_regs(0);                                     /* nowhere: the write still reaches the helper */
    i = opl_recs;
    sb_opl_write(0, 0x40, now); sb_opl_write(1, 0x3F, now);
    CHECK(opl_recs == i + 1 && opl_regs[0x040] == 0);
    sb_opl_regs(opl_regs);

    /* The System VM's side of the OPL ([W98SB] WinFM=1): its own index and
       timers, the same synthesizer. A DOS program between its index and its
       data write keeps its index, and neither sees the other's timer test. */
    i = opl_recs;
    sb_opl_write(0, 0xA0, now);                         /* the DOS program's index */
    sb_opl_sys_write(0, 0x20, now); sb_opl_sys_write(1, 0x01, now);
    CHECK(opl_recs == i + 1 && last_opl[0] == 0 && last_opl[1] == 0x20 && last_opl[2] == 0x01);
    sb_opl_sys_write(0, 0xB0, now);                     /* and the Windows program's */
    sb_opl_write(1, 0x57, now);
    CHECK(opl_recs == i + 2 && last_opl[0] == 0 && last_opl[1] == 0xA0 && last_opl[2] == 0x57);
    sb_opl_sys_write(1, 0x31, now);
    CHECK(opl_recs == i + 3 && last_opl[0] == 0 && last_opl[1] == 0xB0 && last_opl[2] == 0x31);
    CHECK(opl_regs[0x020] == 0x01 && opl_regs[0x0A0] == 0x57 && opl_regs[0x0B0] == 0x31);  /* one chip for both */
    CHECK(sb_opl_sys_read(1, now) == 0xFF);
    /* the timer detection from the System VM, while the DOS side's timer 2 runs */
    sb_opl_write(0, 3, now); sb_opl_write(1, 0xFF, now);
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x42, now);
    sb_opl_sys_write(0, 4, now); sb_opl_sys_write(1, 0x60, now);
    sb_opl_sys_write(0, 4, now); sb_opl_sys_write(1, 0x80, now);
    CHECK((sb_opl_sys_read(0, now) & 0xE0) == 0);
    sb_opl_sys_write(0, 2, now); sb_opl_sys_write(1, 0xFF, now);
    sb_opl_sys_write(0, 4, now); sb_opl_sys_write(1, 0x21, now);
    now += W98SB_TICK_HZ / 1000;
    CHECK((sb_opl_sys_read(0, now) & 0xE0) == 0xC0);    /* timer 1 only: timer 2 is the DOS side's */
    CHECK((sb_opl_read(0, now) & 0xE0) == 0xA0);        /* and the DOS side sees its timer 2 only */
    sb_opl_sys_write(0, 4, now); sb_opl_sys_write(1, 0x60, now);
    sb_opl_sys_write(0, 4, now); sb_opl_sys_write(1, 0x80, now);
    CHECK((sb_opl_sys_read(0, now) & 0xE0) == 0);
    CHECK((sb_opl_read(0, now) & 0xE0) == 0xA0);        /* the System VM's reset leaves the DOS side's flag */
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x60, now);
    sb_opl_write(0, 4, now); sb_opl_write(1, 0x80, now);
    CHECK((sb_opl_read(0, now) & 0xE0) == 0);
    /* Warpath's write: index, 6 status reads, data, 35 status reads, with no timer set */
    i = opl_recs;
    sb_opl_sys_write(0, 0xB0, now);
    for (j = 0; j < 6; j++) CHECK(sb_opl_sys_read(0, now) == 0);
    sb_opl_sys_write(1, 0x2A, now);
    for (j = 0; j < 35; j++) CHECK(sb_opl_sys_read(0, now) == 0);
    CHECK(opl_recs == i + 1 && last_opl[1] == 0xB0 && last_opl[2] == 0x2A);
    /* the second register set from the System VM */
    sb_opl_sys_write(2, 5, now); sb_opl_sys_write(3, 1, now);
    CHECK(last_opl[0] == 1 && last_opl[1] == 5 && last_opl[2] == 1);
    sb_opl_sys_write(2, 5, now); sb_opl_sys_write(3, 0, now);

    /* MPU-401: reset, UART mode, a byte */
    sb_mpu_write(1, 0xFF, now);
    CHECK(!(sb_mpu_read(1, now) & 0x80));
    CHECK(sb_mpu_read(0, now) == 0xFE);
    CHECK(sb_mpu_read(1, now) & 0x80);
    sb_mpu_write(1, 0x3F, now);
    CHECK(sb_mpu_read(0, now) == 0xFE);
    CHECK(!(sb_mpu_read(1, now) & 0x40));
    sb_mpu_write(0, 0x90, now);
    CHECK(midi_recs == 1 && last_midi == 0x90);

    /* A program that mixes behind the play position it reads (Epic Pinball's MASI driver: the mixer
       runs in the timer interrupt, reads the DMA count and fills the buffer up to there, one lap of
       2048 bytes ahead of its playing; auto-init, 8-bit stereo at 22050 Hz, a lap of 46 ms). Its timer
       comes every 5 ms, now and then after 16 ms, and about once a second nothing runs for 60 to
       250 ms. Every byte the card delivers must be the one the mixer wrote for that place, in order: a
       card that made up for such a hole at once would run past the mixer and deliver sound of a lap ago. */
    {
        u32 mixed = 0, seed = 12345, t, bad = 0, h0 = sb_stats.held, holes = 0;
        reset(); sb_read(0x0A, now);
        memset(dmabuf, 0, sizeof dmabuf);
        dma_pos = 0; dma_count = dma_base_count = 2048; dma_auto = 1; dma_masked = 0;
        cap = 1; cap_n = 0; irq_edges = 0;
        dsp(0xD1); dsp(0x41); dsp(0x56); dsp(0x22);         /* 22050 Hz */
        dsp(0xC6); dsp(0x20); dsp(0xFF); dsp(0x07);         /* 8-bit stereo auto-init, 2048 bytes */
        for (t = 0; t < 6000; t++) {
            seed = seed * 1103515245u + 12345u;
            i = (seed >> 16) % 200;
            if (i == 0) { now += W98SB_TICK_HZ / 1000 * (60 + (seed >> 8) % 190); holes++; }
            else now += W98SB_TICK_HZ / 1000 * (i < 20 ? 16 : 5);
            sb_poll(now);                                   /* the mixer reads the count: the card is brought up to now */
            if (irq_line) sb_read(0x0E, now);               /* its sound interrupt only acknowledges */
            for (; mixed < cap_n; mixed++) dmabuf[mixed % 2048] = (u8)(mixed % 251 + 1);
        }
        cap = 0;
        for (i = 2048; i < cap_n; i++) if (capbuf[i] != (u8)((i - 2048) % 251 + 1)) bad++;
        CHECK(cap_n > 900000 && holes > 15);                /* 30 s of sound and some twenty holes */
        CHECK(bad == 0);
        if (bad) printf("  %u of %u bytes were not the mixer's for their place\n", bad, cap_n);
        CHECK(sb_stats.held - h0 == holes);                 /* each hole was one poll the card stood still for */
        reset(); sb_read(0x0A, now); dma_auto = 0;
    }

    /* A program with a long buffer that keeps its own time (Sierra's AUDBLAST.DRV: 11111 Hz, a looping
       buffer of 2 x 6144 bytes, 1.1 s, auto-init blocks of 6145 bytes, refilled from the interpreter's
       60 Hz tick; no port access between two interrupts, and the scripts go by the tick count). The
       card is moved on by the time-out alone, which comes late when the game reads its file: holes of
       60 to 250 ms. The card must keep real time through them, or the scripts cut every line short. */
    {
        u32 seed = 777, t, h0 = sb_stats.held, t0, b0, want, got;
        reset(); sb_read(0x0A, now);
        dma_pos = 0; dma_count = dma_base_count = 12288; dma_auto = 1; dma_masked = 0;
        dsp(0xD1); dsp(0x40); dsp(166);                     /* 1000000 / 90 = 11111 Hz */
        dsp(0x48); dsp(0x00); dsp(0x18);                    /* 6145 bytes a block */
        t0 = now; b0 = sb_stats.pcm_bytes;
        dsp(0x1C);
        for (t = 0; t < 20000; t++) {
            seed = seed * 1103515245u + 12345u;
            if ((seed >> 16) % 300 == 0) now += W98SB_TICK_HZ / 1000 * (60 + (seed >> 8) % 190);
            else now += W98SB_TICK_HZ / 1000;
            sb_poll(now);
            if (irq_line) sb_read(0x0E, now);
        }
        want = (u32)(((unsigned long long)(now - t0) * 11111u) / W98SB_TICK_HZ);
        got = sb_stats.pcm_bytes - b0;
        CHECK(sb_stats.held == h0);                         /* no time was left out */
        CHECK(got + 2 >= want && got <= want + 2);          /* the card is where the clock is */
        if (got + 2 < want) printf("  the card is %u bytes behind the clock after %u\n", want - got, want);
        reset(); sb_read(0x0A, now); dma_auto = 0;
    }

    /* the bounds: a short looping buffer (512 bytes at 22050 Hz, 23 ms) still makes up for 25 ms */
    {
        u32 b0, h0 = sb_stats.held;
        dma_pos = 0; dma_count = dma_base_count = 512; dma_auto = 1; dma_masked = 0;
        dsp(0xD1); dsp(0x41); dsp(0x56); dsp(0x22);
        dsp(0xC6); dsp(0x00); dsp(0xFF); dsp(0x00);
        b0 = sb_stats.pcm_bytes;
        now += W98SB_TICK_HZ / 1000 * 100; sb_poll(now);
        CHECK(sb_stats.held == h0 + 1 && sb_stats.pcm_bytes - b0 >= 545 && sb_stats.pcm_bytes - b0 <= 555);
        while (irq_line) sb_read(0x0E, now);
        reset(); sb_read(0x0A, now); dma_auto = 0;
    }

    printf("test_sbcore: %s\n", fails ? "FAILED" : "all checks pass");
    return fails ? 1 : 0;
}
