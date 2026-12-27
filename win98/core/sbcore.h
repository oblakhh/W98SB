/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * sbcore.h - the emulated Sound Blaster 16: DSP, mixer, OPL3 register
 * interface, MPU-401 UART. Portable C (Open Watcom for the VxD, GCC for
 * win98/tests); the environment supplies the sbh_* functions.
 *
 * Time is the low dword of a free-running counter at W98SB_TICK_HZ
 * (1193182 Hz, the VxD's clock: docs/design.md section 15); only differences are used.
 */
#ifndef SBCORE_H
#define SBCORE_H

#include "w98sb.h"

struct sb_cfg {
    u32 irq;        /* 2, 5, 7 or 10 */
    u32 dma;        /* 0, 1 or 3 */
    u32 hdma;       /* 5, 6 or 7; equal to dma: 16-bit data through the 8-bit channel */
};

/* ---- what the core calls (VxD: win98/vxd/main.c; tests: win98/tests/test_sbcore.c) ---- */

/* Take up to n bytes from the DMA channel's buffer in the client's memory
 * and advance the channel (address up, count down, reload at terminal
 * count when the channel is in auto-initialise mode). Returns the bytes
 * delivered; fewer than n when the channel is masked, not programmed for
 * a read from memory, or at terminal count without auto-initialise. */
u32  sbh_dma_read(u32 chan, u8 *dst, u32 n);
/* The length in bytes of the buffer the channel plays in a loop (auto-initialise), 0 when it does not. */
u32  sbh_dma_lap(u32 chan);
/* The DSP is about to use the channel (called in the client's context). */
void sbh_dma_prepare(u32 chan);
/* The SB interrupt line: 1 = a new request (an edge), 0 = acknowledged. */
void sbh_irq(int level);
/* n bytes of the transfer's samples (flags W98SB_PCM_*, rate in frames per
 * second), taken at now. Nonzero: the environment plays them itself (the
 * direct path, docs/design.md section 11); 0: they go into a PCM record. */
int  sbh_pcm(u8 flags, u32 rate, u32 now, const u8 *data, u32 n);
/* One record for the helper: header (type, flags, time), then a and b. */
void sbh_out(u8 type, u8 flags, u32 time, const void *a, u32 alen, const void *b, u32 blen);
/* A transfer or a timed event is pending: sb_poll must be called about
 * every millisecond until it returns 0. */
void sbh_wake(void);
/* A single block shorter than 1 ms has started (called in the client's
 * context, from sb_write). Nonzero: the environment calls sb_brief_end
 * once the program has run a few instructions further; 0: the block ends
 * within the command. */
int  sbh_brief(void);
void sbh_log(const char *fmt, ...);

/* ---- what the environment calls ---- */
void sb_init(const struct sb_cfg *cfg, u8 *mixer /* 256 bytes, shared with the helper */);
u8   sb_read(u32 off, u32 now);             /* off: port - base, 0..0x0F */
void sb_write(u32 off, u8 v, u32 now);
u8   sb_opl_read(u32 idx, u32 now);         /* idx: port - 388h, 0..3 */
void sb_opl_write(u32 idx, u8 v, u32 now);
u8   sb_opl_sys_read(u32 idx, u32 now);     /* the same ports from the System VM ([W98SB] WinFM=1), */
void sb_opl_sys_write(u32 idx, u8 v, u32 now);  /* docs/design.md section 16 */
/* Where the core keeps the last value written to each register of the FM chip, by either side:
 * W98SB_OPL_REGS bytes, [set * 256 + register], for a helper that starts while a program plays
 * (docs/design.md section 12). Called after sb_init; 0: nowhere. */
void sb_opl_regs(volatile u8 *regs);
u8   sb_mpu_read(u32 idx, u32 now);         /* idx: port - 330h, 0..1 */
void sb_mpu_write(u32 idx, u8 v, u32 now);
int  sb_poll(u32 now);                      /* advance the transfer; nonzero: keep polling */
void sb_brief_end(u32 now);                 /* see sbh_brief */
void sb_stop(u32 now);                      /* the client is gone */

/* statistics the host publishes. late: block ends that came while the
 * previous interrupt was not acknowledged yet; ack: block end to the
 * program's acknowledgement, in ms: <=1, <=3, <=6, <=12, <=24, <=48, more;
 * ack_idle: acknowledgements (DSP 0Eh/0Fh reads) with no interrupt pending,
 * as from a handler that ran for an interrupt the SB did not raise */
#define SB_ACK_BUCKETS 7
struct sb_stats { u32 irqs, blocks, pcm_bytes, opl, midi, stall, late, ack[SB_ACK_BUCKETS], ack_idle;
                  u32 held, held_ticks; };  /* polls so late that the card stood still, and the time they did not count */
/* How much a late poll makes up for (docs/design.md section 4): half a lap of the program's looping
 * DMA buffer, within these bounds; all of SB_HOLE_MAX_MS for a transfer without such a buffer. */
#define SB_HOLE_MIN_MS 25u
#define SB_HOLE_MAX_MS 250u
u32 sb_ms_bucket(u32 ticks);                /* the bucket of a delay in ticks, as for ack */
extern struct sb_stats sb_stats;

#endif
