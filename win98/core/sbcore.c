/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * sbcore.c - Sound Blaster 16 (DSP 4.05) as a DOS program sees it at its
 * ports: DSP, mixer, the OPL3 register interface and the MPU-401 in UART
 * mode. Sample data and register writes leave through sbh_out as records
 * for the helper; the DMA position and the block-end interrupt follow the
 * clock alone, never the helper (docs/design.md section 4, "Data path and timing model").
 *
 * Written for this project from the Sound Blaster Series Hardware
 * Programming Guide's register descriptions; VSBHDA and DOSBox were read
 * for behaviour, no code taken. ADPCM is decoded behind adpcm.h by the
 * implementation the build links (docs/design.md section 17, "ADPCM playback").
 *
 * C99 subset both GCC and Open Watcom compile (no VLAs, no compound
 * literals); single instance, not reentrant: the VxD calls it from the I/O
 * traps and from its time-out, which never interleave.
 */
#include "sbcore.h"
#include "adpcm.h"

#define HZ          W98SB_TICK_HZ
#define CHUNK       1024u

struct sb_stats sb_stats;

static struct {
    struct sb_cfg cfg;
    u8 *mix;
    u8 mix_idx;

    /* DSP */
    u8 reset_latch;
    u8 out[64];
    u32 out_rd, out_n;
    u8 last_out;
    u8 cmd, need, have, par[4];
    u8 speaker, test_reg;
    u32 rate;               /* frames per second */
    u32 block8;             /* DSP 48h: bytes per block - 1 */

    /* the transfer */
    u8 active, paused, autoinit, exit_auto, silence;
    u8 brief;               /* a short single block whose end the environment announces (sbh_brief) */
    u8 flags;               /* W98SB_PCM_* */
    u8 bpf;                 /* bytes per frame */
    u8 adpcm;               /* 0: PCM; ADPCM_*: the DMA bytes are Creative ADPCM codes */
    u8 spb;                 /* samples a DMA byte holds: 1 for PCM, 2, 3 or 4 for ADPCM */
    u8 ad_ref;              /* the next DMA byte is the reference byte */
    u32 ad_credit;          /* samples whose time has passed and that did not fill a byte yet */
    u8 irq16;               /* which status bit the block end sets */
    u32 chan;
    u32 block_bytes, left;
    u32 t_last, frac;
    u8 pend8, pend16, pendmpu;
    u8 backlog;             /* block ends that came while the previous interrupt was not acknowledged yet */
    u32 t_end[8];           /* when the block ends not acknowledged yet came (statistics) */
    u32 t_end_rd, t_end_n;

    /* OPL */
    struct opl_front {                      /* what a program sees at the chip's ports */
        u8 addr[2];
        u8 t1, t2, ctl, stat;
        u32 t1_start, t2_start;
        u32 t1_reads, t2_reads;             /* status reads since the timer (re)started */
    } opl[2];                               /* SB_OPL_DOS: the DOS VMs', SB_OPL_SYS: the System VM's */
    volatile u8 *opl_regs;                  /* the chip's registers as last written (sb_opl_regs), or 0 */

    /* MPU-401 */
    u8 mpu_q[8];
    u32 mpu_rd, mpu_n;
    u8 mpu_uart;
} s;

static u8 chunk[CHUNK];
static u8 decoded[CHUNK];   /* a chunk of ADPCM bytes as 8-bit samples */
static struct adpcm ad;     /* the ADPCM decoder's state (adpcm.h) */

/* ------------------------------------------------------------ interrupt line */
static void irq_update(int edge)
{
    s.mix[0x82] = (u8)((s.pend8 ? 1 : 0) | (s.pend16 ? 2 : 0) | (s.pendmpu ? 4 : 0));
    if (edge) { sb_stats.irqs++; sbh_irq(1); }
    else if (!s.mix[0x82]) sbh_irq(0);
}

/* ------------------------------------------------------------ mixer */
static u8 irq_bits(u32 irq) { return (u8)(irq == 2 || irq == 9 ? 1 : irq == 5 ? 2 : irq == 7 ? 4 : 8); }

static void mixer_reset(void)
{
    u32 i;
    for (i = 0; i < 0x80; i++) s.mix[i] = 0;
    /* master at the SB16's reset level (24 of 31, -14 dB); voice and FM at
       full: a game that never sets the mixer (Comanche 3) would otherwise
       play at -28 dB, far below one that sets its effects to the maximum */
    s.mix[0x30] = s.mix[0x31] = 0xC0;       /* master */
    s.mix[0x32] = s.mix[0x33] = 0xF8;       /* voice */
    s.mix[0x34] = s.mix[0x35] = 0xF8;       /* FM */
    s.mix[0x36] = s.mix[0x37] = 0x00;       /* CD */
    s.mix[0x38] = s.mix[0x39] = 0x00;       /* line */
    s.mix[0x3C] = 0x1F;                     /* output switches */
    s.mix[0x3D] = 0x15; s.mix[0x3E] = 0x0B; /* input switches */
    s.mix[0x44] = s.mix[0x45] = 0x80;       /* treble */
    s.mix[0x46] = s.mix[0x47] = 0x80;       /* bass */
    s.mix[0x80] = irq_bits(s.cfg.irq);
    s.mix[0x81] = (u8)((1u << s.cfg.dma) | (s.cfg.hdma != s.cfg.dma ? (1u << s.cfg.hdma) : 0));
}

/* the SB Pro's nibble registers are views of the SB16's 5-bit ones */
static u8 mixer_pair(u32 l) { return (u8)((s.mix[l] & 0xF0) | (s.mix[l + 1] >> 4)); }
static void mixer_set_pair(u32 l, u8 v) { s.mix[l] = (u8)(v & 0xF0); s.mix[l + 1] = (u8)(v << 4); }

static u8 mixer_read(void)
{
    switch (s.mix_idx) {
    case 0x04: return mixer_pair(0x32);
    case 0x22: return mixer_pair(0x30);
    case 0x26: return mixer_pair(0x34);
    case 0x28: return mixer_pair(0x36);
    case 0x2E: return mixer_pair(0x38);
    case 0x0A: return (u8)(s.mix[0x3A] >> 5);
    default:   return s.mix[s.mix_idx];
    }
}

static void mixer_write(u8 v)
{
    switch (s.mix_idx) {
    case 0x00: mixer_reset(); break;
    case 0x04: mixer_set_pair(0x32, v); break;
    case 0x22: mixer_set_pair(0x30, v); break;
    case 0x26: mixer_set_pair(0x34, v); break;
    case 0x28: mixer_set_pair(0x36, v); break;
    case 0x2E: mixer_set_pair(0x38, v); break;
    case 0x0A: s.mix[0x3A] = (u8)(v << 5); break;
    case 0x80: case 0x81: case 0x82: break; /* the resources are the VxD's configuration */
    default:   s.mix[s.mix_idx] = v; break;
    }
}

/* ------------------------------------------------------------ ADPCM */
#define ADPCM_REF   0x80    /* with the kind, for xfer_start: the transfer starts with a reference byte */

/* n DMA bytes into samples: s.spb for each byte, one for the reference byte. Returns the samples. */
static u32 adpcm_bytes(const u8 *src, u32 n, u8 *dst)
{
    u32 i = 0, m = 0;
    if (n && s.ad_ref) {
        s.ad_ref = 0;
        adpcm_reference(&ad, src[0]);
        dst[m++] = src[0];
        i = 1;
    }
    for (; i < n; i++) m += adpcm_decode(&ad, s.adpcm, src[i], dst + m);
    return m;
}

/* ------------------------------------------------------------ the transfer */
static void xfer_stop(u32 now)
{
    if (s.active) sbh_out(W98SB_REC_STOP, 0, now, 0, 0, 0, 0);
    s.active = s.paused = s.autoinit = s.exit_auto = 0;
}

static void xfer_bytes(u32 now, u32 bytes);

static void xfer_start(u32 now, u8 flags, u8 autoinit, u32 block_bytes, u8 silence, u8 adpcm)
{
    /* ADPCM: a reference byte starts the decoder anew, a block without one goes on from the block before */
    s.adpcm = (u8)(adpcm & 0x7F);
    s.spb = (u8)(s.adpcm == ADPCM_4 ? 2 : s.adpcm == ADPCM_26 ? 3 : s.adpcm == ADPCM_2 ? 4 : 1);
    s.ad_ref = (u8)((adpcm & ADPCM_REF) ? 1 : 0);
    s.ad_credit = 0;
    s.flags = flags;
    s.bpf = (u8)(((flags & W98SB_PCM_16BIT) ? 2 : 1) * ((flags & W98SB_PCM_STEREO) ? 2 : 1));
    s.irq16 = (u8)((flags & W98SB_PCM_16BIT) ? 1 : 0);
    s.chan = (flags & W98SB_PCM_16BIT) ? s.cfg.hdma : s.cfg.dma;
    s.autoinit = autoinit;
    s.exit_auto = 0;
    s.backlog = 0;
    s.t_end_n = 0;
    s.silence = silence;
    s.block_bytes = s.left = block_bytes;
    s.brief = 0;
    s.paused = 0;
    s.t_last = now;
    s.frac = 0;
    s.active = 1;
    if (s.rate < 4000) s.rate = 4000;
    if (s.rate > 48000) s.rate = 48000;
    if (!silence) sbh_dma_prepare(s.chan);
    sbh_log("dsp: play %u Hz flags %x %s block %u bytes on DMA %u at tick %x", s.rate, flags,
            autoinit ? "auto-init" : "single", block_bytes, s.chan, now);
    if (s.adpcm) sbh_log("dsp: ADPCM, %u samples a byte%s", s.spb, s.ad_ref ? ", reference byte" : "");
    sbh_wake();
    /* A single block shorter than 1 ms ends a few instructions after the
     * command (sbh_brief), or within it: programs that test the card with a
     * block of one byte wait for its interrupt in a counted loop, which a fast
     * CPU leaves long before the time-out runs (docs/design.md section 9,
     * "Findings that shaped the design"). */
    if (!autoinit && (u64)(block_bytes / s.bpf) * s.spb * 1000u < s.rate) {
        if (sbh_brief()) s.brief = 1;
        else xfer_bytes(now, s.left);
    }
}

void sb_brief_end(u32 now)
{
    if (s.active && s.brief && !s.paused) xfer_bytes(now, s.left);
    s.brief = 0;
}

/* The end of a block. A poll that came late may find several: the program
 * gets one interrupt for each (the next when it has acknowledged the one
 * before), so its count of blocks stays right; a card would have raised
 * them one by one. */
u32 sb_ms_bucket(u32 ticks)
{
    u32 ms = (u32)(((u64)ticks * 1000u) / HZ);
    return ms <= 1 ? 0 : ms <= 3 ? 1 : ms <= 6 ? 2 : ms <= 12 ? 3 : ms <= 24 ? 4 : ms <= 48 ? 5 : 6;
}

static void block_irq(u32 now)
{
    u8 *pend = s.irq16 ? &s.pend16 : &s.pend8;
    if (s.t_end_n < 8) { s.t_end[(s.t_end_rd + s.t_end_n) & 7] = now; s.t_end_n++; }
    if (*pend) {
        sb_stats.late++;
        if (s.backlog < 8) s.backlog++;
        sbh_irq(1);             /* still not acknowledged: ask again, in case the request got lost */
        return;
    }
    *pend = 1;
    irq_update(1);
}

static void irq_ack(int is16, u32 now)
{
    u8 *pend = is16 ? &s.pend16 : &s.pend8;
    if (!*pend) { if (s.active) sb_stats.ack_idle++; return; }
    if (s.t_end_n && s.irq16 == (u8)is16) {
        sb_stats.ack[sb_ms_bucket(now - s.t_end[s.t_end_rd])]++;
        s.t_end_rd = (s.t_end_rd + 1) & 7;
        s.t_end_n--;
    }
    *pend = 0;
    irq_update(0);
    if (s.backlog && s.irq16 == (u8)is16) { s.backlog--; *pend = 1; irq_update(1); }
}

/* the transfer moves on by this many bytes */
static void xfer_bytes(u32 now, u32 bytes)
{
    u32 n, got;
    while (bytes && s.active) {
        n = bytes;
        if (n > s.left) n = s.left;
        if (n > CHUNK / s.spb) n = CHUNK / s.spb;
        if (s.silence) {
            got = n;
        } else {
            got = sbh_dma_read(s.chan, chunk, n);
            if (got) {
                u32 rate = s.rate, m = got;
                const u8 *pcm = chunk;
                if (s.adpcm) { m = adpcm_bytes(chunk, got, decoded); pcm = decoded; }
                if (!sbh_pcm(s.flags, rate, now, pcm, m)) sbh_out(W98SB_REC_PCM, s.flags, now, &rate, 4, pcm, m);
                sb_stats.pcm_bytes += m;
            }
        }
        s.left -= got;
        bytes -= got;
        if (!s.left) {
            sb_stats.blocks++;
            if (s.autoinit && !s.exit_auto) s.left = s.block_bytes;
            else xfer_stop(now);
            block_irq(now);
        }
        if (got < n) {          /* the channel gives nothing: the DSP waits, as with DREQ unanswered */
            sb_stats.stall++;
            break;
        }
    }
}

/* A late poll: how much of the lost time the card makes up for
 * (docs/design.md section 4). Neither the time-out nor a port access came,
 * so nothing ran for that long, the program neither. A program that fills a
 * looping DMA buffer behind the position it reads (Epic Pinball's mixer, in
 * its timer interrupt) has one lap of that buffer as its reserve, 46 ms at
 * the least there: a card that made up for a hole of 60 ms at once would
 * play sound of a lap ago. So with a looping buffer the card moves on by
 * half a lap at most. A program with a long buffer that keeps its own time
 * (Sierra's driver: 1.1 s, refilled from a 60 Hz tick, no port access
 * between two interrupts) gets all of the lost time back, up to 250 ms, as
 * a transfer without a looping buffer does. */
static u32 max_dt(void)
{
    u32 lap = s.silence ? 0 : sbh_dma_lap(s.chan), lim = HZ / 1000u * SB_HOLE_MAX_MS, half;
    if (!lap || !s.rate || !s.bpf) return lim;
    half = (u32)(((u64)lap * s.spb * HZ) / ((u64)s.rate * s.bpf * 2u));
    if (half < HZ / 1000u * SB_HOLE_MIN_MS) half = HZ / 1000u * SB_HOLE_MIN_MS;
    return half < lim ? half : lim;
}

static void xfer_run(u32 now)
{
    u32 dt, frames, bytes;
    u64 acc;
    if (!s.active || s.paused) { s.t_last = now; return; }
    dt = now - s.t_last;
    s.t_last = now;
    if (dt > HZ / 1000u * SB_HOLE_MIN_MS) {      /* late: by more than the card makes up for? */
        u32 lim = max_dt();
        if (dt > lim) { sb_stats.held++; sb_stats.held_ticks += dt - lim; dt = lim; }
    }
    acc = (u64)dt * s.rate + s.frac;
    frames = (u32)(acc / HZ);
    s.frac = (u32)(acc % HZ);
    if (!s.adpcm) { xfer_bytes(now, frames * s.bpf); return; }
    /* ADPCM: a byte is taken when the time of all its samples has passed, the reference byte after one sample's */
    frames += s.ad_credit;
    bytes = 0;
    if (s.ad_ref && frames) { bytes = 1; frames--; }
    if (!s.ad_ref || bytes) { bytes += frames / s.spb; frames %= s.spb; }
    s.ad_credit = frames;
    xfer_bytes(now, bytes);
}

/* ------------------------------------------------------------ DSP */
static void dsp_out(u8 v)
{
    if (s.out_n < sizeof s.out) {
        s.out[(s.out_rd + s.out_n) % sizeof s.out] = v;
        s.out_n++;
    }
}

static void dsp_reset(u32 now)
{
    xfer_stop(now);
    s.out_rd = s.out_n = 0;
    s.cmd = s.need = s.have = 0;
    s.speaker = 0;
    s.rate = 11025;
    s.block8 = 0x7FF;
    s.pend8 = s.pend16 = s.backlog = 0;
    s.t_end_n = 0;
    adpcm_reset(&ad);
    irq_update(0);
    dsp_out(0xAA);
    sbh_out(W98SB_REC_RESET, 1, now, 0, 0, 0, 0);
}

/* parameter bytes a command takes */
static u8 dsp_params(u8 c)
{
    if (c >= 0xB0 && c <= 0xCF) return 3;
    switch (c) {
    case 0x10: case 0x40: case 0x38: case 0xE0: case 0xE2: case 0xE4: case 0x04: case 0x0F: return 1;
    case 0x14: case 0x16: case 0x17: case 0x24: case 0x41: case 0x42: case 0x48: case 0x74: case 0x75:
    case 0x76: case 0x77: case 0x80: case 0x05: case 0x0E: return 2;
    default: return 0;
    }
}

/* 1xh: 2 bit; 74h, 75h, 7Dh: 4 bit; 76h, 77h, 7Fh: 2.6 bit */
static u8 adpcm_kind(u8 c) { return (u8)((c & 0xF0) == 0x10 ? ADPCM_2 : (c & 2) ? ADPCM_26 : ADPCM_4); }

static void dsp_exec(u32 now)
{
    static const char copyright[] = "COPYRIGHT (C) CREATIVE TECHNOLOGY LTD, 1992.";
    u8 c = s.cmd;
    u32 len = (u32)s.par[0] | ((u32)s.par[1] << 8), i;

    if (c >= 0xB0 && c <= 0xCF) {           /* SB16: Bx 16-bit, Cx 8-bit; bit 3 input, 2 auto-init */
        u8 mode = s.par[0], fl = 0;
        len = ((u32)s.par[1] | ((u32)s.par[2] << 8)) + 1;
        if (c & 0x08) return;               /* recording: not emulated */
        if ((c & 0xF0) == 0xB0) { fl |= W98SB_PCM_16BIT; len *= 2; }
        if (mode & 0x20) fl |= W98SB_PCM_STEREO;
        if (mode & 0x10) fl |= W98SB_PCM_SIGNED;
        xfer_run(now);
        xfer_start(now, fl, (u8)((c & 0x04) ? 1 : 0), len, 0, 0);
        return;
    }
    switch (c) {
    case 0x10:                              /* direct DAC */
        sbh_out(W98SB_REC_DAC, 0, now, &s.par[0], 1, 0, 0);
        break;
    case 0x14: case 0x91:                   /* 8-bit single cycle (91h: high speed, length from 48h) */
        xfer_run(now);
        xfer_start(now, 0, 0, (c == 0x14 ? len : s.block8) + 1, 0, 0);
        break;
    case 0x1C: case 0x90:                   /* 8-bit auto-init, length from 48h */
        xfer_run(now);
        xfer_start(now, 0, 1, s.block8 + 1, 0, 0);
        break;
    case 0x16: case 0x17: case 0x74: case 0x75: case 0x76: case 0x77:   /* ADPCM single cycle; odd: reference byte */
        xfer_run(now);
        xfer_start(now, 0, 0, len + 1, 0, (u8)(adpcm_kind(c) | ((c & 1) ? ADPCM_REF : 0)));
        break;
    case 0x1F: case 0x7D: case 0x7F:        /* ADPCM auto-init with reference byte, length from 48h */
        xfer_run(now);
        xfer_start(now, 0, 1, s.block8 + 1, 0, (u8)(adpcm_kind(c) | ADPCM_REF));
        break;
    case 0x20: dsp_out(0x80); break;        /* direct ADC: silence */
    case 0x40: s.rate = 1000000u / (256u - s.par[0]); break;
    case 0x41: case 0x42: s.rate = ((u32)s.par[0] << 8) | s.par[1]; break;
    case 0x48: s.block8 = len; break;
    case 0x80:                              /* silence for len + 1 samples, then the interrupt */
        xfer_run(now);
        xfer_start(now, 0, 0, len + 1, 1, 0);
        break;
    case 0xD0: case 0xD5:                   /* pause */
        xfer_run(now);
        if (s.active && !s.paused) { s.paused = 1; sbh_out(W98SB_REC_STOP, 0, now, 0, 0, 0, 0); }
        break;
    case 0xD4: case 0xD6:                   /* continue */
        if (s.active && s.paused) { s.paused = 0; s.t_last = now; s.frac = 0; sbh_wake(); }
        break;
    case 0x45: case 0x47:                   /* continue auto-init */
        s.exit_auto = 0;
        break;
    case 0xD9: case 0xDA:                   /* leave auto-init at the end of this block */
        s.exit_auto = 1;
        break;
    case 0xD1: s.speaker = 1; break;
    case 0xD3: s.speaker = 0; break;
    case 0xD8: dsp_out((u8)(s.speaker ? 0xFF : 0x00)); break;
    case 0xE0: dsp_out((u8)~s.par[0]); break;
    case 0xE1: dsp_out(4); dsp_out(5); break;
    case 0xE3: for (i = 0; i < sizeof copyright; i++) dsp_out((u8)copyright[i]); break;
    case 0xE4: s.test_reg = s.par[0]; break;
    case 0xE8: dsp_out(s.test_reg); break;
    case 0xF2: s.pend8 = 1; irq_update(1); break;
    case 0xF3: s.pend16 = 1; irq_update(1); break;
    case 0xF8: dsp_out(0); break;
    case 0x0F: dsp_out(0); break;           /* ASP register read: no ASP */
    default: break;                         /* the rest: accepted, no effect */
    }
}

static void dsp_write(u8 v, u32 now)
{
    if (s.need) {
        s.par[s.have++] = v;
        if (s.have < s.need) return;
        s.need = 0;
        dsp_exec(now);
        return;
    }
    s.cmd = v;
    s.have = 0;
    s.need = dsp_params(v);
    if (!s.need) dsp_exec(now);
}

u8 sb_read(u32 off, u32 now)
{
    u8 v;
    switch (off) {
    case 0x00: case 0x02: case 0x08: return sb_opl_read(0, now);
    case 0x01: case 0x03: case 0x09: return 0xFF;
    case 0x05: return mixer_read();
    case 0x0A:
        if (s.out_n) {
            s.last_out = s.out[s.out_rd];
            s.out_rd = (s.out_rd + 1) % sizeof s.out;
            s.out_n--;
        }
        return s.last_out;
    case 0x0C: return 0x7F;                 /* always ready for a command */
    case 0x0E:                              /* read status; acknowledges the 8-bit interrupt */
        v = (u8)(s.out_n ? 0xFF : 0x7F);
        irq_ack(0, now);
        return v;
    case 0x0F:                              /* acknowledges the 16-bit interrupt */
        irq_ack(1, now);
        return 0xFF;
    default: return 0xFF;
    }
}

void sb_write(u32 off, u8 v, u32 now)
{
    switch (off) {
    case 0x00: case 0x08: sb_opl_write(0, v, now); break;
    case 0x01: case 0x09: sb_opl_write(1, v, now); break;
    case 0x02: sb_opl_write(2, v, now); break;
    case 0x03: sb_opl_write(3, v, now); break;
    case 0x04: s.mix_idx = v; break;
    case 0x05: mixer_write(v); break;
    case 0x06:
        if (v & 1) s.reset_latch = 1;
        else if (s.reset_latch) { s.reset_latch = 0; dsp_reset(now); }
        break;
    case 0x0C: dsp_write(v, now); break;
    default: break;
    }
}

/* ------------------------------------------------------------ OPL3 register interface
 * The registers go to the helper's synthesizer; here only the two timers,
 * whose overflow flags programs use to detect the chip. Timer 1 counts in
 * 80 us steps, timer 2 in 320 us steps, from the value up to 256.
 * A timer also runs out after enough status reads: each read since its
 * start counts as at least OPL_READ_TICKS (2.5 us). Programs time the wait
 * after starting timer 1 with status reads and with the VGA's retrace
 * (Adlib Tracker II: 36 reads after each write, then a retrace wait); a VM
 * or a windowed DOS box fakes the retrace within a few reads of 3DAh, and on
 * a fast host 37 trapped reads take less than 80 us. On a real PC a trapped
 * read takes about 4 us, so there the real time decides as before. */
#define OPL_READ_TICKS 3u
#define SB_OPL_DOS 0
#define SB_OPL_SYS 1
static u32 opl_period(u8 v, u32 us) { return (u32)(((u64)(256u - v) * us * HZ) / 1000000u); }

static int opl_ran_out(u32 now, u32 start, u32 reads, u32 period)
{
    return now - start >= period || reads * OPL_READ_TICKS >= period;
}

static void opl_timers(struct opl_front *o, u32 now)
{
    if ((o->ctl & 0x01) && !(o->ctl & 0x40) && opl_ran_out(now, o->t1_start, o->t1_reads, opl_period(o->t1, 80))) {
        o->stat |= 0xC0;
        o->t1_start = now;
        o->t1_reads = 0;
    }
    if ((o->ctl & 0x02) && !(o->ctl & 0x20) && opl_ran_out(now, o->t2_start, o->t2_reads, opl_period(o->t2, 320))) {
        o->stat |= 0xA0;
        o->t2_start = now;
        o->t2_reads = 0;
    }
}

static u8 opl_read(struct opl_front *o, u32 idx, u32 now)
{
    if (idx & 1) return 0xFF;
    o->t1_reads++;
    o->t2_reads++;
    opl_timers(o, now);
    return o->stat;                         /* bits 1-2 clear: an OPL3 */
}

static void opl_write(struct opl_front *o, u32 idx, u8 v, u32 now)
{
    u32 a = idx >> 1;
    u8 rec[4];
    if (!(idx & 1)) { o->addr[a] = v; return; }
    if (a == 0) {
        opl_timers(o, now);
        switch (o->addr[0]) {
        case 0x02: o->t1 = v; break;
        case 0x03: o->t2 = v; break;
        case 0x04:
            if (v & 0x80) { o->stat = 0; break; }
            if ((v & 0x01) && !(o->ctl & 0x01)) { o->t1_start = now; o->t1_reads = 0; }
            if ((v & 0x02) && !(o->ctl & 0x02)) { o->t2_start = now; o->t2_reads = 0; }
            o->ctl = v;
            break;
        default: break;
        }
    }
    rec[0] = (u8)a; rec[1] = o->addr[a]; rec[2] = v; rec[3] = 0;
    sbh_out(W98SB_REC_OPL, 0, now, rec, 4, 0, 0);
    /* what reached the synthesizer, from whichever side: a helper that starts later begins with it */
    if (s.opl_regs) s.opl_regs[(a << 8) | o->addr[a]] = v;
    sb_stats.opl++;
}

void sb_opl_regs(volatile u8 *regs) { s.opl_regs = regs; }

u8   sb_opl_read(u32 idx, u32 now) { return opl_read(&s.opl[SB_OPL_DOS], idx, now); }
void sb_opl_write(u32 idx, u8 v, u32 now) { opl_write(&s.opl[SB_OPL_DOS], idx, v, now); }

/* The System VM at 388h..38Bh (docs/design.md section 16): its own index
 * registers, timers and status, so that a Windows program and a DOS program
 * never see each other's half-done register write or timer test. The
 * register writes of both go to the one synthesizer in the order they come. */
u8   sb_opl_sys_read(u32 idx, u32 now) { return opl_read(&s.opl[SB_OPL_SYS], idx, now); }
void sb_opl_sys_write(u32 idx, u8 v, u32 now) { opl_write(&s.opl[SB_OPL_SYS], idx, v, now); }

/* ------------------------------------------------------------ MPU-401, UART mode */
static void mpu_queue(u8 v)
{
    if (s.mpu_n < sizeof s.mpu_q) {
        s.mpu_q[(s.mpu_rd + s.mpu_n) % sizeof s.mpu_q] = v;
        s.mpu_n++;
    }
}

u8 sb_mpu_read(u32 idx, u32 now)
{
    u8 v = 0xFF;
    (void)now;
    if (idx & 1)                            /* status: bit 7 clear = data to read, bit 6 clear = ready */
        return (u8)(s.mpu_n ? 0x3F : 0xBF);
    if (s.mpu_n) {
        v = s.mpu_q[s.mpu_rd];
        s.mpu_rd = (s.mpu_rd + 1) % sizeof s.mpu_q;
        s.mpu_n--;
    }
    return v;
}

void sb_mpu_write(u32 idx, u8 v, u32 now)
{
    if (idx & 1) {                          /* command */
        if (v == 0xFF) {                    /* reset: acknowledged except in UART mode */
            if (!s.mpu_uart) mpu_queue(0xFE);
            s.mpu_uart = 0;
            sbh_out(W98SB_REC_RESET, 4, now, 0, 0, 0, 0);
        } else if (v == 0x3F) {
            s.mpu_uart = 1;
            mpu_queue(0xFE);
        } else if (!s.mpu_uart) {
            mpu_queue(0xFE);
        }
        return;
    }
    sbh_out(W98SB_REC_MIDI, 0, now, &v, 1, 0, 0);
    sb_stats.midi++;
}

/* ------------------------------------------------------------ environment */
void sb_init(const struct sb_cfg *cfg, u8 *mixer)
{
    u32 i;
    u8 *p = (u8 *)&s;
    for (i = 0; i < sizeof s; i++) p[i] = 0;
    s.cfg = *cfg;
    s.mix = mixer;
    for (i = 0; i < 256; i++) s.mix[i] = 0;
    mixer_reset();
    s.rate = 11025;
    s.block8 = 0x7FF;
    s.last_out = 0xAA;
    adpcm_reset(&ad);
}

int sb_poll(u32 now)
{
    xfer_run(now);
    return s.active && !s.paused;
}

void sb_stop(u32 now)
{
    xfer_stop(now);
    s.pend8 = s.pend16 = s.pendmpu = s.backlog = 0;
    s.mix[0x82] = 0;
}
