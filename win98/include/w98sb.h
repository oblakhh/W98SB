/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * w98sb.h - what W98SB.VXD and its Win32 helper share (docs/design.md section 7,
 * "Helper protocol"). Fixed-width fields only; compiled by Open Watcom
 * (VxD), MinGW (helper) and the host's GCC (tests).
 */
#ifndef W98SB_H
#define W98SB_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed short s16;
typedef signed int s32;
typedef unsigned long long u64;

#define W98SB_DEVICE      "\\\\.\\W98SB"      /* CreateFile name of the static VxD */
#define W98SB_VERSION     2u                  /* 2: the direct path (struct w98sb_direct, the DS ioctls) */
#define W98SB_MAGIC       0x42533839u         /* "98SB" */

/* DeviceIoControl codes */
#define W98SB_IOCTL_INFO  1u                  /* out: struct w98sb_info */
/* The direct path (docs/design.md section 11): the helper hands the VxD a
 * DirectSound buffer, and the VxD writes the digital sound into it. */
#define W98SB_IOCTL_DS_ATTACH 4u              /* in: struct w98sb_ds_attach, out: u32 W98SB_DS_ERR_* (0: writing starts
                                                 with the first pair) */
#define W98SB_IOCTL_DS_DETACH 5u              /* the VxD stops writing and clears the buffer. in (optional): u32,
                                                 nonzero: the buffer may be gone, it is not touched any more */
#define W98SB_IOCTL_DS_TIME   6u              /* out: u32, the VxD's clock (ticks) */
#define W98SB_IOCTL_DS_PAIR   7u              /* in: struct w98sb_ds_pair */
#define W98SB_IOCTL_TIMERFIX  8u              /* in: u32, 0: the timer fix rests, else it acts (where its hooks are installed) */
#define W98SB_FIX_WHY_OFF     1u              /* switched off in the registry when Windows started */
#define W98SB_FIX_WHY_VERSION 2u              /* not the VTD it was made for */
#define W98SB_FIX_WHY_HOOK    3u              /* a hook could not be installed */

/* The buffer is 16-bit signed stereo and plays in a loop at rate frames per
 * second. The helper puts the two magic words at its start and at its end;
 * the VxD writes only when it reads them there. */
#define W98SB_DS_MAGIC0   0x42533839u
#define W98SB_DS_MAGIC1   0x21525744u
struct w98sb_ds_attach {
    u32 addr;               /* the buffer's first byte, as Lock gave it: above 2 GB */
    u32 bytes;              /* 4 per frame */
    u32 rate;
    u32 lead_ms;            /* sound is written this far beyond the write cursor: 1 to 200 */
    u32 gain;               /* the make-up gain, 4.12 fixed point (4096: none) */
    u32 lead_max_ms;        /* the lead may grow to this by itself; lead_ms or less: it stays (a helper that
                               sends the structure without this field gets the same) */
};
#define W98SB_DS_ATTACH_MIN 20u         /* bytes of the structure up to gain */
struct w98sb_ds_pair {
    u32 time;               /* W98SB_IOCTL_DS_TIME's answer from just before GetCurrentPosition */
    u32 play, write;        /* what GetCurrentPosition gave, in bytes */
};
enum { W98SB_DS_OK, W98SB_DS_ERR_RANGE, W98SB_DS_ERR_FORMAT, W98SB_DS_ERR_MAGIC, W98SB_DS_ERR_LOCK };

struct w98sb_info {
    u32 version;            /* W98SB_VERSION */
    u32 shm;                /* linear address of struct w98sb_shm, valid in every process */
    u32 shm_bytes;
    u32 ring_bytes;
};

#define W98SB_TICK_HZ     1193182u            /* time stamps: the card's clock, in VTD_Get_Real_Time's unit */
#define W98SB_RING_BYTES  0x40000u            /* 256 KB, a power of two */
#define W98SB_LOG_BYTES   0x4000u

/* One record in the ring: this header, then len payload bytes, padded to 4. */
struct w98sb_rec {
    u8  type;               /* W98SB_REC_* */
    u8  flags;
    u16 len;
    u32 time;               /* ticks */
};
#define W98SB_REC_PCM     1   /* payload: u32 rate (frames/s), then samples; flags W98SB_PCM_* */
#define W98SB_REC_STOP    2   /* the transfer ended or was paused (flush) */
#define W98SB_REC_OPL     3   /* payload: u8 array (0/1), u8 reg, u8 value, u8 0 */
#define W98SB_REC_MIDI    4   /* payload: MIDI bytes */
#define W98SB_REC_RESET   5   /* DSP reset (flags 1), OPL reset (2), MPU reset (4) */
#define W98SB_REC_DAC     6   /* direct DAC (DSP 10h): one unsigned 8-bit sample */

#define W98SB_PCM_16BIT   1
#define W98SB_PCM_STEREO  2
#define W98SB_PCM_SIGNED  4

/* Profiling counters (the words up to the mixer at 0x100, a fixed size, so
 * the layout stays): the VxD fills them, W98SBH /DUMP reports them.
 * Cycles are the CPU's time stamp counter; "k" fields count 1024 cycles.
 * The helper asks for a reset by incrementing zero_req; the VxD then clears
 * everything and notes the time stamp counter in zero_tsc. */
#define W98SB_PROF_MAGIC  0x31524650u         /* "PFR1" */
#define W98SB_PROF_CLASSES 10                 /* DSP reset, read data, write/status, read status (8-bit ack),
                                                 16-bit ack, mixer, other SB ports, OPL, MPU, DMA */
struct w98sb_prof {
    u32 magic;
    volatile u32 zero_req;
    u32 zero_tsc_lo, zero_tsc_hi;
    u32 io_n[W98SB_PROF_CLASSES];        /* trapped accesses */
    u32 io_kcyc[W98SB_PROF_CLASSES];     /* time in the trap handler */
    u32 io_max;                          /* longest trap, cycles */
    u32 poll_kcyc;                       /* of that: catching up with the transfer (sb_poll) */
    u32 tick_n, tick_kcyc, tick_max;     /* the 1 ms time-out */
    u32 irq_req, irq_dlv, irq_dlv_kcyc, irq_dlv_max;    /* request -> the VM's handler starts */
    u32 irq_iret, irq_iret_to, irq_isr_kcyc, irq_isr_max; /* handler start -> its IRET (Prof=1 only) */
    u32 cpu_flags;                       /* 1: APERF/MPERF read, 2: core/package C-state residency read */
    u32 aperf_k, mperf_k;                /* since zero_tsc: cycles at the actual / the nominal clock, in C0 */
    u32 core_c3_k, core_c6_k;            /* time in core C3 / C6, in TSC units (Nehalem/Westmere MSRs 3FCh/3FDh) */
};
#define W98SB_PROF_WORDS  42

/* Interrupt timing, always counted. Delays in ms: <=1, <=3, <=6, <=12, <=24,
 * <=48, more. The helper reports them when the shared memory it was given
 * (W98SB_IOCTL_INFO's shm_bytes) reaches this far. */
#define W98SB_DIAG_MAGIC   0x47414944u          /* "DIAG" */
#define W98SB_DIAG_BUCKETS 7
struct w98sb_diag {
    u32 magic;
    volatile u32 late;                          /* block ends before the previous interrupt was acknowledged */
    volatile u32 ack_ms[W98SB_DIAG_BUCKETS];    /* block end -> the program's acknowledgement (DSP 0Eh/0Fh read) */
    volatile u32 dlv_ms[W98SB_DIAG_BUCKETS];    /* request -> delivered to the VM (VPICD / Simulate_Int) */
    volatile u32 isr_ms[W98SB_DIAG_BUCKETS];    /* delivered -> the handler's IRET (mode 2; mode 1 with Prof=1) */
    volatile u32 coalesced;                     /* mode 2: a request came while the handler ran (delivered after its IRET) */
    volatile u32 masked;                        /* mode 2: delivered while the VM had the IRQ masked in its virtual PIC */
    volatile u32 higher;                        /* mode 2: delivered while a higher-priority IRQ was in service in the VM */
    volatile u32 v86;                           /* mode 2: delivered while the VM ran in V86 mode (not protected mode) */
    volatile u32 ack_idle;                      /* acknowledgements while a transfer ran but no interrupt was pending */
    volatile u32 v86_pm;                        /* mode 2: of v86, while a protected-mode program was present (its handler missed it) */
    volatile u32 deferred;                      /* mode 2: held back because a protected-mode program was in V86 mode */
    volatile u32 def_ms[W98SB_DIAG_BUCKETS];    /* mode 2: how long such an interrupt was held back */
    volatile u32 lower;                         /* mode 2: delivered while a lower-priority IRQ was in service (the game's EOI may end that one) */
    volatile u32 pm_miss;                       /* mode 2: an event that waited for protected mode found the VM in V86 mode (its time-out ran out) */
};

/* The direct path's state and counters (the VxD writes, the helper reports). */
#define W98SB_DS_OFF      0   /* no buffer: digital sound goes to the ring */
#define W98SB_DS_WAIT     1   /* a buffer, no cursor pair yet: still the ring */
#define W98SB_DS_ON       2   /* the VxD writes the buffer (transfers at its rate; others go to the ring) */
enum { W98SB_DS_WHY_NONE, W98SB_DS_WHY_HELPER, W98SB_DS_WHY_STALE, W98SB_DS_WHY_CLOSED, W98SB_DS_WHY_EXIT };
#define W98SB_DS_BUCKETS  8   /* time between two time-outs: up to 1.5, 2, 3, 5, 10, 20, 50 ms, more */
struct w98sb_direct {
    volatile u32 state;         /* W98SB_DS_* */
    volatile u32 why;           /* why it last stopped: W98SB_DS_WHY_* */
    volatile u32 attaches;
    volatile u32 rate, lead, dist;  /* the buffer's rate; frames kept beyond the write cursor; write minus play cursor */
    volatile u32 frames;        /* frames of the DOS program's sound taken (written or lost) */
    volatile u32 ring_chunks;   /* chunks that went to the ring while a buffer was attached (another rate) */
    volatile u32 gaps;          /* polls whose sound came after the play cursor had passed its place */
    volatile u32 lost;          /* the frames not written because of that */
    volatile u32 gap_max;       /* the most in one poll */
    volatile u32 unsafe;        /* frames written between the play and the write cursor */
    volatile u32 starts;        /* a stream started (the first sound, or after a pause) */
    volatile u32 resyncs;       /* started anew because the lead was off */
    volatile u32 drops, dups;   /* drift: single frames left out, repeated */
    volatile u32 limited;       /* samples the soft limiter bent */
    volatile s32 ahead_min, ahead_max;  /* frames beyond the write cursor after a time-out's poll */
    volatile u32 ahead_sum, ahead_n;
    volatile u32 tick_hist[W98SB_DS_BUCKETS];   /* time between two time-outs while a stream ran */
    volatile u32 tick_max;      /* the longest, in ticks */
    volatile u32 pairs, pairs_slow;     /* cursor pairs taken, dropped because the helper was interrupted between */
    volatile u32 pair_gap_max;  /* the longest time without a fresh pair, ticks */
    volatile u32 err_sum, err_big, err_far;  /* reported minus extrapolated play cursor: |frames| summed, more than
                                                5 ms away, the cursor set anew (five in a row more than 20 ms away) */
    volatile u32 lead_ups, lead_downs;  /* the automatic lead: grown, come down a step */
    volatile u32 lead_top, lead_limit;  /* the highest lead so far and the limit, frames */
};

/* The card's clock (docs/design.md section 15). */
#define W98SB_CLK_MAGIC 0x4B4C4353u     /* "SCLK" */
struct w98sb_clock {
    u32 magic;
    volatile u32 mode;          /* 0 VTD_Get_Real_Time, 1 the CPU's time stamp counter */
    volatile u32 khz, windows;  /* the counter's rate, and how many 250 ms windows it took to measure it */
    volatile u32 back;          /* times the clock would have stepped back */
    volatile u32 run_ms;        /* time between time-outs of a running transfer, summed */
    volatile u32 vtd_lost_ms, vtd_ahead_ms; /* what VTD_Get_Real_Time lost and gained against the clock in that time */
    volatile u32 tick_hist[8];  /* the time between two such time-outs: <=1.5 ms, 2, 3, 5, 10, 20, 50, more */
    volatile u32 tick_max;      /* the longest, ticks */
    volatile s32 time_done_ms;  /* written by the helper: what it has taken out of Windows' time of day so far */
    /* the timer fix (docs/design.md section 15) */
    volatile u32 fix;           /* bit 0: the hooks are installed, bit 1: they act, bits 8-15: W98SB_FIX_WHY_* when not installed */
    volatile u32 fix_cw;        /* control words for the timer's counter 0 seen */
    volatile u32 fix_starts;    /* the chip started anew for one */
    volatile u32 fix_alone;     /* counts that came without one, left to VTD */
    volatile u32 fix_waited;    /* of the starts, after waiting for a period's end */
    volatile u32 fix_missed;    /* that end did not come in time: left to VTD */
    volatile s32 fix_ms;        /* how far VTD's clock is ahead by the starts, ms (the time of day is set back by this much) */
    volatile s32 fix_sys_ms;    /* milliseconds kept from Windows' millisecond clock, less those added */
};

/* What the DOS program sees of time while it plays (docs/design.md section
 * 14, "Is the program held up?"). Spacings as elsewhere: <=1.5 ms, 2, 3, 5,
 * 10, 20, 50, more. Times in a handler: <=10 us, 20, 50, 100, 200, 500,
 * 1000, more (counted where the time stamp counter's rate is known). */
#define W98SB_TRACE_MAGIC 0x43415254u   /* "TRAC" */
struct w98sb_trace {
    u32 magic;
    volatile u32 io_hist[8];    /* the time between two port accesses of the program while a transfer runs */
    volatile u32 io_max;        /* the longest, ticks */
    volatile u32 trap_hist[8];  /* the time W98SB took for one of them */
    volatile u32 trap_max;      /* us */
    volatile u32 tick_hist[8];  /* and for one time-out */
    volatile u32 tick_max;      /* us */
};

struct w98sb_shm {
    u32 magic;              /* 0x00 W98SB_MAGIC */
    u32 version;            /* 0x04 */
    u32 ring_bytes;         /* 0x08 */
    volatile u32 wr;        /* 0x0C bytes ever written to the ring (the VxD); position = wr % ring_bytes */
    volatile u32 rd;        /* 0x10 the helper's position (information for the VxD's statistics) */
    volatile u32 helper;    /* 0x14 the helper's heartbeat (it counts up while it runs) */
    volatile u32 log_wr;    /* 0x18 bytes ever written to log[] */
    u32 cfg_port, cfg_irq, cfg_dma, cfg_hdma, cfg_mpu;     /* 0x1C.. what the VxD emulates */
    u32 irq_mode;           /* 0x30 0 = not claimed yet, 1 = VPICD virtual IRQ, 2 = Simulate_Int, 3 = none (taken) */
    volatile u32 stat_irqs, stat_blocks, stat_pcm_bytes, stat_opl, stat_midi, stat_io;
    volatile u32 stat_dma_stall, stat_ticks, stat_late_ms;
    struct w98sb_prof prof; /* 0x58, W98SB_PROF_WORDS words: up to 0x100 */
    u8  mixer[256];         /* 0x100 the SB16 mixer registers as the DOS program set them */
    u8  log[W98SB_LOG_BYTES];
    u8  ring[W98SB_RING_BYTES];
    struct w98sb_diag diag;
    struct w98sb_direct direct;
    volatile u32 irq_again;     /* mode 1: requests made again by the 20 ms watchdog (appended: the layout before it stays) */
    volatile u32 irq_held;      /* mode 1: requests that waited for the handler's IRET */
    volatile u32 irq_nested;    /* mode 1: the handler started again before its IRET */
    volatile u32 irq_iret_to;   /* mode 1: VPICD gave up waiting for the IRET (100 ms) */
    volatile u32 irq_in_irq0;   /* mode 1: the handler started while IRQ 0 was in service in the VM's virtual PIC */
    volatile u32 card_held, card_held_ms;   /* polls that came later than the core allows, and the time the card
                                               stood still for them */
    volatile u32 other_vm_ms;   /* the longest run of time-outs during a transfer with another VM executing, ms */
    struct w98sb_clock clk;     /* appended */
    struct w98sb_trace trace;   /* appended */
};

#endif
