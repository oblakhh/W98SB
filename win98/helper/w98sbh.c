/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * w98sbh.c - W98SBH.EXE, the Windows side of W98SB.VXD: plays what the DOS
 * program sends to the emulated Sound Blaster (docs/design.md
 * sections 4 and 7).
 *
 *   W98SBH [/WAV file] [/LOG file] [/NODEV] [/Q ms] [/M ms] [/V dB] [/IDLE ms]
 *   W98SBH /STOP                 end the running instance
 *   W98SBH /ZERO                 reset the VxD's profiling counters
 *   W98SBH /DUMP file            write the profiling counters to a file
 *
 * Reads the record ring in the VxD's shared memory: PCM is converted to
 * 44.1 kHz 16-bit stereo, OPL register writes drive Nuked OPL3 at their
 * time stamps, MIDI bytes go to midiOut a fixed delay after their time
 * stamps (/M ms, default 40; 0 sends them as soon as they are read); the
 * digital sound and FM get a make-up gain (/V dB, default 12) and a soft
 * limiter, because the SB16 mixer's levels leave them far below full
 * scale (Windows' own sounds and the MIDI synthesizer are much louder); the
 * mix leaves through waveOut in
 * 10 ms blocks. /WAV records the mix, /LOG saves the VxD's log and the
 * statistics when the helper ends, /NODEV opens no sound device (the mix
 * is then paced by the clock), /Q sets how much sound is kept queued in
 * waveOut (default 60 ms; a driver that plays from a large DMA buffer
 * needs more than that buffer's half, or it plays in bursts).
 * The sound devices stay open only while a DOS program uses the card:
 * waveOut closes after /IDLE ms without anything to play (default 3000,
 * 0 keeps it open), midiOut after ten times as long without MIDI. A card
 * whose driver hangs with Windows then has no stream left to loop.
 *
 * CRT-free (kernel32, user32, winmm), no window.
 */
#include <windows.h>
#include <mmsystem.h>
#include "w98sb.h"
#include "version.h"
#include "nuked/opl3.h"

typedef long long s64;

#define RATE        44100
#define BLOCK       441             /* frames per waveOut block: 10 ms */
#define NBUF        64
#define TARGET      6               /* blocks kept queued in waveOut by default (60 ms); /Q ms changes it */
#define FIFO        32768           /* PCM frames, a power of two (743 ms) */
#define PREBUF      2205            /* 50 ms before a stream starts playing */
#define IDLE_MS     3000            /* waveOut closes after this long with nothing to play; /IDLE ms */
#define FIFO_MAX    17640           /* 400 ms: beyond that the oldest are dropped */
#define POLL_MS     5
#define OPLQ        4096
#define OPL_LAT     (W98SB_TICK_HZ / 50)    /* FM events play 20 ms after their time stamp */
#define OPL_IDLE    (RATE * 5)      /* frames of silence after which the synthesizer rests */
#define MIDIQ       8192            /* MIDI bytes waiting for their time, a power of two */
#define MIDI_LAT    40              /* ms between a MIDI byte's time stamp and its output; /M ms changes it */
#define MAKEUP_DB   12              /* gain on digital sound and FM after the SB mixer; /V dB changes it */
#define KNEE        24576           /* the soft limiter starts here (-2.5 dBFS) */

void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }

static struct w98sb_shm *shm;
static u32 rd;
static HANDLE wavf = INVALID_HANDLE_VALUE;
static u32 wav_bytes;
static const char *log_path;
static int g_target = TARGET;

/* statistics */
static u32 n_pcm_rec, n_pcm_frames, n_opl, n_midi, n_lapped, n_underrun, n_dropped, n_blocks, n_midi_msgs, n_resync;
static u32 max_fifo, max_gap_ms, gaps[6], last_pcm_ms;
static u32 n_wave_open, n_midi_open;
static u32 n_midi_late[6], n_midi_clock, n_limited;
static s32 makeup_db = MAKEUP_DB, makeup = 4096;    /* 4.12 fixed point */
static u32 idle_ms = IDLE_MS;

/* ------------------------------------------------------------ PCM */
static s16 fifo[FIFO][2];
static u32 fifo_rd, fifo_n;
static int playing;
static u32 rs_rate, rs_flags, rs_pos;       /* resampler: position in 1/65536 input frames */
static s16 rs_prev[2];
static int rs_have;

static void fifo_put(s16 l, s16 r)
{
    if (fifo_n >= FIFO) { fifo_rd = (fifo_rd + 1) & (FIFO - 1); fifo_n--; n_dropped++; }
    fifo[(fifo_rd + fifo_n) & (FIFO - 1)][0] = l;
    fifo[(fifo_rd + fifo_n) & (FIFO - 1)][1] = r;
    fifo_n++;
}

static void pcm_in(u32 rate, u32 flags, const u8 *p, u32 len)
{
    u32 bpf = ((flags & W98SB_PCM_16BIT) ? 2 : 1) * ((flags & W98SB_PCM_STEREO) ? 2 : 1), i, step;
    s16 cur[2];
    if (!rate) return;
    if (rate != rs_rate || flags != rs_flags) { rs_rate = rate; rs_flags = flags; rs_pos = 0; rs_have = 0; }
    step = (u32)(((u64)rate << 16) / RATE);
    for (i = 0; i + bpf <= len; i += bpf) {
        const u8 *q = p + i;
        if (flags & W98SB_PCM_16BIT) {
            cur[0] = (s16)(q[0] | (q[1] << 8));
            cur[1] = (flags & W98SB_PCM_STEREO) ? (s16)(q[2] | (q[3] << 8)) : cur[0];
            if (!(flags & W98SB_PCM_SIGNED)) { cur[0] ^= 0x8000; cur[1] ^= 0x8000; }
        } else {
            u8 a = q[0], b = (flags & W98SB_PCM_STEREO) ? q[1] : q[0];
            if (flags & W98SB_PCM_SIGNED) { a ^= 0x80; b ^= 0x80; }
            cur[0] = (s16)((a - 128) << 8);
            cur[1] = (s16)((b - 128) << 8);
        }
        if (!rs_have) { rs_prev[0] = cur[0]; rs_prev[1] = cur[1]; rs_have = 1; }
        /* output frames whose position lies between the previous input frame (0) and this one (65536) */
        while (rs_pos < 65536) {
            s32 f = (s32)rs_pos;
            fifo_put((s16)(rs_prev[0] + (((s32)cur[0] - rs_prev[0]) * f >> 16)),
                     (s16)(rs_prev[1] + (((s32)cur[1] - rs_prev[1]) * f >> 16)));
            rs_pos += step;
        }
        rs_pos -= 65536;
        rs_prev[0] = cur[0]; rs_prev[1] = cur[1];
        n_pcm_frames++;
    }
    if (fifo_n > max_fifo) max_fifo = fifo_n;
    while (fifo_n > FIFO_MAX) { fifo_rd = (fifo_rd + 1) & (FIFO - 1); fifo_n--; n_dropped++; }
}

/* ------------------------------------------------------------ OPL */
static opl3_chip chip;
static struct { u32 time; u16 reg; u8 val; } oplq[OPLQ];
static u32 oplq_rd, oplq_n;
static u32 opl_cur;                 /* the render cursor's time in ticks */
static u32 opl_frac;
static u32 opl_quiet = OPL_IDLE;    /* frames since the last register write */

static void opl_in(u32 time, u32 array, u8 reg, u8 val)
{
    if (oplq_n >= OPLQ) { oplq_rd = (oplq_rd + 1) & (OPLQ - 1); oplq_n--; }
    oplq[(oplq_rd + oplq_n) & (OPLQ - 1)].time = time;
    oplq[(oplq_rd + oplq_n) & (OPLQ - 1)].reg = (u16)((array << 8) | reg);
    oplq[(oplq_rd + oplq_n) & (OPLQ - 1)].val = val;
    oplq_n++;
    n_opl++;
}

static void opl_advance(u32 frames)
{
    u64 t = (u64)frames * W98SB_TICK_HZ + opl_frac;
    opl_cur += (u32)(t / RATE);
    opl_frac = (u32)(t % RATE);
}

/* n frames of FM into buf (stereo), register writes applied at their times */
static void opl_render(s16 *buf, u32 n)
{
    u32 pos = 0, until;
    s32 dt;
    while (pos < n && oplq_n) {
        dt = (s32)(oplq[oplq_rd].time + OPL_LAT - opl_cur);
        if (dt > (s32)(W98SB_TICK_HZ / 4) || dt < -(s32)(W98SB_TICK_HZ / 4)) {  /* the clocks are apart */
            opl_cur = oplq[oplq_rd].time + OPL_LAT;
            opl_frac = 0;
            n_resync++;
            dt = 0;
        }
        until = dt <= 0 ? 0 : (u32)(((u64)(u32)dt * RATE) / W98SB_TICK_HZ);
        if (until >= n - pos) break;
        if (until) {
            if (opl_quiet < OPL_IDLE) OPL3_GenerateStream(&chip, buf + pos * 2, until);
            pos += until;
            opl_advance(until);
            opl_quiet += until;
        }
        OPL3_WriteReg(&chip, oplq[oplq_rd].reg, oplq[oplq_rd].val);
        oplq_rd = (oplq_rd + 1) & (OPLQ - 1);
        oplq_n--;
        opl_quiet = 0;
    }
    if (pos < n) {
        if (opl_quiet < OPL_IDLE) OPL3_GenerateStream(&chip, buf + pos * 2, n - pos);
        opl_advance(n - pos);
        opl_quiet += n - pos;
    }
}

/* ------------------------------------------------------------ MIDI */
static HMIDIOUT hmo;
static int nodev;
static u32 last_midi_ms;

static void midi_open(void)
{
    if (hmo || nodev) return;
    if (midiOutOpen(&hmo, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) hmo = NULL;
    else n_midi_open++;
}

static void midi_close(void)
{
    if (!hmo) return;
    midiOutReset(hmo);
    midiOutClose(hmo);
    hmo = NULL;
}
static u8 midi_status, midi_data[2], midi_have;
static u8 sysex[1024];
static u32 sysex_n;
static int in_sysex;
static MIDIHDR sysex_hdr;

static void midi_byte(u8 b)
{
    u32 need;
    n_midi++;
    if (b >= 0xF8) { if (hmo) midiOutShortMsg(hmo, b); return; }    /* real time */
    if (in_sysex) {
        if (sysex_n < sizeof sysex) sysex[sysex_n++] = b == 0xF7 || b < 0x80 ? b : 0xF7;
        if (b >= 0x80) {
            in_sysex = 0;
            if (hmo) {
                memset(&sysex_hdr, 0, sizeof sysex_hdr);
                sysex_hdr.lpData = (LPSTR)sysex;
                sysex_hdr.dwBufferLength = sysex_n;
                if (midiOutPrepareHeader(hmo, &sysex_hdr, sizeof sysex_hdr) == MMSYSERR_NOERROR) {
                    midiOutLongMsg(hmo, &sysex_hdr, sizeof sysex_hdr);
                    Sleep(2);
                    midiOutUnprepareHeader(hmo, &sysex_hdr, sizeof sysex_hdr);
                }
            }
            n_midi_msgs++;
            if (b == 0xF7) return;
        } else return;
    }
    if (b == 0xF0) { in_sysex = 1; sysex[0] = b; sysex_n = 1; return; }
    if (b & 0x80) { midi_status = b; midi_have = 0; if (b < 0xF4 && b != 0xF1 && b != 0xF3) return; }
    else if (!midi_status) return;
    else midi_data[midi_have++] = b;
    switch (midi_status & 0xF0) {
    case 0xC0: case 0xD0: need = 1; break;
    case 0xF0: need = midi_status == 0xF2 ? 2 : (midi_status == 0xF1 || midi_status == 0xF3) ? 1 : 0; break;
    default: need = 2; break;
    }
    if (midi_have < need) return;
    if (hmo) midiOutShortMsg(hmo, midi_status | (midi_data[0] << 8) | (midi_data[1] << 16));
    n_midi_msgs++;
    midi_have = 0;
    if (midi_status >= 0xF0) midi_status = 0;
}

/*
 * MIDI bytes are sent MIDI_LAT ms after the moment the DOS program wrote
 * them (the VxD's time stamp), not when this loop happens to read them:
 * the loop runs every few ms but now and then waits tens of ms for the
 * system VM, which made the music's rhythm uneven. The VxD's clock
 * (W98SB_TICK_HZ) is related to timeGetTime() by the largest
 * "stamp - time read" seen in the last two windows of 2 s: a byte is
 * never read before it was written, so that bound approaches the true
 * offset from below and follows a slow drift.
 */
static struct { u32 time; u8 b; } mq[MIDIQ];
static u32 mq_rd, mq_n;
static u32 midi_lat_ms = MIDI_LAT;
static u32 clk_off, clk_cur, clk_prev, clk_win;    /* ticks - ms_ticks(timeGetTime()) */
static int clk_have, clk_cur_have, clk_prev_have;

static u32 ms_ticks(u32 ms) { return (u32)((u64)ms * W98SB_TICK_HZ / 1000); }

static void clk_seen(u32 stamp, u32 now_ms)
{
    u32 c = stamp - ms_ticks(now_ms);
    if (!clk_have || now_ms - clk_win >= 2000) {         /* a new window */
        clk_prev = clk_cur; clk_prev_have = clk_cur_have;
        clk_cur_have = 0;
        clk_win = now_ms;
    }
    if (!clk_cur_have || (s32)(c - clk_cur) > 0) { clk_cur = c; clk_cur_have = 1; }
    clk_off = clk_cur;
    if (clk_prev_have && (s32)(clk_prev - clk_off) > 0) clk_off = clk_prev;
    clk_have = 1;
}

static void midi_in(u32 time, u8 b, u32 now_ms)
{
    clk_seen(time, now_ms);
    last_midi_ms = now_ms;
    midi_open();
    if (!midi_lat_ms) { midi_byte(b); n_midi_late[0]++; return; }
    if (mq_n >= MIDIQ) {                                  /* full: the oldest goes now */
        midi_byte(mq[mq_rd].b);
        mq_rd = (mq_rd + 1) & (MIDIQ - 1);
        mq_n--;
    }
    mq[(mq_rd + mq_n) & (MIDIQ - 1)].time = time;
    mq[(mq_rd + mq_n) & (MIDIQ - 1)].b = b;
    mq_n++;
}

/* send what is due; returns the ms until the next byte is due (POLL_MS when none waits) */
static u32 midi_pump(u32 now_ms)
{
    u32 now, lat = ms_ticks(midi_lat_ms), late;
    s32 d;
    if (!mq_n) return POLL_MS;
    now = clk_off + ms_ticks(now_ms);
    while (mq_n) {
        d = (s32)(now - (mq[mq_rd].time + lat));
        if (d < 0) {
            if (-d > (s32)(lat + W98SB_TICK_HZ)) n_midi_clock++;    /* the clocks are apart: send it now */
            else return (u32)(((u32)-d * 1000u) / W98SB_TICK_HZ) + 1;
            d = 0;
        }
        late = (u32)d >= W98SB_TICK_HZ ? 1000u : (u32)d * 1000u / W98SB_TICK_HZ;
        n_midi_late[late <= 1 ? 0 : late <= 5 ? 1 : late <= 10 ? 2 : late <= 20 ? 3 : late <= 40 ? 4 : 5]++;
        midi_byte(mq[mq_rd].b);
        mq_rd = (mq_rd + 1) & (MIDIQ - 1);
        mq_n--;
    }
    return POLL_MS;
}

/* ------------------------------------------------------------ the ring */
static void ring_copy(void *dst, u32 pos, u32 n)
{
    u8 *d = dst;
    u32 mask = shm->ring_bytes - 1;
    while (n--) *d++ = shm->ring[pos++ & mask];
}

static void consume(u32 now_ms)
{
    static u8 pay[2048];
    struct w98sb_rec h;
    u32 wr = shm->wr;
    if (wr - rd > shm->ring_bytes - 4096) {     /* the writer has lapped us: only the future is readable */
        rd = wr;
        n_lapped++;
        return;
    }
    while (wr - rd >= 8) {
        ring_copy(&h, rd, 8);
        if (h.len > sizeof pay || 8 + ((h.len + 3u) & ~3u) > wr - rd) { rd = wr; n_lapped++; break; }
        ring_copy(pay, rd + 8, h.len);
        rd += 8 + ((h.len + 3u) & ~3u);
        switch (h.type) {
        case W98SB_REC_PCM:
            if (h.len > 4) { n_pcm_rec++; pcm_in(*(u32 *)pay, h.flags, pay + 4, h.len - 4u); }
            break;
        case W98SB_REC_STOP:
            if (fifo_n) playing = 1;            /* play out what is there */
            rs_have = 0; rs_pos = 0;
            break;
        case W98SB_REC_OPL:
            opl_in(h.time, pay[0], pay[1], pay[2]);
            break;
        case W98SB_REC_MIDI: {
            u32 i;
            for (i = 0; i < h.len; i++) midi_in(h.time, pay[i], now_ms);
            break;
        }
        default: break;
        }
    }
    shm->rd = rd;
}

/* ------------------------------------------------------------ mixing */
static s32 gain[32];        /* SB16 volume steps of 2 dB, 15-bit fixed point */

static s32 vol(u32 reg) { return gain[shm->mixer[reg] >> 3]; }

/* above KNEE the level bends smoothly towards full scale instead of clipping */
static s32 soft(s32 x)
{
    const s32 r = 32767 - KNEE;
    s32 t;
    if (x > KNEE) { t = x - KNEE; n_limited++; return KNEE + (s32)((s64)r * t / (t + r)); }
    if (x < -KNEE) { t = -x - KNEE; n_limited++; return -KNEE - (s32)((s64)r * t / (t + r)); }
    return x;
}

static void render(s16 *out, u32 n)
{
    static s16 fm[BLOCK * 2];
    s32 ml = vol(0x30), mr = vol(0x31), vl, vr, fl, fr, a, b;
    u32 i;
    vl = vol(0x32) * ml >> 15; vr = vol(0x33) * mr >> 15;
    fl = vol(0x34) * ml >> 15; fr = vol(0x35) * mr >> 15;
    memset(fm, 0, n * 4);
    opl_render(fm, n);
    if (!playing && fifo_n >= PREBUF) playing = 1;
    for (i = 0; i < n; i++) {
        a = fm[i * 2] * fl >> 14;               /* the synthesizer's level is low: + 6 dB */
        b = fm[i * 2 + 1] * fr >> 14;
        if (playing) {
            if (fifo_n) {
                a += fifo[fifo_rd][0] * vl >> 15;
                b += fifo[fifo_rd][1] * vr >> 15;
                fifo_rd = (fifo_rd + 1) & (FIFO - 1);
                fifo_n--;
            } else {
                playing = 0;
                n_underrun++;
            }
        }
        a = soft((s32)((s64)a * makeup >> 12));
        b = soft((s32)((s64)b * makeup >> 12));
        if (a > 32767) a = 32767; else if (a < -32768) a = -32768;
        if (b > 32767) b = 32767; else if (b < -32768) b = -32768;
        out[i * 2] = (s16)a;
        out[i * 2 + 1] = (s16)b;
    }
    n_blocks++;
    if (wavf != INVALID_HANDLE_VALUE) {
        DWORD w;
        WriteFile(wavf, out, n * 4, &w, NULL);
        wav_bytes += w;
    }
}

/* ------------------------------------------------------------ files */
static void wav_header(void)
{
    u32 h[11];
    DWORD w;
    h[0] = 0x46464952; h[1] = 36 + wav_bytes; h[2] = 0x45564157; h[3] = 0x20746D66; h[4] = 16;
    h[5] = 1 | (2 << 16); h[6] = RATE; h[7] = RATE * 4; h[8] = 4 | (16 << 16); h[9] = 0x61746164; h[10] = wav_bytes;
    SetFilePointer(wavf, 0, NULL, FILE_BEGIN);
    WriteFile(wavf, h, sizeof h, &w, NULL);
}

static void fput(HANDLE f, const char *fmt, ...)
{
    char b[512];
    DWORD w;
    va_list ap;
    va_start(ap, fmt);
    wvsprintfA(b, fmt, ap);
    va_end(ap);
    WriteFile(f, b, lstrlenA(b), &w, NULL);
}

static void save_log(const char *dev)
{
    HANDLE f;
    u32 n, start, i;
    DWORD w;
    if (!log_path) return;
    f = CreateFileA(log_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    fput(f, "W98SBH " W98SB_VERSION_STR ": device %s, queue target %lu ms\r\n", dev, (u32)g_target * 10);
    if (shm) {
        fput(f, "vxd: A%lx I%lu D%lu H%lu P%lx irq mode %lu; irqs %lu blocks %lu pcm bytes %lu opl %lu midi %lu io %lu "
             "dma stalls %lu ticks %lu longest tick gap %lu ms\r\n", shm->cfg_port, shm->cfg_irq, shm->cfg_dma,
             shm->cfg_hdma, shm->cfg_mpu, shm->irq_mode, shm->stat_irqs, shm->stat_blocks, shm->stat_pcm_bytes,
             shm->stat_opl, shm->stat_midi, shm->stat_io, shm->stat_dma_stall, shm->stat_ticks, shm->stat_late_ms);
        fput(f, "helper: pcm records %lu frames %lu, opl writes %lu (resyncs %lu), midi bytes %lu messages %lu, "
             "blocks %lu, lapped %lu, underruns %lu, dropped frames %lu, fifo max %lu\r\n",
             n_pcm_rec, n_pcm_frames, n_opl, n_resync, n_midi, n_midi_msgs, n_blocks, n_lapped, n_underrun, n_dropped,
             max_fifo);
        fput(f, "helper: loop gaps while a stream runs: <=10 ms %lu, <=20 %lu, <=40 %lu, <=80 %lu, <=160 %lu, more %lu; "
             "longest %lu ms\r\n", gaps[0], gaps[1], gaps[2], gaps[3], gaps[4], gaps[5], max_gap_ms);
        fput(f, "helper: midi %lu ms after the time stamp; bytes sent late by <=1 ms %lu, <=5 %lu, <=10 %lu, "
             "<=20 %lu, <=40 %lu, more %lu; clock mismatches %lu\r\n", midi_lat_ms, n_midi_late[0], n_midi_late[1],
             n_midi_late[2], n_midi_late[3], n_midi_late[4], n_midi_late[5], n_midi_clock);
        fput(f, "helper: make-up gain %ld dB, limited samples %lu\r\n", makeup_db, n_limited);
        fput(f, "helper: devices close when idle after %lu ms (MIDI %lu ms); waveOut opened %lu times, midiOut %lu times\r\n",
             idle_ms, idle_ms * 10, n_wave_open, n_midi_open);
        fput(f, "mixer: master %02lx %02lx voice %02lx %02lx fm %02lx %02lx\r\n", (u32)shm->mixer[0x30],
             (u32)shm->mixer[0x31], (u32)shm->mixer[0x32], (u32)shm->mixer[0x33], (u32)shm->mixer[0x34],
             (u32)shm->mixer[0x35]);
        fput(f, "---- the VxD's log\r\n");
        n = shm->log_wr;
        start = n > W98SB_LOG_BYTES ? n - W98SB_LOG_BYTES : 0;
        for (i = start; i < n; i++) WriteFile(f, &shm->log[i % W98SB_LOG_BYTES], 1, &w, NULL);
    }
    CloseHandle(f);
}

/* ------------------------------------------------------------ profiling (/ZERO, /DUMP) */
static u64 tsc(void) { u64 v; __asm__ __volatile__("rdtsc" : "=A"(v)); return v; }

static struct w98sb_shm *open_shm(void)
{
    struct w98sb_info info;
    HANDLE dev;
    DWORD n;
    struct w98sb_shm *m;
    dev = CreateFileA(W98SB_DEVICE, 0, 0, NULL, 0, 0, NULL);
    memset(&info, 0, sizeof info);
    if (dev == INVALID_HANDLE_VALUE || !DeviceIoControl(dev, W98SB_IOCTL_INFO, NULL, 0, &info, sizeof info, &n, NULL) ||
        info.version != W98SB_VERSION || !info.shm)
        return NULL;
    m = (struct w98sb_shm *)info.shm;
    return m->magic == W98SB_MAGIC ? m : NULL;
}

/* x / y with two decimals, as "a.bc" */
static void dec2(char *b, u64 x, u64 y)
{
    u64 h = y ? x * 100 / y : 0;
    wsprintfA(b, "%lu.%02lu", (u32)(h / 100), (u32)(h % 100));
}

static void prof_dump(const char *path)
{
    static const char *const names[W98SB_PROF_CLASSES] = {
        "dsp reset", "read data", "write/stat", "read stat", "ack 16-bit", "mixer", "other sb", "opl", "mpu", "dma" };
    struct w98sb_shm *m = open_shm();
    struct w98sb_prof *q;
    HANDLE f;
    u64 t0, t1, khz, el, cyc, tot = 0, ms, us;
    u32 c0, n = 0, i;
    char a[24], b[24], c[24];
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) ExitProcess(1);
    if (!m || m->prof.magic != W98SB_PROF_MAGIC) { fput(f, "no profiling counters: run W98SBH /ZERO first (they start at the DOS program's next port access)\r\n"); CloseHandle(f); ExitProcess(3); }
    q = &m->prof;
    timeBeginPeriod(1);
    c0 = timeGetTime(); t0 = tsc();
    Sleep(500);
    t1 = tsc(); c0 = timeGetTime() - c0;
    timeEndPeriod(1);
    khz = c0 ? (t1 - t0) / c0 : 1;
    if (!khz) khz = 1;
    el = t1 - (((u64)q->zero_tsc_hi << 32) | q->zero_tsc_lo);
    ms = el / khz;
    fput(f, "profile: %lu ms since the counters were zeroed, CPU %lu MHz\r\n", (u32)ms, (u32)(khz / 1000));
    fput(f, "trapped port accesses (count, per second, average time, share of the CPU):\r\n");
    for (i = 0; i < W98SB_PROF_CLASSES; i++) {
        cyc = (u64)q->io_kcyc[i] << 10;
        tot += cyc; n += q->io_n[i];
        if (!q->io_n[i]) continue;
        dec2(a, cyc * 1000 / khz, q->io_n[i]);
        dec2(b, cyc * 100, el);
        fput(f, "  %-10s %9lu %7lu/s  %8s us  %6s %%\r\n", names[i], q->io_n[i], ms ? (u32)((u64)q->io_n[i] * 1000 / ms) : 0, a, b);
    }
    dec2(a, tot * 1000 / khz, n ? n : 1);
    dec2(b, tot * 100, el);
    dec2(c, ((u64)q->poll_kcyc << 10) * 100, el);
    fput(f, "  %-10s %9lu %7lu/s  %8s us  %6s %% (of that catching up with the transfer %s %%); longest %lu us\r\n",
         "all", n, ms ? (u32)((u64)n * 1000 / ms) : 0, a, b, c, (u32)((u64)q->io_max * 1000 / khz));
    cyc = (u64)q->tick_kcyc << 10;
    dec2(a, cyc * 1000 / khz, q->tick_n ? q->tick_n : 1);
    dec2(b, cyc * 100, el);
    fput(f, "1 ms time-out: %lu (%lu/s), average %s us, longest %lu us, %s %% of the CPU\r\n", q->tick_n,
         ms ? (u32)((u64)q->tick_n * 1000 / ms) : 0, a, (u32)((u64)q->tick_max * 1000 / khz), b);
    us = ((u64)q->irq_dlv_kcyc << 10) * 1000 / khz;
    fput(f, "interrupts: %lu requested, %lu delivered (%lu/s); request to handler start: average %lu us, longest %lu us\r\n",
         q->irq_req, q->irq_dlv, ms ? (u32)((u64)q->irq_dlv * 1000 / ms) : 0, q->irq_dlv ? (u32)(us / q->irq_dlv) : 0,
         (u32)((u64)q->irq_dlv_max * 1000 / khz));
    cyc = (u64)q->irq_isr_kcyc << 10;
    dec2(b, cyc * 100, el);
    fput(f, "interrupt handler in the DOS program (needs Prof=1): %lu returns, %lu time-outs, average %lu us, "
         "longest %lu us, %s %% of the time\r\n", q->irq_iret, q->irq_iret_to,
         q->irq_iret ? (u32)(cyc * 1000 / khz / q->irq_iret) : 0, (u32)((u64)q->irq_isr_max * 1000 / khz), b);
    if (q->cpu_flags & 1) {
        cyc = (u64)q->mperf_k << 10;
        dec2(a, cyc * 100, el);
        fput(f, "cpu: running (C0) %s %% of the time, at %lu MHz on average (APERF/MPERF; nominal %lu MHz)\r\n", a,
             q->mperf_k ? (u32)((u64)q->aperf_k * (khz / 1000) / q->mperf_k) : 0, (u32)(khz / 1000));
    } else fput(f, "cpu: no APERF/MPERF\r\n");
    if (q->cpu_flags & 2) {
        dec2(a, ((u64)q->core_c3_k << 10) * 100, el);
        dec2(b, ((u64)q->core_c6_k << 10) * 100, el);
        fput(f, "cpu: core C3 %s %%, core C6 %s %% of the time\r\n", a, b);
    }
    fput(f, "vxd: irqs %lu blocks %lu pcm bytes %lu opl %lu midi %lu io %lu dma stalls %lu ticks %lu longest tick gap %lu ms\r\n",
         m->stat_irqs, m->stat_blocks, m->stat_pcm_bytes, m->stat_opl, m->stat_midi, m->stat_io, m->stat_dma_stall,
         m->stat_ticks, m->stat_late_ms);
    CloseHandle(f);
    ExitProcess(0);
}

/* ------------------------------------------------------------ main */
static char *arg_next(char **p)
{
    char *s = *p, *e;
    while (*s == ' ') s++;
    if (!*s) return NULL;
    if (*s == '"') { s++; for (e = s; *e && *e != '"'; e++) ; }
    else for (e = s; *e && *e != ' '; e++) ;
    if (*e) *e++ = 0;
    *p = e;
    return s;
}

static HWAVEOUT hwo;
static WAVEHDR hdr[NBUF];

static void wave_open(WAVEFORMATEX *wfx)
{
    int i;
    if (hwo) return;
    if (waveOutOpen(&hwo, WAVE_MAPPER, wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { hwo = NULL; return; }
    for (i = 0; i < NBUF; i++) {
        hdr[i].dwFlags = 0;
        waveOutPrepareHeader(hwo, &hdr[i], sizeof hdr[i]);
        hdr[i].dwFlags |= WHDR_DONE;
    }
    n_wave_open++;
}

/* every block the driver had has been played */
static int wave_drained(void)
{
    int i;
    for (i = 0; i < NBUF; i++) if (!(hdr[i].dwFlags & WHDR_DONE)) return 0;
    return 1;
}

static void wave_close(void)
{
    int i;
    if (!hwo) return;
    waveOutReset(hwo);
    for (i = 0; i < NBUF; i++) waveOutUnprepareHeader(hwo, &hdr[i], sizeof hdr[i]);
    waveOutClose(hwo);
    hwo = NULL;
}

void __stdcall start(void)
{
    static s16 buf[NBUF][BLOCK * 2];
    static char cmd[1024];
    WAVEFORMATEX wfx;
    HANDLE stop, dev;
    struct w98sb_info info;
    DWORD n;
    char *p = cmd, *a;
    const char *wav_path = NULL, *devname = "none";
    int i, queued, target = TARGET;
    u32 t0, last, now, frames_done = 0, wait = POLL_MS, last_act = 0;

    lstrcpynA(cmd, GetCommandLineA(), sizeof cmd);
    arg_next(&p);
    while ((a = arg_next(&p)) != NULL) {
        if (!lstrcmpiA(a, "/ZERO")) {
            struct w98sb_shm *m = open_shm();
            if (!m) ExitProcess(3);
            m->prof.zero_req++;
            ExitProcess(0);
        } else if (!lstrcmpiA(a, "/DUMP")) {
            prof_dump(arg_next(&p));
        } else if (!lstrcmpiA(a, "/STOP")) {
            stop = OpenEventA(EVENT_MODIFY_STATE, FALSE, "W98SBH_STOP");
            if (stop) { SetEvent(stop); Sleep(1500); }
            ExitProcess(stop ? 0 : 1);
        } else if (!lstrcmpiA(a, "/WAV")) wav_path = arg_next(&p);
        else if (!lstrcmpiA(a, "/LOG")) log_path = arg_next(&p);
        else if (!lstrcmpiA(a, "/NODEV")) nodev = 1;
        else if (!lstrcmpiA(a, "/Q")) {
            const char *q = arg_next(&p);
            target = 0;
            while (q && *q >= '0' && *q <= '9') target = target * 10 + (*q++ - '0');
            target = (target + 9) / 10;
            if (target < 2) target = 2;
            if (target > NBUF - 2) target = NBUF - 2;
        } else if (!lstrcmpiA(a, "/M")) {
            const char *q = arg_next(&p);
            u32 m = 0;
            while (q && *q >= '0' && *q <= '9') m = m * 10 + (u32)(*q++ - '0');
            midi_lat_ms = m > 500 ? 500 : m;
        } else if (!lstrcmpiA(a, "/V")) {
            const char *q = arg_next(&p);
            s32 v = 0, neg = 0;
            if (q && *q == '-') { neg = 1; q++; } else if (q && *q == '+') q++;
            while (q && *q >= '0' && *q <= '9') v = v * 10 + (*q++ - '0');
            if (v > 24) v = 24;
            makeup_db = neg ? -v : v;
        } else if (!lstrcmpiA(a, "/IDLE")) {
            const char *q = arg_next(&p);
            u32 m = 0;
            while (q && *q >= '0' && *q <= '9') m = m * 10 + (u32)(*q++ - '0');
            idle_ms = m;
        }
    }
    g_target = target;
    stop = CreateEventA(NULL, TRUE, FALSE, "W98SBH_STOP");
    if (GetLastError() == ERROR_ALREADY_EXISTS) ExitProcess(2);     /* one instance */

    dev = CreateFileA(W98SB_DEVICE, 0, 0, NULL, 0, 0, NULL);
    memset(&info, 0, sizeof info);
    if (dev == INVALID_HANDLE_VALUE || !DeviceIoControl(dev, W98SB_IOCTL_INFO, NULL, 0, &info, sizeof info, &n, NULL) ||
        info.version != W98SB_VERSION || !info.shm) {
        save_log("no W98SB.VXD");
        ExitProcess(3);
    }
    shm = (struct w98sb_shm *)info.shm;
    if (shm->magic != W98SB_MAGIC) { shm = NULL; save_log("bad shared memory"); ExitProcess(3); }
    rd = shm->wr;

    makeup = 4096;                              /* 10^(dB/20), one dB = 36766/32768 */
    for (i = 0; i < (makeup_db < 0 ? -makeup_db : makeup_db); i++)
        makeup = makeup_db < 0 ? (s32)((s64)makeup * 32768 / 36766) : (s32)((s64)makeup * 36766 >> 15);
    gain[31] = 32768;
    for (i = 30; i > 0; i--) gain[i] = gain[i + 1] * 26029 >> 15;  /* - 2 dB */
    gain[0] = 0;
    OPL3_Reset(&chip, RATE);

    if (wav_path) {
        wavf = CreateFileA(wav_path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
        if (wavf != INVALID_HANDLE_VALUE) wav_header();
    }
    timeBeginPeriod(1);
    memset(&wfx, 0, sizeof wfx);
    wfx.wFormatTag = WAVE_FORMAT_PCM; wfx.nChannels = 2; wfx.nSamplesPerSec = RATE;
    wfx.wBitsPerSample = 16; wfx.nBlockAlign = 4; wfx.nAvgBytesPerSec = RATE * 4;
    for (i = 0; i < NBUF; i++) {
        hdr[i].lpData = (LPSTR)buf[i];
        hdr[i].dwBufferLength = BLOCK * 4;
    }
    if (!nodev) devname = "waveOut";
    if (!nodev && !idle_ms) { wave_open(&wfx); midi_open(); }     /* /IDLE 0: open for good, as before */
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

    t0 = last = timeGetTime();
    while (WaitForSingleObject(stop, wait) != WAIT_OBJECT_0) {
        u32 before = n_pcm_rec, before_opl = n_opl, before_midi = n_midi, gap;
        int active, feed;
        now = timeGetTime();
        gap = now - last;
        last = now;
        shm->helper++;
        consume(now);
        wait = midi_pump(timeGetTime());
        if (wait > POLL_MS) wait = POLL_MS;
        if (n_pcm_rec != before) last_pcm_ms = now;
        /* open the devices while the DOS program uses the card, close them when it stops */
        active = n_pcm_rec != before || n_opl != before_opl || playing || opl_quiet < OPL_IDLE;
        if (active) last_act = now;
        feed = !idle_ms || now - last_act <= idle_ms;      /* past the idle time: let the queue run out */
        if (!nodev && idle_ms) {
            if (active && !hwo) wave_open(&wfx);
            if (hwo && !feed && wave_drained()) {
                wave_close();
                fifo_n = 0; playing = 0;                    /* a remainder below PREBUF never plays */
            }
            if (hmo && !mq_n && n_midi == before_midi && now - last_midi_ms > idle_ms * 10) midi_close();
        }
        if (last_pcm_ms && now - last_pcm_ms < 200) {       /* while a stream runs: how regularly do we get to run? */
            if (gap > max_gap_ms) max_gap_ms = gap;
            gaps[gap <= 10 ? 0 : gap <= 20 ? 1 : gap <= 40 ? 2 : gap <= 80 ? 3 : gap <= 160 ? 4 : 5]++;
        }
        if (hwo && feed) {
            queued = 0;
            for (i = 0; i < NBUF; i++) if (!(hdr[i].dwFlags & WHDR_DONE)) queued++;
            for (i = 0; i < NBUF && queued < target; i++) {
                if (!(hdr[i].dwFlags & WHDR_DONE)) continue;
                render(buf[i], BLOCK);
                hdr[i].dwFlags &= ~WHDR_DONE;
                waveOutWrite(hwo, &hdr[i], sizeof hdr[i]);
                queued++;
            }
        } else {                                /* no device: the clock sets the pace */
            u32 due = (u32)(((u64)(now - t0) * RATE) / 1000);
            int k = 0;
            if (nodev || feed) {                /* idle with the device closed: nothing to mix */
                while (due - frames_done >= BLOCK && k++ < 50) { render(buf[0], BLOCK); frames_done += BLOCK; }
            }
            if (due - frames_done >= BLOCK) frames_done = due;      /* too far behind: skip */
        }
    }
    wave_close();
    midi_close();
    timeEndPeriod(1);
    if (wavf != INVALID_HANDLE_VALUE) { wav_header(); CloseHandle(wavf); }
    save_log(devname);
    ExitProcess(0);
}
