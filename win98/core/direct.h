/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * direct.h - the direct path: the DOS program's digital sound written
 * straight into a looping DirectSound buffer (16-bit signed stereo) the
 * helper lends (docs/design.md section 11, "The direct path"). Portable C
 * like the core: the VxD is one environment (win98/vxd/main.c checks and
 * locks the memory), win98/tests/test_direct.c another.
 *
 * Time is the core's: the card's clock in units of 1/W98SB_TICK_HZ s.
 */
#ifndef DIRECT_H
#define DIRECT_H

#include "w98sb.h"

#define DSD_STALE_MS    3000u   /* no fresh cursor pair for this long: the buffer is given up */
#define DSD_BACK_MS     10u     /* silence is written up to this far behind the play cursor */
#define DSD_JUMP_MS     10u     /* a lead this much too long is cut at once (a shorter one frame by frame) */
#define DSD_ADJ_MS      10u     /* at most one frame is left out or repeated per this time */
#define DSD_PAIR_SLOW_MS 2u     /* a pair that took the helper longer than this says nothing */
/* The automatic lead (docs/design.md section 14): AUTO_GAPS gaps within
 * WINDOW_MS make the lead grow by what the worst of them lacked and
 * MARGIN_MS, up to the limit, and so do AUTO_GAPS pieces that began behind
 * the write cursor within SHORT_MS, and AUTO_JUMPS pieces much longer than
 * the lead; CALM_MS without any of them take STEP_MS off again, down to
 * what the pieces of that time need, and to where it started. */
#define DSD_AUTO_WINDOW_MS 2000u
#define DSD_AUTO_SHORT_MS  10000u
#define DSD_AUTO_GAPS      4u
#define DSD_AUTO_JUMPS     3u
#define DSD_AUTO_MARGIN_MS 2u
#define DSD_AUTO_CALM_MS   30000u
#define DSD_AUTO_STEP_MS   1u
#define DSD_MIN_FRAMES  4096u
#define DSD_MAX_FRAMES  262144u

/* st: the counters (shared memory); mixer: the SB16 mixer's 256 registers */
void dsd_init(struct w98sb_direct *st, const u8 *mixer);
/* base: frames * 4 bytes the caller has checked and locked. Clears the
 * buffer. 0: taken, or W98SB_DS_ERR_FORMAT. */
u32  dsd_attach(u8 *base, u32 frames, u32 rate, u32 lead_ms, u32 gain, u32 now);
/* After an attach: the lead may grow by itself up to max_ms (docs/design.md
 * section 14). A lead it had grown to before, less what the time since has
 * taken off, is taken up again. Without this call the lead stays as given. */
void dsd_lead_max(u32 max_ms, u32 now);
/* Another program owns the card: the lead the last one had grown to is not taken up again. */
void dsd_forget(void);
/* Forgets the buffer (why: W98SB_DS_WHY_*); with wipe, clears it first.
 * Wipe only when the caller knows the memory is still the buffer. */
void dsd_detach(u32 why, int wipe);
u32  dsd_why(void);     /* why it was last forgotten */
int  dsd_attached(void);
/* The cursors GetCurrentPosition gave (bytes) at about t0 (now: on arrival). */
void dsd_pair(u32 t0, u32 play, u32 write, u32 now);
/* n bytes of a transfer's sound taken at now. 1: written (or lost, when it
 * came too late); 0: not ours, it goes to the ring. */
int  dsd_pcm(u8 flags, u32 rate, u32 now, const u8 *data, u32 n);
/* The 1 ms time-out, after the core's poll at the same now. */
void dsd_tick(u32 now);

#endif
