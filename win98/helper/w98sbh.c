/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * w98sbh.c - W98SBH.EXE, the Windows side of W98SB.VXD: plays what the DOS
 * program sends to the emulated Sound Blaster (docs/design.md
 * sections 4 and 7).
 *
 *   W98SBH [/WAV file] [/LOG file] [/NODEV] [/Q ms] [/P ms] [/M ms] [/V dB] [/IDLE ms] [/NODS] [/DL ms] [/DLMAX ms] [/FL ms] [/DSSW]
 *   W98SBH /RESTART [options]    end the running instance, then start as usual
 *   W98SBH /STOP                 end the running instance
 *   W98SBH /SAVELOG              the running instance writes its log (/LOG) now and plays on
 *   W98SBH /EXPORT               the status and the log (saved now when an instance runs) to the desktop
 *   W98SBH /BLASTER              SYSTEM.INI gets the [W98SB] section, C:\AUTOEXEC.BAT the SET BLASTER line for it (the installer)
 *   W98SBH /NOBLASTER            and they lose them (the removal)
 *   W98SBH /ZERO                 reset the VxD's profiling counters
 *   W98SBH /DUMP file            write the profiling counters to a file
 *
 * Reads the record ring in the VxD's shared memory: PCM is converted to
 * 44.1 kHz 16-bit stereo, OPL register writes drive Nuked OPL3 at their
 * time stamps, MIDI bytes go to midiOut a fixed delay after their time
 * stamps (/M ms, default 40; 0 sends them as soon as they are read); the
 * digital sound and FM pass a soft limiter and, when the user wants it, a
 * volume boost before it (the registry's VolumeBoost, 6 or 12 dB, or /V dB),
 * because the SB16 mixer's levels leave them far below full scale (Windows'
 * own sounds and the MIDI synthesizer are much louder), and a game that
 * plays at full level is bent by the limiter when it is boosted, so the
 * boost is off unless chosen; the
 * mix leaves through waveOut in
 * 10 ms blocks. /WAV records the mix, /LOG saves the VxD's log and the
 * statistics when the helper ends and on /SAVELOG (until then they are
 * only in memory), /NODEV opens no sound device (the clock then plays the queue as a card would, and a pause of the helper longer
 * than the queue loses that time, as with a card), /Q sets how much sound
 * is kept queued in waveOut (default 60 ms; a driver that plays from a
 * large DMA buffer needs more than that buffer's half, or it plays in
 * bursts), /P how
 * much digital sound waits in the helper before the mix (default 30 ms):
 * a delay beyond that, from a time the helper did not get to run, is
 * taken out again (latency.h).
 * The sound devices stay open only while a DOS program uses the card:
 * waveOut closes after /IDLE ms without anything to play (default 3000,
 * 0 keeps it open), midiOut after ten times as long without MIDI. A card
 * whose driver hangs with Windows then has no stream left to loop.
 * Where the sound card's driver has DirectSound hardware buffers, the
 * digital sound does not pass through the helper at all: the helper lends
 * the VxD such a buffer, and the VxD writes the samples into it (the direct
 * path, docs/design.md section 11). /NODS keeps the digital sound on
 * waveOut, /DL sets how far beyond DirectSound's write cursor the VxD writes
 * (default 5 ms), and /DLMAX how far the VxD may raise that by itself when
 * a program's sound keeps coming too late (the preset's limit: 20, 40 or
 * 60 ms; 0 keeps the lead fixed; section 14). On such a card the helper's own mix (FM, and what
 * digital sound still comes through the ring) also skips waveOut's queue:
 * it is rendered into a second DirectSound buffer, /FL ms beyond the write
 * cursor (default 20; section 12). /DSSW takes a software buffer too (for tests: its cursor
 * leaps, and waveOut stays closed, so FM is not played).
 *
 * /Q, /P, /DL and /FL come as one of three presets from the registry
 * (w98sbcfg.h); an option on the command line goes before the preset. The
 * value Compatible there is /NODS as a setting, VolumeBoost is /V. The
 * page in Device Manager (win98/devmgr, docs/design.md section 13) sets the
 * preset and shows the status the helper writes to the registry for it.
 *
 * CRT-free (kernel32, user32, advapi32, winmm), one hidden window.
 */
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include "w98sb.h"
#include "version.h"
#include "w98sbcfg.h"
#include "nuked/opl3.h"
#include "latency.h"
#include "waveq.h"
#include "dsmix.h"
#include "oplload.h"
#include "blaster.h"
#include "sysini.h"
#include "timerfix.h"

typedef long long s64;

#define RATE        44100
#define BLOCK       441             /* frames per waveOut block: 10 ms */
#define NBUF        64
#define TARGET      6               /* blocks kept queued in waveOut by default (60 ms); /Q ms changes it */
#define TARGET_MAX  20              /* the queue grows by itself up to this (waveq.h), unless /Q sets it */
#define FIFO        32768           /* PCM frames, a power of two (743 ms) */
#define PCM_MS      30              /* digital sound waiting before the mix; /P ms changes it */
#define IDLE_MS     3000            /* waveOut closes after this long with nothing to play; /IDLE ms */
#define MS_FRAMES(ms) ((u32)(ms) * RATE / 1000u)
#define MS_TICKS(ms)  ((u32)((u64)(ms) * W98SB_TICK_HZ / 1000u))
#define DRAIN_STEP  ((u32)(((u64)65536 * LAT_DRAIN_PPM + 500000) / 1000000))
#define WIN_DRAIN_MS (LAT_WIN_MS * LAT_DRAIN_PPM / 1000000)
#define POLL_MS     5
#define OPLQ        4096
#define OPL_LAT     (W98SB_TICK_HZ / 50)    /* FM events play 20 ms after their time stamp (waveOut) */
#define OPL_LAT_DS  (W98SB_TICK_HZ / 333)   /* and 3 ms after it when the render cursor follows the VxD's clock (dsmix.h) */
#define OPL_IDLE    (RATE * 5)      /* frames of silence after which the synthesizer rests */
#define MIDIQ       8192            /* MIDI bytes waiting for their time, a power of two */
#define MIDI_LAT    40              /* ms between a MIDI byte's time stamp and its output; /M ms changes it */
#define MAKEUP_DB   0               /* gain on digital sound and FM after the SB mixer: the Settings page's
                                       volume boost (w98sbcfg.h), or /V dB */
#define KNEE        24576           /* the soft limiter starts here (-2.5 dBFS) */

void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }
size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }   /* the compiler makes loops into calls of it */

static struct w98sb_shm *shm;
static u32 shm_bytes;                   /* what the VxD said the shared memory holds: older ones have no diag */
static u32 rd;
static HANDLE wavf = INVALID_HANDLE_VALUE;
static u32 wav_bytes;
static const char *log_path;
static int g_target = TARGET;
static struct waveq wq;                 /* does the card play all the time? (waveq.h) */
static u64 wq_t0;                       /* the clock when the queue was first filled */
static u32 wq_blocks;                   /* blocks given to waveOut since then; 0: not started */
static u32 wq_n, wq_ms, wq_held_n, wq_grown, wq_back_n;
static int wq_base, wq_most;             /* the queue as it starts and the longest it was, in blocks */
static u32 wq_pcm_base;                 /* pcm_target as it starts */
static u32 vm_ends;                     /* shm->vm_ends as last seen */
static int wq_rest;                     /* the game's DOS box closed and no other has played yet */

/* statistics */
static u32 n_pcm_rec, n_pcm_frames, n_opl, n_midi, n_lapped, n_underrun, n_dropped, n_blocks, n_midi_msgs, n_resync;
static u32 max_fifo, max_gap_ms, gaps[6], last_pcm_ms;
static u32 work[8], work_max;           /* how long a round's work took while a stream ran, us */
static u32 ds_pair_ms = 5, ds_pair_t;   /* /CP: a cursor pair for the VxD at most this often */
static u32 n_wave_open, n_midi_open;
#define DRY_MS    100u                  /* a round so much later than the queue lasts: it has played, whatever its blocks say */
#define OPEN_SLOW 50u                   /* ms: an opening that took longer left old sound behind */
static u32 open_max;                    /* the longest opening, ms */
static u32 n_dd_old;                    /* old answers of DDHELP taken away (dd_answer_clear) */
static u32 n_midi_late[6], n_midi_clock, n_limited;
static u32 pcm_lvl[6], pcm_lvl_n, pcm_lvl_max, pcm_drain_frames, pcm_jumps, pcm_jump_frames;
static u64 pcm_lvl_sum;
static u32 fm_lag[6], fm_lag_max, fm_drain_ticks, fm_jumps, fm_jump_ticks, n_dry, n_dry_ms;
static s32 makeup_db = MAKEUP_DB, makeup = 4096;    /* 4.12 fixed point */
static int makeup_over;                 /* /V on the command line: it goes before the registry's VolumeBoost */
static u32 idle_ms = IDLE_MS;
static int cfg_preset = W98SB_PRESET_DEFAULT;  /* 1 to 3 (w98sbcfg.h) */
static u32 cfg_over;                    /* /Q, /P, /DL or /FL on the command line: bits 0 to 3 */
static const struct w98sb_preset presets[W98SB_PRESETS] = W98SB_PRESET_TABLE;
static const char *cfg_text(void);
static const char WHY_SETTING[] = "your choice on the Settings page in Device Manager";
static int memcmp_n(const char *a, const char *b, int n) { while (n--) if (*a++ != *b++) return 1; return 0; }

/* the direct path (below, before start) */
#define DS_FRAMES   16384u          /* the DirectSound buffer: 16-bit stereo, 0.34 s at 48 kHz, 4 s at 4 kHz */
#define DS_LEAD_MS  5               /* the VxD writes this far beyond the write cursor; /DL ms changes it */
static int ds_on;                   /* the VxD has our buffer */
static u32 ds_rate, ds_want;        /* the buffer's rate; the rate of digital sound that came through the ring */
static u32 n_ds_old;                /* records read after the VxD took over: played in the mix, nothing is left out */
static HANDLE g_dev = INVALID_HANDLE_VALUE;
static int ds_allow = 1, ds_soft;           /* /NODS, /DSSW */
static u32 ds_lead_ms = DS_LEAD_MS, ds_lead_max_ms = DS_LEAD_MS;   /* /DL, /DLMAX (the automatic lead's limit) */
static u32 ds_gaps0, ds_gaps_t, ds_bad;     /* the VxD's gap count at the start of the 10 s that are being watched; such
                                               periods in a row with the lead at its limit and 50 gaps or more */
static u32 n_ds_late;
static const char *ds_why = "no digital sound has come yet";    /* why it goes through waveOut */
static u32 ds_hr;                           /* the HRESULT that goes with ds_why */
static LPDIRECTSOUND ds;
static LPDIRECTSOUNDBUFFER dsb;
static HWND ds_wnd;
static int ds_hw, ds_freq, ds_retry_set;    /* a hardware buffer; SetFrequency works on it; ds_retry counts */
static u32 ds_retry, ds_act, ds_seen;       /* not before this time; when the VxD last wrote; its frame count then */
static u32 ds_att_ms, ds_slow0;             /* when the VxD got the buffer, and its count of slow pairs then */
static int ds_lost;                         /* the buffer is lost: its memory may be gone, the VxD must not clear it */
static int wave_other;                      /* waveOut does not open, and DirectSound is not why */
static u32 n_ds_open, n_ds_buf, n_ds_attach, n_ds_retune, n_ds_lost, n_ds_gone, n_wave_busy;

/* the mix in DirectSound (below, after the direct path) */
#define DSM_FRAMES  65536u          /* 1.5 s at 44.1 kHz: a pause of the helper shorter than that plays no old sound */
#define DSM_LEAD_MS 20              /* the mix is rendered this far beyond the write cursor; /FL ms changes it */
#define DSM_BACK_MS 10              /* silence starts this far behind the play cursor */
static LPDIRECTSOUNDBUFFER dsm;
static struct dsmix dm;
static int dsm_ok = 1, dsm_hw, dsm_retry_set;
static u32 dsm_lead_ms = DSM_LEAD_MS, dsm_retry, dsm_last;
static const char *dsm_why = "nothing has played yet";
static u32 dsm_hr;
static u32 n_ds_wiped;
static u32 n_dsm_start, n_dsm_rounds, n_dsm_gaps, dsm_gap_frames, dsm_gap_max, dsm_unsafe, n_dsm_wipe, n_dsm_lost, n_dsm_far;
static u32 dsm_tie[5], dsm_gapms[6];

/* ------------------------------------------------------------ PCM */
static s16 fifo[FIFO][2];
static u32 fifo_rd, fifo_n;
static int playing;
static u32 pcm_hold;                    /* so many blocks do not start the digital sound (the queue grows) */
static u32 pcm_target = MS_FRAMES(PCM_MS);  /* frames: the FIFO's level after a block */
static u32 pcm_frac;                        /* 16.16 between fifo[fifo_rd] and the next */
static int pcm_drain;                       /* read 2 % faster until the level is back */
static struct lat_win pcm_win, fm_win;
static u32 win_frames;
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
}

static void pcm_reset(void) { fifo_n = 0; playing = 0; pcm_frac = 0; pcm_drain = 0; rs_have = 0; rs_pos = 0; }

/* the next frame of digital sound for the mix; 0 when none plays. While
   draining, the FIFO is read 2 % faster (linear interpolation). */
static int pcm_get(s32 *l, s32 *r)
{
    u32 nx;
    if (!playing) return 0;
    if (!fifo_n) { playing = 0; pcm_frac = 0; pcm_drain = 0; n_underrun++; return 0; }
    *l = fifo[fifo_rd][0];
    *r = fifo[fifo_rd][1];
    if (pcm_frac && fifo_n > 1) {
        nx = (fifo_rd + 1) & (FIFO - 1);
        *l += (s32)(((s64)(fifo[nx][0] - *l) * pcm_frac) >> 16);
        *r += (s32)(((s64)(fifo[nx][1] - *r) * pcm_frac) >> 16);
    }
    if (pcm_drain) {
        pcm_drain_frames++;
        if (fifo_n <= pcm_target) { pcm_drain = 0; pcm_frac = 0; }
    }
    pcm_frac += pcm_drain ? 65536 + DRAIN_STEP : 65536;
    while (pcm_frac >= 65536 && fifo_n) { fifo_rd = (fifo_rd + 1) & (FIFO - 1); fifo_n--; pcm_frac -= 65536; }
    if (pcm_frac >= 65536) pcm_frac = 0;
    return 1;
}

/* ------------------------------------------------------------ OPL */
static opl3_chip chip;
static struct { u32 time; u16 reg; u8 val; } oplq[OPLQ];
static u32 oplq_rd, oplq_n;
static u32 opl_cur;                 /* the render cursor's time in ticks */
static u32 opl_frac;
static u32 opl_quiet = OPL_IDLE;    /* frames since the last register write */

static u32 opl_lat = OPL_LAT;       /* ticks from a register write's time stamp to its place in the render */
static int dsm_on;                  /* the mix goes into a DirectSound buffer, and the cursor follows the VxD's clock */
static u32 opl_newest;              /* the time stamp of the last register write read */
static int opl_newest_have;
static int opl_synced;              /* the cursor follows the time stamps (after the first resync) */

static void opl_in(u32 time, u32 array, u8 reg, u8 val)
{
    opl_newest = time;
    opl_newest_have = 1;
    s32 ahead = (s32)(time + opl_lat - opl_cur);    /* opl_lat: on time; more: the cursor lags */
    if (opl_synced && ahead > -(s32)(W98SB_TICK_HZ / 4)) lat_see_min(&fm_win, ahead);  /* far below: render resyncs */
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

/* move the render cursor ahead without generating: the sound stays
   continuous, only the register writes in between come together */
static void opl_skip(u32 ticks)
{
    opl_cur += ticks;
    while (oplq_n && (s32)(oplq[oplq_rd].time + opl_lat - opl_cur) <= 0) {
        OPL3_WriteReg(&chip, oplq[oplq_rd].reg, oplq[oplq_rd].val);
        oplq_rd = (oplq_rd + 1) & (OPLQ - 1);
        oplq_n--;
        opl_quiet = 0;
    }
}

/* The registers the programs wrote before this helper started, from the
   VxD's copy (oplload.h): the instruments are there for the next note. What
   is written while they are read is in the ring too and comes again. */
static u32 n_opl_kept;
static void opl_wr(void *ctx, unsigned reg, unsigned char v) { (void)ctx; OPL3_WriteReg(&chip, (u16)reg, v); }
static void opl_takeover(void)
{
    static u8 regs[W98SB_OPL_REGS];
    u32 i;
    if (shm_bytes < sizeof *shm) return;
    for (i = 0; i < W98SB_OPL_REGS; i++) regs[i] = shm->opl_reg[i];
    n_opl_kept = opl_load(regs, opl_wr, NULL);
}

/* n frames of FM into buf (stereo), register writes applied at their times */
static void opl_render(s16 *buf, u32 n)
{
    u32 pos = 0, until;
    s32 dt;
    while (pos < n && oplq_n) {
        dt = (s32)(oplq[oplq_rd].time + opl_lat - opl_cur);
        if (dt > (s32)(W98SB_TICK_HZ / 4) || dt < -(s32)(W98SB_TICK_HZ / 4)) {  /* the clocks are apart */
            opl_cur = oplq[oplq_rd].time + opl_lat;
            opl_frac = 0;
            n_resync++;
            opl_synced = 1;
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
 * offset from below and follows a slow drift. That is the fallback: "now"
 * is asked of the VxD (W98SB_IOCTL_DS_TIME), whose clock does not run off
 * when a DOS program makes Windows' gain or lose time (docs/design.md
 * section 15).
 */
static BOOL ds_ioctl(u32 code, void *in, u32 in_n, void *out, u32 out_n);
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
    if (!ds_ioctl(W98SB_IOCTL_DS_TIME, NULL, 0, &now, 4)) now = clk_off + ms_ticks(now_ms);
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
            if (h.len <= 4) break;
            n_pcm_rec++;
            pcm_in(*(u32 *)pay, h.flags, pay + 4, h.len - 4u);
            /* Written before the VxD took the sound over, read after: the VxD never played it, so
               it plays here, at once and to its end. It comes later than the VxD's sound, over
               what follows it, but nothing of the game's sound is left out. */
            if (ds_on && shm->direct.state == W98SB_DS_ON && shm->direct.rate == *(u32 *)pay) {
                n_ds_old++;
                if (fifo_n) playing = 1;
            } else ds_want = *(u32 *)pay;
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

static u32 hist6(u32 ms) { return ms <= 10 ? 0 : ms <= 20 ? 1 : ms <= 40 ? 2 : ms <= 80 ? 3 : ms <= 160 ? 4 : 5; }

static void lat_window(void);

/* the card ran dry (the helper did not run in time), and the queue is
   about to be filled again with refill frames: what the FIFO then holds
   and how far the newest register write will land ahead of the render
   cursor are the delays. The decision is made now, before the refill, so
   that the refill already plays the present; the next window looks only at
   what follows. */
static void lat_now(u32 refill)
{
    s32 ahead;
    pcm_win.have = 0;
    fm_win.have = 0;
    if (playing || fifo_n >= pcm_target) lat_see_min(&pcm_win, (s32)fifo_n - (s32)refill);
    if (opl_newest_have && opl_synced) {
        ahead = (s32)(opl_newest + opl_lat - opl_cur) - (s32)((u64)refill * W98SB_TICK_HZ / RATE);
        if (ahead > -(s32)(W98SB_TICK_HZ / 4)) lat_see_min(&fm_win, ahead);
    }
    lat_window();
    win_frames = 0;
}

static void lat_dry(u32 ms, u32 refill)
{
    n_dry++;
    n_dry_ms += ms;
    lat_now(refill);
}

/* once per LAT_WIN_MS of output: take out a delay beyond the wanted one,
   for the digital sound and for FM by the same rule (latency.h) */
static void lat_window(void)
{
    s32 x;
    u32 ms;
    switch (lat_decide(&pcm_win, (s32)pcm_target, (s32)MS_FRAMES(LAT_HYST_MS), (s32)MS_FRAMES(LAT_JUMP_MS),
                       (s32)MS_FRAMES(WIN_DRAIN_MS), &x)) {
    case LAT_JUMP:
        if ((u32)x > fifo_n) x = (s32)fifo_n;
        fifo_rd = (fifo_rd + (u32)x) & (FIFO - 1);
        fifo_n -= (u32)x;
        pcm_jumps++;
        pcm_jump_frames += (u32)x;
        pcm_drain = 0;
        pcm_frac = 0;
        break;
    case LAT_DRAIN:
        pcm_drain = 1;
        break;
    default:
        if (pcm_drain) pcm_frac = 0;
        pcm_drain = 0;
        break;
    }
    if (dsm_on) { fm_win.have = 0; return; }    /* there the cursor is tied to the VxD's clock every round (dsm_round) */
    if (fm_win.have) {
        ms = fm_win.v > (s32)OPL_LAT ? (u32)((u64)(u32)(fm_win.v - (s32)OPL_LAT) * 1000 / W98SB_TICK_HZ) : 0;
        fm_lag[hist6(ms)]++;
        if (ms > fm_lag_max) fm_lag_max = ms;
    }
    switch (lat_decide(&fm_win, (s32)OPL_LAT, (s32)MS_TICKS(LAT_HYST_MS), (s32)MS_TICKS(LAT_JUMP_MS),
                       (s32)MS_TICKS(WIN_DRAIN_MS), &x)) {
    case LAT_JUMP: opl_skip((u32)x); fm_jumps++; fm_jump_ticks += (u32)x; break;
    case LAT_DRAIN: opl_skip((u32)x); fm_drain_ticks += (u32)x; break;
    default: break;
    }
}

static void render(s16 *out, u32 n)
{
    static s16 fm[BLOCK * 2];
    s32 ml = vol(0x30), mr = vol(0x31), vl, vr, fl, fr, a, b, pl, pr;
    u32 i, ms;
    vl = vol(0x32) * ml >> 15; vr = vol(0x33) * mr >> 15;
    fl = vol(0x34) * ml >> 15; fr = vol(0x35) * mr >> 15;
    memset(fm, 0, n * 4);
    opl_render(fm, n);
    if (pcm_hold) pcm_hold--;
    else if (!playing && fifo_n >= pcm_target) playing = 1;
    for (i = 0; i < n; i++) {
        a = fm[i * 2] * fl >> 14;               /* the synthesizer's level is low: + 6 dB */
        b = fm[i * 2 + 1] * fr >> 14;
        if (pcm_get(&pl, &pr)) {
            a += pl * vl >> 15;
            b += pr * vr >> 15;
        }
        a = soft((s32)((s64)a * makeup >> 12));
        b = soft((s32)((s64)b * makeup >> 12));
        if (a > 32767) a = 32767; else if (a < -32768) a = -32768;
        if (b > 32767) b = 32767; else if (b < -32768) b = -32768;
        out[i * 2] = (s16)a;
        out[i * 2 + 1] = (s16)b;
    }
    n_blocks++;
    if (playing) {                              /* the delay the digital sound has before the mix */
        lat_see_min(&pcm_win, (s32)fifo_n);
        ms = fifo_n * 1000u / RATE;
        pcm_lvl[hist6(ms)]++;
        pcm_lvl_n++;
        pcm_lvl_sum += ms;
        if (ms > pcm_lvl_max) pcm_lvl_max = ms;
    }
    win_frames += n;
    if (win_frames >= MS_FRAMES(LAT_WIN_MS)) { win_frames -= MS_FRAMES(LAT_WIN_MS); lat_window(); }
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
    char b[1100];                   /* wvsprintfA writes up to 1024 bytes */
    DWORD w;
    va_list ap;
    va_start(ap, fmt);
    wvsprintfA(b, fmt, ap);
    va_end(ap);
    WriteFile(f, b, lstrlenA(b), &w, NULL);
}

static void direct_log(HANDLE f);

/* ------------------------------------------------------------ Windows' time of day
 * The timer fix makes VTD's clock gain or lose, by an amount the VxD sums up
 * (docs/design.md section 15, "The timer fix"). The millisecond
 * clocks are put right in the VxD. The time of day is counted by VTD itself,
 * so the helper takes the same sum out of it, in whole seconds
 * (tfx_tod_step). Windows cuts every time it is given to whole ticks of
 * 55 ms, so the clock is read again after each step, and what it really
 * moved counts (tfx_tod_moved). The sum of that is kept in the shared
 * memory: a helper started anew goes on from there. Nothing else moves the
 * time of day. */
static s32 time_done, time_part;    /* ms taken out so far, and the us beyond them */
static u32 n_time, time_t0, time_have;

static u64 tsc(void);

/* microseconds, for the time between two readings (khz: the counter's rate, the same for both) */
static u64 us_now(u32 khz)
{
    u64 t;
    if (!khz) return (u64)timeGetTime() * 1000u;
    t = tsc();
    return t / khz * 1000u + t % khz * 1000u / khz;
}

/* The time of day, when it was read, and the timer fix's sum then. 0: this thread was held up around the
 * reading, and the two do not belong together. */
static int time_read(u32 khz, u64 *t, u64 *at, s32 *fix)
{
    SYSTEMTIME st;
    FILETIME ft;
    u64 a = us_now(khz);
    GetSystemTime(&st);
    *fix = shm->clk.fix_ms;
    *at = us_now(khz);
    if (*at - a > 3000u || !SystemTimeToFileTime(&st, &ft)) return 0;
    *t = (u64)ft.dwHighDateTime << 32 | ft.dwLowDateTime;
    return 1;
}

static void clock_right(u32 now)
{
    SYSTEMTIME st;
    FILETIME ft;
    u64 t0, t1, at0, at1, v;
    u32 khz;
    s32 d, i, f0, f1;
    if (shm_bytes < sizeof *shm || shm->clk.magic != W98SB_CLK_MAGIC || now - time_t0 < 1000u) return;
    time_t0 = now;
    if (!time_have) { time_done = shm->clk.time_done_ms; time_have = 1; }
    d = tfx_tod_step(shm->clk.fix_ms, time_done);
    khz = shm->clk.khz;
    if (!d || !time_read(khz, &t0, &at0, &f0)) return;
    v = t0 - (u64)((s64)d * 10000);
    ft.dwLowDateTime = (DWORD)v; ft.dwHighDateTime = (DWORD)(v >> 32);
    if (!FileTimeToSystemTime(&ft, &st) || !SetSystemTime(&st)) return;
    for (i = 0; i < 5; i++) {
        if (!time_read(khz, &t1, &at1, &f1)) continue;
        /* what the chip's starts did to the clock between the readings is the next step's */
        time_part += tfx_tod_moved(d, t0, t1, (u32)(at1 - at0)) + (f1 - f0) * 1000;
        d = time_part / 1000;
        time_part -= d * 1000;
        break;
    }
    time_done += d;
    shm->clk.time_done_ms = time_done;
    n_time++;
}

/* The timer fix's switch (the Settings page's check box): passed on to the VxD,
 * which acts on it where its hooks are installed. */
static int timer_want = 1;
static BOOL ds_ioctl(u32 code, void *in, u32 in_n, void *out, u32 out_n);

static void timer_switch(void)
{
    u32 on = (u32)timer_want;
    ds_ioctl(W98SB_IOCTL_TIMERFIX, &on, 4, NULL, 0);
}

/* "Emulate OPL3 chip for Windows games" (the page's check box, docs/design.md section 16) */
static int winfm_want;

static void winfm_switch(void)
{
    u32 on = (u32)winfm_want;
    ds_ioctl(W98SB_IOCTL_WINFM, &on, 4, NULL, 0);
}

/* for the page: why the fix is not as the switch says, empty when it is */
static const char *timer_text(void)
{
    u32 fix;
    if (!shm || shm_bytes < sizeof *shm || shm->clk.magic != W98SB_CLK_MAGIC) return "";
    fix = shm->clk.fix;
    if (fix & 1) return "";
    switch (fix >> 8) {
    case W98SB_FIX_WHY_OFF:     return timer_want ? "(after a restart of Windows)" : "";
    case W98SB_FIX_WHY_VERSION: return "(not on this Windows version)";
    default:                    return "(could not be installed)";
    }
}

/* BLASTER (docs/design.md section 6). DOS programs find the card by it, so
 * it has to name what the VxD emulates. C:\AUTOEXEC.BAT sets it, in one line
 * that is W98SB's (blaster.h). That line is made equal to the card's settings
 * when the installer runs W98SBH /BLASTER (from [W98SB] in SYSTEM.INI, which
 * the VxD reads at Windows' next start) and whenever a helper starts (from
 * what the VxD emulates), and the file is written only when it would differ.
 * AUTOEXEC.BAT ran before Windows started, so a new line counts from the
 * next start on. For the time between, the helper compares the BLASTER of its
 * own environment, which is AUTOEXEC.BAT's and the DOS boxes', with the card
 * and says so when they differ. W98SBH /NOBLASTER takes the line out (the
 * removal). This is a Windows program: it never runs from a batch file that
 * AUTOEXEC.BAT calls, so DOS is not reading the file while it is replaced. */
static char blaster_env[80];        /* BLASTER as this process got it */
static int blaster_bad;             /* it does not name the card's port, IRQ, DMA channels and MPU port */
static int blaster_wrote;           /* 1: AUTOEXEC.BAT written anew, -1: it could not be */

static u32 blaster_num(const char *s, char key, u32 base)
{
    u32 v;
    for (; *s; s++) {
        if ((*s == key || *s == key + 32) && (s == blaster_env || s[-1] == ' ')) {
            for (v = 0, s++; ; s++) {
                u32 d = *s >= '0' && *s <= '9' ? (u32)(*s - '0') : (*s | 32) >= 'a' && (*s | 32) <= 'f' ? (u32)((*s | 32) - 'a' + 10) : 99;
                if (d >= base) return v;
                v = v * base + d;
            }
        }
    }
    return 0xFFFFFFFFu;
}

/* A text file (path) changed by edit(): the new text goes to a file beside
 * it (tmp), which then takes its name, and the file as it was before W98SB
 * first changed it stays under the name old in the helper's folder (0: no
 * copy, at the removal, which deletes it).
 * Returns 1: written, 0: it is right already, -1: it could not be done. */
#define BL_MAX 65536
static void reg_str(HKEY root, const char *key, const char *name, char *out, DWORD size);
typedef long (*edit_fn)(const char *in, long n, const char *line, char *out, long max);
static int edit_file(const char *path, const char *tmp, const char *oldname, edit_fn edit, const char *line)
{
    static char in[BL_MAX], out[BL_MAX + 256], old[MAX_PATH + 16];
    HANDLE f;
    DWORD n = 0, w = 0, attr;
    long m;
    int len;
    attr = GetFileAttributesA(path);
    if (attr != 0xFFFFFFFFu) {
        f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) return -1;
        if (GetFileSize(f, NULL) > BL_MAX || !ReadFile(f, in, BL_MAX, &n, NULL)) { CloseHandle(f); return -1; }
        CloseHandle(f);
    }
    m = edit(in, (long)n, line, out, sizeof out);
    if (m < 0) return -1;
    if ((DWORD)m == n && !memcmp_n(in, out, (int)n)) return 0;
    if (oldname && attr != 0xFFFFFFFFu) {
        len = (int)GetModuleFileNameA(NULL, old, MAX_PATH);
        while (len > 0 && old[len - 1] != '\\') len--;
        lstrcpyA(old + len, oldname);
        CopyFileA(path, old, TRUE);                 /* TRUE: an earlier one stays */
    }
    f = CreateFileA(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return -1;
    if (!WriteFile(f, out, (DWORD)m, &w, NULL) || w != (DWORD)m) { CloseHandle(f); DeleteFileA(tmp); return -1; }
    FlushFileBuffers(f);
    CloseHandle(f);
    if (attr != 0xFFFFFFFFu) {
        SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
        if (!DeleteFileA(path)) { DeleteFileA(tmp); return -1; }
    }
    if (!MoveFileA(tmp, path)) return -1;           /* the new text is still there, under the name tmp */
    if (attr != 0xFFFFFFFFu) SetFileAttributesA(path, attr);
    return 1;
}

/* AUTOEXEC.BAT with W98SB's line for these settings, or without it (line 0) */
static int blaster_file(const char *line)
{
    static char path[MAX_PATH], tmp[MAX_PATH];
    reg_str(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion\\Setup", "BootDir", path, 8);
    if (path[1] != ':') lstrcpyA(path, "C:\\");
    path[2] = '\\'; path[3] = 0;
    lstrcpyA(tmp, path);
    lstrcatA(path, "AUTOEXEC.BAT");
    lstrcatA(tmp, "AUTOEXEC.$W9");
    return edit_file(path, tmp, line ? "AUTOEXEC.OLD" : NULL, blaster_edit, line);
}

/* SYSTEM.INI with a complete [W98SB] section, or without W98SB's keys (install 0): sysini.h */
static long sysini_line(const char *in, long n, const char *line, char *out, long max)
{
    return sysini_edit(in, n, line != NULL, out, max);
}

static int sysini_file(int install)
{
    static char path[MAX_PATH + 16], tmp[MAX_PATH + 16];
    int r;
    UINT n = GetWindowsDirectoryA(path, MAX_PATH);
    if (!n || n >= MAX_PATH) return -1;
    if (path[n - 1] != '\\') lstrcatA(path, "\\");
    lstrcpyA(tmp, path);
    lstrcatA(path, "SYSTEM.INI");
    lstrcatA(tmp, "SYSTEM.$W9");
    WritePrivateProfileStringA(NULL, NULL, NULL, "SYSTEM.INI");     /* Windows' cached copy to the disk, and forgotten */
    r = edit_file(path, tmp, install ? "SYSTEM.OLD" : NULL, sysini_line, install ? "" : NULL);
    WritePrivateProfileStringA(NULL, NULL, NULL, "SYSTEM.INI");
    return r;
}

static int blaster_sync(u32 port, u32 irq, u32 dma, u32 hdma, u32 mpu)
{
    char line[64];
    wsprintfA(line, W98SB_BLASTER_FMT, port, irq, dma, hdma, mpu);
    return blaster_file(line);
}

/* W98SBH /BLASTER: the line for [W98SB] in SYSTEM.INI as the VxD will read it at Windows' next start
   (the same defaults; settings it would not load with are not written) */
static u32 ini_hex(const char *key, const char *def)
{
    char v[16];
    u32 x = 0, i;
    GetPrivateProfileStringA("W98SB", key, def, v, sizeof v, "SYSTEM.INI");
    for (i = 0; v[i]; i++) {
        u32 d = v[i] >= '0' && v[i] <= '9' ? (u32)(v[i] - '0') : (v[i] | 32) >= 'a' && (v[i] | 32) <= 'f' ? (u32)((v[i] | 32) - 'a' + 10) : 99;
        if (d > 15) break;
        x = x * 16 + d;
    }
    return x;
}

static int blaster_from_ini(void)
{
    u32 irq = GetPrivateProfileIntA("W98SB", "Irq", 5, "SYSTEM.INI"), dma = GetPrivateProfileIntA("W98SB", "Dma", 1, "SYSTEM.INI");
    u32 hdma = GetPrivateProfileIntA("W98SB", "HDma", 5, "SYSTEM.INI");
    if (dma > 3 || hdma > 7 || irq > 15) return -1;
    return blaster_sync(ini_hex("Port", "220"), irq, dma, hdma, ini_hex("Mpu", "330"));
}

static void blaster_check(void)
{
    blaster_env[0] = 0;
    GetEnvironmentVariableA("BLASTER", blaster_env, sizeof blaster_env);
    blaster_bad = blaster_num(blaster_env, 'A', 16) != shm->cfg_port || blaster_num(blaster_env, 'I', 10) != shm->cfg_irq ||
                  blaster_num(blaster_env, 'D', 10) != shm->cfg_dma || blaster_num(blaster_env, 'H', 10) != shm->cfg_hdma ||
                  blaster_num(blaster_env, 'P', 16) != shm->cfg_mpu;
    blaster_wrote = blaster_sync(shm->cfg_port, shm->cfg_irq, shm->cfg_dma, shm->cfg_hdma, shm->cfg_mpu);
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
        fput(f, "helper: BLASTER for DOS programs (the environment): \"%s\"%s%s\r\n", blaster_env,
             blaster_bad ? ", which is not the card's" : "",
             blaster_wrote > 0 ? "; AUTOEXEC.BAT written anew with the card's SET BLASTER line, for Windows' next start" :
             blaster_wrote < 0 ? "; AUTOEXEC.BAT could not be written" : "");
        if (shm_bytes >= sizeof *shm && shm->diag.magic == W98SB_DIAG_MAGIC) {
            const struct w98sb_diag *d = &shm->diag;
            fput(f, "vxd: interrupts (ms <=1, <=3, <=6, <=12, <=24, <=48, more): block end to acknowledgement %lu %lu %lu %lu %lu %lu %lu; "
                 "request to delivery %lu %lu %lu %lu %lu %lu %lu; delivery to the handler's IRET %lu %lu %lu %lu %lu %lu %lu; "
                 "block ends before the last was acknowledged %lu; "
                 "acknowledged with nothing pending %lu\r\n",
                 d->ack_ms[0], d->ack_ms[1], d->ack_ms[2], d->ack_ms[3], d->ack_ms[4], d->ack_ms[5], d->ack_ms[6],
                 d->dlv_ms[0], d->dlv_ms[1], d->dlv_ms[2], d->dlv_ms[3], d->dlv_ms[4], d->dlv_ms[5], d->dlv_ms[6],
                 d->isr_ms[0], d->isr_ms[1], d->isr_ms[2], d->isr_ms[3], d->isr_ms[4], d->isr_ms[5], d->isr_ms[6],
                 d->late, d->ack_idle);
            fput(f, "vxd: interrupt requests held until the handler's IRET %lu, made again by the 20 ms watchdog %lu, handler "
                 "started again before its IRET %lu, IRETs not seen within 100 ms %lu\r\n", shm->irq_held, shm->irq_again,
                 shm->irq_nested, shm->irq_iret_to);
            fput(f, "vxd: handler started while IRQ 0 was in service %lu; the card stood still %lu times, %lu ms in all (no "
                 "time-out and no port access for longer than it makes up for: half a lap of the DMA buffer); longest time "
                 "with another VM running during a transfer %lu ms\r\n", shm->irq_in_irq0, shm->card_held,
                 shm->card_held_ms, shm->other_vm_ms);
            if (shm->clk.magic == W98SB_CLK_MAGIC) {
                const struct w98sb_clock *c = &shm->clk;
                if (c->mode) fput(f, "clock: the CPU's time stamp counter at %lu kHz (measured in %lu windows of 250 ms)", c->khz, c->windows);
                else fput(f, "clock: VTD_Get_Real_Time");
                fput(f, "; in %lu s of sound VTD_Get_Real_Time fell %lu ms behind it and got %lu ms ahead; steps back not taken "
                     "%lu\r\n", c->run_ms / 1000u, c->vtd_lost_ms, c->vtd_ahead_ms, c->back);
                fput(f, "clock: time-outs while a transfer ran, the time between two: <=1.5 ms %lu, <=2 %lu, <=3 %lu, <=5 %lu, "
                     "<=10 %lu, <=20 %lu, <=50 %lu, more %lu; longest %lu us\r\n", c->tick_hist[0], c->tick_hist[1], c->tick_hist[2],
                     c->tick_hist[3], c->tick_hist[4], c->tick_hist[5], c->tick_hist[6], c->tick_hist[7],
                     (u32)((u64)c->tick_max * 1000000u / W98SB_TICK_HZ));
                fput(f, "timer: the timer fix is %s%s; control words for the timer seen %lu, the timer chip started anew %lu times "
                     "(%lu after waiting for a period's end, %lu not: that end did not come), counts without a control word "
                     "left alone %lu\r\n", !(c->fix & 1) ? "not installed" : (c->fix & 2) ? "on" : "installed and switched off",
                     !(c->fix & 1) ? ((c->fix >> 8) == W98SB_FIX_WHY_OFF ? " (switched off when Windows started)" :
                     (c->fix >> 8) == W98SB_FIX_WHY_VERSION ? " (not this Windows version's timer device)" : " (a hook failed)") : "",
                     c->fix_cw, c->fix_starts, c->fix_waited, c->fix_missed, c->fix_alone);
                fput(f, "timer: by that Windows' timer device is %ld ms %s; %ld ms kept from the millisecond clocks (negative: "
                     "added); the time of day set right %lu times by this helper, by %ld ms in all since Windows started\r\n",
                     c->fix_ms < 0 ? -c->fix_ms : c->fix_ms, c->fix_ms < 0 ? "behind" : "ahead", c->fix_sys_ms, n_time,
                     c->time_done_ms);
            }
        }
        fput(f, "helper: pcm records %lu frames %lu, opl writes %lu (resyncs %lu), midi bytes %lu messages %lu, "
             "blocks %lu, lapped %lu, underruns %lu, dropped frames %lu, fifo max %lu\r\n",
             n_pcm_rec, n_pcm_frames, n_opl, n_resync, n_midi, n_midi_msgs, n_blocks, n_lapped, n_underrun, n_dropped,
             max_fifo);
        fput(f, "helper: digital sound waiting before the mix (after each 10 ms block, wanted %lu ms): <=10 ms %lu, "
             "<=20 %lu, <=40 %lu, <=80 %lu, <=160 %lu, more %lu; average %lu ms, longest %lu ms; "
             "caught up 2 %% faster for %lu ms, skipped %lu times, %lu ms\r\n", pcm_target * 1000u / RATE,
             pcm_lvl[0], pcm_lvl[1], pcm_lvl[2], pcm_lvl[3], pcm_lvl[4], pcm_lvl[5],
             pcm_lvl_n ? (u32)(pcm_lvl_sum / pcm_lvl_n) : 0, pcm_lvl_max, pcm_drain_frames * 10u / (RATE / 100u),
             pcm_jumps, pcm_jump_frames * 10u / (RATE / 100u));
        fput(f, "helper: the whole queue had played %lu times when the helper came, %lu ms in all (it did not get to run in time)\r\n",
             n_dry, n_dry_ms);
        fput(f, "helper: waveOut's gaps by the clock: in %lu windows of %lu ms, %lu ms in all, in %lu of them the helper came "
             "too late; the queue grew by itself %lu times, from %lu to %lu ms at most, and went back %lu times%s\r\n", wq_n, (u32)(WQ_WIN_US / 1000), wq_ms,
             wq_held_n, wq_grown, (u32)wq_base * 10, (u32)wq_most * 10, wq_back_n,
             cfg_over & 1 ? " (/Q: it stays as set)" : "");
        fput(f, "helper: fm later than %lu ms after its time stamps, per %lu ms: <=10 ms %lu, <=20 %lu, <=40 %lu, "
             "<=80 %lu, <=160 %lu, more %lu; most %lu ms; caught up %lu ms gradually, skipped %lu times, %lu ms\r\n",
             (u32)((u64)OPL_LAT * 1000 / W98SB_TICK_HZ), (u32)LAT_WIN_MS, fm_lag[0], fm_lag[1], fm_lag[2], fm_lag[3],
             fm_lag[4], fm_lag[5], fm_lag_max, (u32)((u64)fm_drain_ticks * 1000 / W98SB_TICK_HZ), fm_jumps,
             (u32)((u64)fm_jump_ticks * 1000 / W98SB_TICK_HZ));
        fput(f, "helper: loop gaps while a stream runs: <=10 ms %lu, <=20 %lu, <=40 %lu, <=80 %lu, <=160 %lu, more %lu; "
             "longest %lu ms\r\n", gaps[0], gaps[1], gaps[2], gaps[3], gaps[4], gaps[5], max_gap_ms);
        fput(f, "helper: a round's work while a stream runs took: <=0.1 ms %lu, <=0.2 %lu, <=0.5 %lu, <=1 %lu, <=2 %lu, <=5 %lu, "
             "<=10 %lu, more %lu; longest %lu us; cursor pairs every %lu ms (/CP)\r\n", work[0], work[1], work[2], work[3],
             work[4], work[5], work[6], work[7], work_max, ds_pair_ms);
        if (shm && shm_bytes >= sizeof *shm && shm->trace.magic == W98SB_TRACE_MAGIC) {
            const struct w98sb_trace *t = &shm->trace;
            fput(f, "program: its port accesses while a transfer ran, the time between two: <=1.5 ms %lu, <=2 %lu, <=3 %lu, <=5 %lu, "
                 "<=10 %lu, <=20 %lu, <=50 %lu, more %lu; longest %lu us\r\n", t->io_hist[0], t->io_hist[1], t->io_hist[2],
                 t->io_hist[3], t->io_hist[4], t->io_hist[5], t->io_hist[6], t->io_hist[7],
                 (u32)((u64)t->io_max * 1000000u / W98SB_TICK_HZ));
            fput(f, "program: the driver's time in one of them: <=10 us %lu, <=20 %lu, <=50 %lu, <=100 %lu, <=200 %lu, <=500 %lu, "
                 "<=1000 %lu, more %lu; longest %lu us; in a time-out: %lu %lu %lu %lu %lu %lu %lu %lu; longest %lu us\r\n",
                 t->trap_hist[0], t->trap_hist[1], t->trap_hist[2], t->trap_hist[3], t->trap_hist[4], t->trap_hist[5],
                 t->trap_hist[6], t->trap_hist[7], t->trap_max, t->tick_hist[0], t->tick_hist[1], t->tick_hist[2],
                 t->tick_hist[3], t->tick_hist[4], t->tick_hist[5], t->tick_hist[6], t->tick_hist[7], t->tick_max);
        }
        fput(f, "helper: midi %lu ms after the time stamp; bytes sent late by <=1 ms %lu, <=5 %lu, <=10 %lu, "
             "<=20 %lu, <=40 %lu, more %lu; clock mismatches %lu\r\n", midi_lat_ms, n_midi_late[0], n_midi_late[1],
             n_midi_late[2], n_midi_late[3], n_midi_late[4], n_midi_late[5], n_midi_clock);
        fput(f, "helper: FM registers taken over from the driver at the start: %lu set\r\n", n_opl_kept);
        fput(f, "helper: volume boost %ld dB%s, limited samples %lu\r\n", makeup_db,
             makeup_over ? " (/V on the command line)" : "", n_limited);
        fput(f, "helper: delays: %s; waveOut: /Q %lu ms, /P %lu ms; DirectSound: /DL %lu ms, /FL %lu ms\r\n", cfg_text(),
             (u32)g_target * 10, pcm_target * 1000u / RATE, ds_lead_ms, dsm_lead_ms);
        fput(f, "helper: the driver may raise /DL by itself up to %lu ms (/DLMAX)\r\n",
             ds_lead_max_ms > ds_lead_ms ? ds_lead_max_ms : ds_lead_ms);
        direct_log(f);
        fput(f, "helper: devices close when idle after %lu ms (MIDI %lu ms); waveOut opened %lu times, midiOut %lu times; the "
             "longest opening of the mix's device took %lu ms; old answers of DDHELP cleared %lu times\r\n",
             idle_ms, idle_ms * 10, n_wave_open, n_midi_open, open_max, n_dd_old);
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

/* the direct path's lines: which way the digital sound goes and why, then the VxD's counters */
static void direct_log(HANDLE f)
{
    static const char *const why[] = { "never", "the helper said so", "no cursor pair for 3 s", "the helper's handle was closed",
                                       "Windows ended" };
    const struct w98sb_direct *d = &shm->direct;
    u32 r = d->rate ? d->rate : 1, i, n = 0;
    if (ds_on && d->state != W98SB_DS_ON)
        fput(f, "helper: digital sound goes through waveOut: the VxD has a DirectSound buffer and no usable cursor pair yet\r\n");
    else if (ds_on)
        fput(f, "helper: digital sound goes straight into a DirectSound %s buffer, written by the VxD (%lu Hz, %lu ms "
             "beyond the write cursor)\r\n", ds_hw ? "hardware" : "software", ds_rate, ds_lead_ms);
    else
        fput(f, "helper: digital sound goes through waveOut: %s (%08lX)\r\n", ds_why, ds_hr);
    fput(f, "helper: DirectSound opened %lu times, buffers made %lu, lent to the VxD %lu times, another rate set %lu times, "
         "buffer lost %lu times, given back by the VxD %lu times, records played through the helper's mix after the VxD "
         "took over %lu, waveOut busy while DirectSound was open %lu times, buffers given back cleared %lu\r\n",
         n_ds_open, n_ds_buf, n_ds_attach, n_ds_retune, n_ds_lost, n_ds_gone, n_ds_old, n_wave_busy, n_ds_wiped);
    if (dsm_on)
        fput(f, "helper: FM and the helper's mix go through a DirectSound %s buffer (%lu ms beyond the write cursor, "
             "register writes %lu ms after their time stamps)\r\n", dsm_hw ? "hardware" : "software", dsm_lead_ms,
             (u32)((u64)OPL_LAT_DS * 1000 / W98SB_TICK_HZ));
    else if (dsm && ds_allow)
        fput(f, "helper: FM and the helper's mix go through a DirectSound %s buffer, which rests while nothing plays\r\n",
             dsm_hw ? "hardware" : "software");
    else
        fput(f, "helper: FM and the helper's mix go through waveOut: %s (%08lX)\r\n", ds_allow ? dsm_why : ds_why,
             ds_allow ? dsm_hr : ds_hr);
    fput(f, "helper: the mix in DirectSound: started %lu times, rounds %lu (after <=10 ms %lu, <=20 %lu, <=40 %lu, <=80 %lu, "
         "<=160 %lu, more %lu), gaps %lu (%lu ms in all, the longest %lu ms), frames written between the play and the "
         "write cursor %lu, buffer cleared %lu times, lost %lu times; the FM cursor against the VxD's clock: within 1 ms "
         "%lu, <=3 %lu, <=10 %lu, <=100 %lu, more %lu, set anew %lu times\r\n",
         n_dsm_start, n_dsm_rounds, dsm_gapms[0], dsm_gapms[1], dsm_gapms[2], dsm_gapms[3], dsm_gapms[4], dsm_gapms[5],
         n_dsm_gaps, dsm_gap_frames * 10u / (RATE / 100u), dsm_gap_max, dsm_unsafe, n_dsm_wipe, n_dsm_lost,
         dsm_tie[0], dsm_tie[1], dsm_tie[2], dsm_tie[3], dsm_tie[4], n_dsm_far);
    if (!d->attaches) return;
    fput(f, "direct: %s (last stopped: %s), buffers taken %lu, %lu Hz, %lu frames beyond a write cursor %lu frames ahead of "
         "the play cursor (%lu ms in all); frames taken %lu, chunks sent to the ring because of their rate %lu\r\n",
         d->state == W98SB_DS_ON ? "writing" : d->state == W98SB_DS_WAIT ? "waiting for a cursor pair" : "off",
         d->why < 5 ? why[d->why] : "?", d->attaches, d->rate, d->lead, d->dist, (d->lead + d->dist) * 1000u / r,
         d->frames, d->ring_chunks);
    fput(f, "direct: gaps %lu (sound that came after the play cursor had passed: %lu frames, the longest %lu ms), frames "
         "written between the play and the write cursor %lu, streams started %lu, started anew because the lead was off "
         "%lu, drift: frames left out %lu, repeated %lu; limited samples %lu\r\n", d->gaps, d->lost,
         d->gap_max * 1000u / r, d->unsafe, d->starts, d->resyncs, d->drops, d->dups, d->limited);
    if (shm_bytes >= sizeof *shm)
        fput(f, "direct: the lead grew by itself %lu times and came down a step %lu times: now %lu ms, the highest %lu ms, the "
             "limit %lu ms; handed back to waveOut because sound still came too late %lu times\r\n", d->lead_ups, d->lead_downs,
             d->lead * 1000u / r, d->lead_top * 1000u / r, d->lead_limit * 1000u / r, n_ds_late);
    fput(f, "direct: lead after a time-out's poll: %ld to %ld frames, %lu on average (wanted %lu)\r\n", d->ahead_min,
         d->ahead_max, d->ahead_n ? d->ahead_sum / d->ahead_n : 0, d->lead);
    for (i = 0; i < W98SB_DS_BUCKETS; i++) n += d->tick_hist[i];
    fput(f, "direct: %lu time-outs while a stream ran, the time between two: <=1.5 ms %lu, <=2 %lu, <=3 %lu, <=5 %lu, "
         "<=10 %lu, <=20 %lu, <=50 %lu, more %lu; longest %lu us\r\n", n, d->tick_hist[0], d->tick_hist[1], d->tick_hist[2],
         d->tick_hist[3], d->tick_hist[4], d->tick_hist[5], d->tick_hist[6], d->tick_hist[7],
         (u32)((u64)d->tick_max * 1000000u / W98SB_TICK_HZ));
    fput(f, "direct: cursor pairs %lu, left out as slow %lu, longest time without one %lu ms; reported minus extrapolated "
         "play cursor: %lu frames on average, more than 5 ms away %lu times, cursor set anew %lu times\r\n", d->pairs,
         d->pairs_slow, (u32)((u64)d->pair_gap_max * 1000u / W98SB_TICK_HZ), d->pairs ? d->err_sum / d->pairs : 0,
         d->err_big, d->err_far);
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
    wq_blocks = 0;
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

/* ------------------------------------------------------------ the direct path
 * Digital sound without the helper in its way (docs/design.md section 11):
 * a looping DirectSound hardware buffer with global focus, 16-bit stereo at
 * the DOS program's sample rate, lent to the VxD, which writes it from ring
 * 0. The helper only says where the play cursor is, every round. It starts
 * when digital sound arrives through the ring, and whenever something is
 * missing the sound simply keeps arriving there and plays through waveOut. */

static BOOL ds_ioctl(u32 code, void *in, u32 in_n, void *out, u32 out_n)
{
    DWORD n;
    return DeviceIoControl(g_dev, code, in, in_n, out, out_n, &n, NULL);
}

/* DirectDraw and DirectSound let DDHELP.EXE do some of their work, one
 * request at a time under a mutex, and wait for one event as its answer. A
 * DirectDraw program that is ended from outside can leave that event set. The
 * next request then takes the old answer for its own, and in
 * DirectSoundCreate DirectSound frees memory that DDHELP still writes to: the
 * list of free blocks in a heap all programs share is damaged, and this or a
 * later call faults (docs/design.md section 11). While we hold the mutex no
 * sender waits for an answer, so an event that is set is an old one. When the
 * mutex comes from a program that has just been ended, DDHELP may still be at
 * its request: its answer gets a moment to arrive. Without these names
 * (DirectX does not document them) there is nothing to do. */
static void dd_answer_clear(void)
{
    HANDLE m = OpenMutexA(MUTEX_ALL_ACCESS, FALSE, "__DDHelpMutex__"), e;
    DWORD w;
    if (!m) return;
    w = WaitForSingleObject(m, 200);
    if (w == WAIT_OBJECT_0 || w == WAIT_ABANDONED) {
        e = OpenEventA(EVENT_ALL_ACCESS, FALSE, "__DDHelpAckEvent__");
        if (e) {
            if (WaitForSingleObject(e, w == WAIT_ABANDONED ? 200 : 0) == WAIT_OBJECT_0) n_dd_old++;     /* the wait clears it */
            CloseHandle(e);
        }
        ReleaseMutex(m);
    }
    CloseHandle(m);
}

/* A buffer goes back to DirectSound stopped and full of silence: no sound of
 * ours, and no magic word, stays in memory that Windows hands to the next
 * program. The VxD has let go of it before (every caller detaches first).
 * A lost buffer does not lock, and is released as it is. */
static void ds_free(LPDIRECTSOUNDBUFFER *b, u32 bytes)
{
    void *p1 = NULL, *p2 = NULL;
    DWORD n1 = 0, n2 = 0;
    if (!*b) return;
    IDirectSoundBuffer_Stop(*b);
    if (SUCCEEDED(IDirectSoundBuffer_Lock(*b, 0, bytes, &p1, &n1, &p2, &n2, 0))) {
        if (p1) memset(p1, 0, n1);
        if (p2) memset(p2, 0, n2);
        IDirectSoundBuffer_Unlock(*b, p1, n1, p2, n2);
        n_ds_wiped++;
    }
    IDirectSoundBuffer_Release(*b);
    *b = NULL;
}

static void ds_close(void)
{
    u32 hands_off = (u32)ds_lost;
    if (ds_on) ds_ioctl(W98SB_IOCTL_DS_DETACH, &hands_off, 4, NULL, 0);     /* before the memory goes */
    ds_on = 0;
    ds_lost = 0;
    ds_free(&dsb, DS_FRAMES * 4);
    ds_free(&dsm, DSM_FRAMES * 4);
    dsm_on = 0;
    opl_lat = OPL_LAT;
    if (ds) { dd_answer_clear(); IDirectSound_Release(ds); ds = NULL; }
    if (ds_wnd) { DestroyWindow(ds_wnd); ds_wnd = NULL; }
}

/* the direct path does not work: for good, or to be tried again in 5 s */
static int ds_off(const char *why, HRESULT hr, int for_good)
{
    u32 hands_off = (u32)ds_lost;
    if (for_good || !dsm) ds_close();
    else {                              /* only this buffer: the mix plays on in its own */
        if (ds_on) ds_ioctl(W98SB_IOCTL_DS_DETACH, &hands_off, 4, NULL, 0);
        ds_on = 0;
        ds_lost = 0;
        ds_free(&dsb, DS_FRAMES * 4);
    }
    ds_why = why;
    ds_hr = (u32)hr;
    if (for_good) ds_allow = 0;
    else { ds_retry = timeGetTime() + 5000; ds_retry_set = 1; }
    return 0;
}

static int ds_open(void)
{
    typedef HRESULT (WINAPI *create_fn)(LPCGUID, LPDIRECTSOUND *, LPUNKNOWN);
    static HMODULE dll;
    create_fn create;
    WNDCLASSA wc;
    DSCAPS c;
    HRESULT hr;
    dd_answer_clear();                          /* DSOUND.DLL asks DDHELP when it is loaded, too */
    if (!dll) dll = LoadLibraryA("DSOUND.DLL");
    create = dll ? (create_fn)(void *)GetProcAddress(dll, "DirectSoundCreate") : NULL;
    if (!create) return ds_off("no DSOUND.DLL (DirectX is not installed)", 0, 1);
    dd_answer_clear();
    hr = create(NULL, &ds, NULL);
    if (FAILED(hr)) { ds = NULL; return ds_off("DirectSoundCreate failed", hr, 1); }
    /* DirectSound wants a window. A hidden one will do, with global focus on the buffer. */
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "W98SBH";
    RegisterClassA(&wc);
    ds_wnd = CreateWindowExA(0, "W98SBH", "W98SBH", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, wc.hInstance, NULL);
    hr = IDirectSound_SetCooperativeLevel(ds, ds_wnd, DSSCL_PRIORITY);
    if (FAILED(hr)) return ds_off("DirectSound's SetCooperativeLevel failed", hr, 1);
    memset(&c, 0, sizeof c);
    c.dwSize = sizeof c;
    hr = IDirectSound_GetCaps(ds, &c);
    if (!ds_soft && (FAILED(hr) || (c.dwFlags & DSCAPS_EMULDRIVER) || !c.dwMaxHwMixingStreamingBuffers))
        return ds_off("the sound card's driver has no DirectSound hardware buffers", hr, 1);
    n_ds_open++;
    return 1;
}

static void ds_round(u32 now);

/* Digital sound at this rate came through the ring: lend the VxD a buffer
 * for it. Another rate than before is a SetFrequency (the card resamples),
 * or a new buffer where the driver cannot do that. */
static void ds_attach(u32 rate, u32 now)
{
    static const char *const err[] = { "", "the driver refuses the buffer's address", "the driver refuses the buffer's format",
        "the driver does not see the buffer at Lock's address", "the buffer's pages cannot be locked" };
    struct w98sb_ds_attach a;
    DSBUFFERDESC1 d;                    /* the first version of the structure: every DirectX takes it */
    DSBCAPS bc;
    WAVEFORMATEX f;
    void *p1 = NULL, *p2 = NULL;
    DWORD n1 = 0, n2 = 0;
    u32 res = 0, *w;
    HRESULT hr;
    if (rate < 4000 || rate > DS_FRAMES * 4) return;    /* the VxD wants a buffer of 250 ms or more */
    if (!ds && !ds_open()) return;
    if (ds_on && shm->direct.state == W98SB_DS_OFF) n_ds_gone++;    /* it let go by itself, and the sound came back here */
    if (ds_on) ds_ioctl(W98SB_IOCTL_DS_DETACH, NULL, 0, NULL, 0);
    ds_on = 0;
    if (dsb) {
        IDirectSoundBuffer_Stop(dsb);
        if (rate != ds_rate) {
            if (ds_freq && SUCCEEDED(IDirectSoundBuffer_SetFrequency(dsb, rate))) n_ds_retune++;
            else ds_free(&dsb, DS_FRAMES * 4);
        }
    }
    if (!dsb) {
        memset(&f, 0, sizeof f);
        f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 2; f.nSamplesPerSec = rate;
        f.wBitsPerSample = 16; f.nBlockAlign = 4; f.nAvgBytesPerSec = rate * 4;
        memset(&d, 0, sizeof d);
        d.dwSize = sizeof d;
        d.dwBufferBytes = DS_FRAMES * 4;
        d.lpwfxFormat = &f;
        d.dwFlags = DSBCAPS_GLOBALFOCUS | DSBCAPS_CTRLFREQUENCY | (ds_soft ? 0 : DSBCAPS_LOCHARDWARE);
        ds_freq = 1;
        hr = IDirectSound_CreateSoundBuffer(ds, (LPCDSBUFFERDESC)&d, &dsb, NULL);
        if (FAILED(hr)) {               /* without the frequency control: another rate then takes a new buffer */
            d.dwFlags &= ~(DWORD)DSBCAPS_CTRLFREQUENCY;
            ds_freq = 0;
            hr = IDirectSound_CreateSoundBuffer(ds, (LPCDSBUFFERDESC)&d, &dsb, NULL);
        }
        if (FAILED(hr)) { dsb = NULL; ds_off("DirectSound gives no hardware buffer with global focus", hr, 1); return; }
        memset(&bc, 0, sizeof bc);
        bc.dwSize = sizeof bc;
        IDirectSoundBuffer_GetCaps(dsb, &bc);
        ds_hw = (bc.dwFlags & DSBCAPS_LOCHARDWARE) != 0;
        if (!ds_hw && !ds_soft) { ds_off("DirectSound gave a software buffer", 0, 1); return; }
        n_ds_buf++;
    }
    ds_rate = rate;
    /* The VxD starts only when it reads these words at both ends of the range Lock names. */
    hr = IDirectSoundBuffer_Lock(dsb, 0, DS_FRAMES * 4, &p1, &n1, &p2, &n2, 0);
    if (FAILED(hr)) { ds_off("Lock on the DirectSound buffer failed", hr, 1); return; }
    if (n1 == DS_FRAMES * 4) {
        w = (u32 *)p1;
        w[0] = W98SB_DS_MAGIC0; w[1] = W98SB_DS_MAGIC1;
        w[DS_FRAMES - 2] = W98SB_DS_MAGIC0; w[DS_FRAMES - 1] = W98SB_DS_MAGIC1;
    }
    IDirectSoundBuffer_Unlock(dsb, p1, n1, p2, n2);
    if (n1 != DS_FRAMES * 4) { ds_off("Lock gave the DirectSound buffer in two pieces", 0, 1); return; }
    a.addr = (u32)p1; a.bytes = DS_FRAMES * 4; a.rate = rate; a.lead_ms = ds_lead_ms; a.gain = (u32)makeup;
    a.lead_max_ms = ds_lead_max_ms;
    if (!ds_ioctl(W98SB_IOCTL_DS_ATTACH, &a, sizeof a, &res, sizeof res)) { ds_off("W98SB.VXD does not take a buffer", 0, 1); return; }
    if (res) { ds_off(res < 5 ? err[res] : "the driver refuses the buffer", 0, 1); return; }
    ds_on = 1;                          /* from here on the VxD's: detach before anything happens to the buffer */
    hr = IDirectSoundBuffer_Play(dsb, 0, 0, DSBPLAY_LOOPING);
    if (FAILED(hr)) { ds_off("Play on the DirectSound buffer failed", hr, 0); return; }
    n_ds_attach++;
    ds_act = ds_att_ms = ds_gaps_t = now;
    ds_bad = 0;
    ds_gaps0 = shm->direct.gaps;
    ds_seen = shm->direct.frames;
    ds_slow0 = shm->direct.pairs_slow;
    /* What came through the ring until now waits in the FIFO. The VxD plays only what comes
       from here on, so that plays out through waveOut: the start of a sound is not lost. */
    if (fifo_n) playing = 1;
    rs_have = 0; rs_pos = 0;
    ds_round(now);                      /* the first pair starts the writing */
}

/* every round while the VxD writes: where the play cursor is, by the VxD's clock */
static void ds_round(u32 now)
{
    struct w98sb_ds_pair pr;
    DWORD play = 0, write = 0;
    HRESULT hr;
    if (shm->direct.state == W98SB_DS_OFF) {    /* it let go by itself (no pair for 3 s): the next sound asks again */
        ds_on = 0;
        IDirectSoundBuffer_Stop(dsb);
        n_ds_gone++;
        ds_why = "the driver gave the buffer back, the helper was held off too long";
        return;
    }
    if (now - ds_pair_t < ds_pair_ms && shm->direct.pairs) return;     /* the VxD extrapolates between two pairs */
    ds_pair_t = now;
    if (!ds_ioctl(W98SB_IOCTL_DS_TIME, NULL, 0, &pr.time, 4)) return;
    hr = IDirectSoundBuffer_GetCurrentPosition(dsb, &play, &write);
    if (hr == DSERR_BUFFERLOST) { n_ds_lost++; ds_lost = 1; ds_off("the DirectSound buffer was lost", hr, 0); return; }
    if (FAILED(hr)) return;
    pr.play = play; pr.write = write;
    ds_ioctl(W98SB_IOCTL_DS_PAIR, &pr, sizeof pr, NULL, 0);
    if (shm->direct.frames != ds_seen) { ds_seen = shm->direct.frames; ds_act = now; }
    /* The last resort: the automatic lead is at its limit and sound still comes too late, 50 gaps or
       more in each of three periods of 10 s in a row. This program's sound is better off in the
       helper's queue. DirectSound is tried again a minute later. */
    if (now - ds_gaps_t >= 10000u) {
        if (shm_bytes >= sizeof *shm && shm->direct.lead_limit > shm->direct.rate * ds_lead_ms / 1000u &&
            shm->direct.lead >= shm->direct.lead_limit && shm->direct.gaps - ds_gaps0 >= 50u) ds_bad++;
        else ds_bad = 0;
        if (ds_bad >= 3) {
            ds_bad = 0;
            n_ds_late++;
            ds_off("sound arrived too late for DirectSound, also with the longest lead", 0, 0);
            ds_retry = now + 60000u;
            return;
        }
        ds_gaps0 = shm->direct.gaps;
        ds_gaps_t = now;
    }
}

/* ------------------------------------------------------------ the mix in DirectSound
 * With DirectSound open anyway, the helper's own mix does not need
 * waveOut's queue either (docs/design.md section 12): a second looping
 * buffer, 44.1 kHz 16-bit stereo, which this thread fills every round up to
 * /FL ms beyond the write cursor (dsmix.h). The FM render cursor is tied to
 * the VxD's clock in the same round, so a register write needs only
 * OPL_LAT_DS of reserve. A round that comes later than the lead is a gap. */
static int dsm_fail(const char *why, HRESULT hr, int for_good)
{
    ds_free(&dsm, DSM_FRAMES * 4);
    dsm_on = 0;
    opl_lat = OPL_LAT;
    dsm_why = why;
    dsm_hr = (u32)hr;
    if (for_good) dsm_ok = 0;
    else { dsm_retry = timeGetTime() + 5000; dsm_retry_set = 1; }
    return 0;
}

static int dsm_wipe(void)
{
    void *p1 = NULL, *p2 = NULL;
    DWORD n1 = 0, n2 = 0;
    HRESULT hr = IDirectSoundBuffer_Lock(dsm, 0, DSM_FRAMES * 4, &p1, &n1, &p2, &n2, 0);
    if (FAILED(hr)) return 0;
    if (p1) memset(p1, 0, n1);
    if (p2) memset(p2, 0, n2);
    IDirectSoundBuffer_Unlock(dsm, p1, n1, p2, n2);
    return 1;
}

/* 1: the mix plays through DirectSound from now on */
static int dsm_start(u32 now)
{
    DSBUFFERDESC1 d;
    DSBCAPS bc;
    WAVEFORMATEX f;
    HRESULT hr;
    if (!ds_allow || !dsm_ok || (dsm_retry_set && (s32)(now - dsm_retry) < 0)) return 0;
    if (!ds && !ds_open()) return 0;
    if (!dsm) {
        memset(&f, 0, sizeof f);
        f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 2; f.nSamplesPerSec = RATE;
        f.wBitsPerSample = 16; f.nBlockAlign = 4; f.nAvgBytesPerSec = RATE * 4;
        memset(&d, 0, sizeof d);
        d.dwSize = sizeof d;
        d.dwBufferBytes = DSM_FRAMES * 4;
        d.lpwfxFormat = &f;
        d.dwFlags = DSBCAPS_GLOBALFOCUS | (ds_soft ? 0 : DSBCAPS_LOCHARDWARE);
        hr = IDirectSound_CreateSoundBuffer(ds, (LPCDSBUFFERDESC)&d, &dsm, NULL);
        if (FAILED(hr)) { dsm = NULL; return dsm_fail("DirectSound gives no hardware buffer for the mix", hr, 1); }
        memset(&bc, 0, sizeof bc);
        bc.dwSize = sizeof bc;
        IDirectSoundBuffer_GetCaps(dsm, &bc);
        dsm_hw = (bc.dwFlags & DSBCAPS_LOCHARDWARE) != 0;
        if (!dsm_hw && !ds_soft) return dsm_fail("DirectSound gave a software buffer for the mix", 0, 1);
    }
    dsmix_init(&dm, DSM_FRAMES, MS_FRAMES(dsm_lead_ms), MS_FRAMES(DSM_BACK_MS));
    hr = IDirectSoundBuffer_Play(dsm, 0, 0, DSBPLAY_LOOPING);
    if (FAILED(hr)) return dsm_fail("Play on the mix's DirectSound buffer failed", hr, 0);
    dsm_on = 1;
    opl_lat = OPL_LAT_DS;
    dsm_last = now;
    ds_act = now;
    n_dsm_start++;
    return 1;
}

/* the idle time is over: the buffer rests (a stopped buffer cannot loop when Windows hangs) */
static void dsm_stop(void)
{
    if (dsm) IDirectSoundBuffer_Stop(dsm);
    dsm_on = 0;
    opl_lat = OPL_LAT;
}

static void render(s16 *out, u32 n);

static void dsm_render(void *p, u32 bytes)
{
    s16 *q = p;
    u32 n = bytes / 4, k;
    while (n) {
        k = n > BLOCK ? BLOCK : n;
        render(q, k);
        q += k * 2;
        n -= k;
    }
}

/* every round: render up to the lead, silence behind, and the FM cursor to the VxD's clock */
static void dsm_round(u32 now)
{
    struct dsmix_plan pl;
    void *p1 = NULL, *p2 = NULL;
    DWORD n1 = 0, n2 = 0, play = 0, write = 0;
    u32 t = 0, t_ms = timeGetTime(), gap = now - dsm_last, ms, a;
    int tie = ds_ioctl(W98SB_IOCTL_DS_TIME, NULL, 0, &t, 4);
    s32 diff, c;
    HRESULT hr = IDirectSoundBuffer_GetCurrentPosition(dsm, &play, &write);
    if (hr == DSERR_BUFFERLOST) { n_dsm_lost++; dsm_fail("the mix's DirectSound buffer was lost", hr, 0); return; }
    if (FAILED(hr)) return;
    if (timeGetTime() - t_ms > 1) tie = 0;      /* held up between the clock and the cursor: they do not belong together */
    dsm_last = now;
    ds_act = now;
    n_dsm_rounds++;
    dsm_gapms[gap <= 10 ? 0 : gap <= 20 ? 1 : gap <= 40 ? 2 : gap <= 80 ? 3 : gap <= 160 ? 4 : 5]++;
    dsmix_round(&dm, play / 4, write / 4, gap > DSM_FRAMES / 2 * 1000u / RATE, &pl);
    if (pl.wipe) {
        n_dsm_wipe++;
        if (!dsm_wipe()) { dsm_fail("Lock on the mix's DirectSound buffer failed", 0, 0); return; }
    }
    if (pl.skip) {                              /* a gap: that time is gone for FM too */
        ms = pl.skip * 1000u / RATE;
        n_dsm_gaps++;
        dsm_gap_frames += pl.skip;
        if (ms > dsm_gap_max) dsm_gap_max = ms;
        opl_skip((u32)((u64)pl.skip * W98SB_TICK_HZ / RATE));
    }
    dsm_unsafe += pl.unsafe;
    if (pl.n) {
        hr = IDirectSoundBuffer_Lock(dsm, pl.at * 4, pl.n * 4, &p1, &n1, &p2, &n2, 0);
        if (FAILED(hr)) { dsm_fail("Lock on the mix's DirectSound buffer failed", hr, 0); return; }
        if (p1) dsm_render(p1, n1);
        if (p2) dsm_render(p2, n2);
        IDirectSoundBuffer_Unlock(dsm, p1, n1, p2, n2);
    }
    if (pl.clr_n && SUCCEEDED(IDirectSoundBuffer_Lock(dsm, pl.clr_at * 4, pl.clr_n * 4, &p1, &n1, &p2, &n2, 0))) {
        if (p1) memset(p1, 0, n1);
        if (p2) memset(p2, 0, n2);
        IDirectSoundBuffer_Unlock(dsm, p1, n1, p2, n2);
    }
    /* The mix now ends lead beyond the write cursor, and that end is the
       present: the render cursor belongs at the VxD's clock. */
    if (tie && !pl.short_by) {
        diff = (s32)(t - opl_cur);
        c = dsmix_tie(diff, (s32)(W98SB_TICK_HZ / 10));
        a = (u32)(diff < 0 ? -diff : diff);
        dsm_tie[a <= MS_TICKS(1) ? 0 : a <= MS_TICKS(3) ? 1 : a <= MS_TICKS(10) ? 2 : a <= MS_TICKS(100) ? 3 : 4]++;
        if (c == diff && c) n_dsm_far++;
        if (c > 0) opl_skip((u32)c);
        else opl_cur += (u32)c;
        opl_synced = 1;
    }
}

/* ------------------------------------------------------------ settings and status
 * The delays come as a preset from the registry, and the status goes there
 * in plain words, for the page in Device Manager (docs/design.md section
 * 13). The page is a 16-bit DLL: it sees the registry and windows, not the
 * helper's memory. The status is written only when the page asks (a posted
 * message) and when the helper starts or ends, and only what has changed. */
static HWND st_wnd;
static int st_ask;
static int dig_last, mix_last;          /* the path last taken: 0 none yet, 1 DirectSound, 2 waveOut */

static const char *cfg_text(void)
{
    static char b[96];
    wsprintfA(b, (cfg_over & 15) == 15 ? "set by options on the command line" :
              cfg_over ? "preset %s, changed by options on the command line" : "preset %s", presets[cfg_preset - 1].name);
    return b;
}

/* a string from the registry; empty when it is not there */
static void reg_str(HKEY root, const char *key, const char *name, char *out, DWORD size)
{
    DWORD type = 0;
    HKEY k;
    out[0] = 0;
    if (RegOpenKeyExA(root, key, 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    size--;
    if (RegQueryValueExA(k, name, NULL, &type, (BYTE *)out, &size) != ERROR_SUCCESS || type != REG_SZ) size = 0;
    out[size] = 0;
    RegCloseKey(k);
}

static void cfg_load(int *target)
{
    static const int boosts[W98SB_BOOSTS] = W98SB_BOOST_TABLE;
    char v[8], t[8];
    int i;
    reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, W98SB_REG_PRESET, v, sizeof v);
    if (v[0] >= '1' && v[0] < '1' + W98SB_PRESETS && !v[1]) cfg_preset = v[0] - '0';
    reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, W98SB_REG_COMPAT, v, sizeof v);
    if (v[0] == '1' && !v[1]) { ds_allow = 0; ds_why = WHY_SETTING; }
    reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, W98SB_REG_TIMERFIX, v, sizeof v);
    timer_want = !(v[0] == '0' && !v[1]);
    reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, W98SB_REG_WINFM, v, sizeof v);
    winfm_want = v[0] == '1' && !v[1];
    reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, W98SB_REG_BOOST, v, sizeof v);
    for (i = 0, makeup_db = 0; i < W98SB_BOOSTS; i++) {
        wsprintfA(t, "%d", boosts[i]);
        if (!lstrcmpA(v, t)) makeup_db = boosts[i];
    }
    *target = presets[cfg_preset - 1].q / 10;
    pcm_target = MS_FRAMES(presets[cfg_preset - 1].p);
    ds_lead_ms = presets[cfg_preset - 1].dl;
    ds_lead_max_ms = presets[cfg_preset - 1].dlmax;
    dsm_lead_ms = presets[cfg_preset - 1].fl;
}

/* The status key, made below the installer's key only: a helper that still
 * runs after the removal must not bring the key back. */
static int status_key(HKEY *k)
{
    HKEY top;
    LONG r;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, 0, KEY_READ | KEY_WRITE, &top) != ERROR_SUCCESS) return 0;
    r = RegCreateKeyA(top, W98SB_REG_STATUS_SUB, k);
    RegCloseKey(top);
    return r == ERROR_SUCCESS;
}

/* Each value is written when it changes, and once by every helper whatever it
 * is: an empty text must replace what an earlier helper left there. */
static void st_set(HKEY k, int i, const char *name, const char *text)
{
    static char old[9][W98SB_ST_MAX];
    static u8 written[9];
    if (written[i] && !lstrcmpA(old[i], text)) return;
    written[i] = 1;
    lstrcpynA(old[i], text, W98SB_ST_MAX);
    RegSetValueExA(k, name, 0, REG_SZ, (const BYTE *)old[i], (DWORD)lstrlenA(old[i]) + 1);
}

/* driver: NULL when the VxD runs, else why the helper cannot work */
/* the constants the page computes with are the helper's (w98sbcfg.h) */
typedef char fm_wave_ms_ok[(OPL_LAT * 1000u + W98SB_TICK_HZ / 2) / W98SB_TICK_HZ == W98SB_FM_WAVE_MS ? 1 : -1];
typedef char fm_ds_ms_ok[(OPL_LAT_DS * 1000u + W98SB_TICK_HZ / 2) / W98SB_TICK_HZ == W98SB_FM_DS_MS ? 1 : -1];

static int has(const char *s, const char *part)
{
    int n = lstrlenA(part);
    for (; *s; s++) if (!memcmp_n(s, part, n)) return 1;
    return 0;
}

/* The compatible path and, in a word, why: the user's setting, no hardware
 * buffers, or anything else that keeps DirectSound away (the log has it). */
static const char *compat_text(const char *why)
{
    if (why == WHY_SETTING || !lstrcmpA(why, "/NODS")) return "Compatible path (forced by setting)";
    if (has(why, "hardware buffer") || has(why, "software buffer")) return "Compatible path (hardware buffers not available)";
    if (has(why, "too late")) return "Compatible path (sound arrived too late)";
    return "Compatible path (DirectSound not available)";
}

/* driver: NULL when the VxD runs, else why the helper cannot work */
static void status_write(const char *driver)
{
    char b[512], path[4];
    const char *mix_why = ds_allow ? dsm_why : ds_why, *driver_text = "Running";
    u32 q = (u32)g_target * 10, p = pcm_target * 1000u / RATE, dl = ds_lead_ms;
    HKEY k;
    /* the lead in use, when the driver has raised it by itself */
    if (shm && ds_on && shm->direct.rate) dl = (shm->direct.lead * 1000u + shm->direct.rate / 2u) / shm->direct.rate;
    static int cleared;
    if (!status_key(&k)) return;
    if (!cleared) {         /* this helper's first status: nothing of an earlier helper or version stays */
        char name[64];
        DWORD n = sizeof name;
        cleared = 1;
        while (RegEnumValueA(k, 0, name, &n, NULL, NULL, NULL, NULL) == ERROR_SUCCESS && RegDeleteValueA(k, name) == ERROR_SUCCESS)
            n = sizeof name;
    }
    if (!driver && blaster_bad) {
        wsprintfA(b, "Running, but BLASTER is not A%lX I%lu D%lu H%lu P%lX: restart Windows", shm->cfg_port, shm->cfg_irq,
                  shm->cfg_dma, shm->cfg_hdma, shm->cfg_mpu);
        driver_text = b;
    }
    st_set(k, 0, W98SB_ST_DRIVER, driver ? driver : driver_text);
    if (!driver) {
        path[0] = (ds_on && shm->direct.state == W98SB_DS_ON) || dig_last == 1 ? 'D' : dig_last == 2 || !ds_allow ? 'C' : '?';
        path[1] = dsm_on || mix_last == 1 ? 'D' : mix_last == 2 || !ds_allow || !dsm_ok ? 'C' : '?';
        path[2] = cfg_over ? '*' : 0;       /* an option on the command line goes before the preset */
        path[3] = 0;
        st_set(k, 1, W98SB_ST_DIGITAL, path[0] == 'D' ? (ds_hw || !ds_on ? "DirectSound (hardware buffers)" :
               "DirectSound (software buffer)") : path[0] == 'C' ? compat_text(ds_why) : "Idle");
        st_set(k, 2, W98SB_ST_FM, path[1] == 'D' ? (dsm_hw || !dsm ? "DirectSound (hardware buffers)" :
               "DirectSound (software buffer)") : path[1] == 'C' ? compat_text(mix_why) : "Idle");
        if (path[0] == '?' || path[1] == '?')
            wsprintfA(b, W98SB_FMT_BOTH, dl, dsm_lead_ms + W98SB_FM_DS_MS, q + p, q + W98SB_FM_WAVE_MS);
        else
            wsprintfA(b, W98SB_FMT_ONE, path[0] == 'D' ? dl : q + p,
                      path[1] == 'D' ? dsm_lead_ms + W98SB_FM_DS_MS : q + W98SB_FM_WAVE_MS);
        if (cfg_over) lstrcatA(b, " (set on command line)");
        st_set(k, 3, W98SB_ST_BUFFERS, b);
        st_set(k, 4, W98SB_ST_LOG, log_path ? log_path : "");
        st_set(k, 5, W98SB_ST_PATH, path);
        wsprintfA(b, "preset %s; digital sound: %s; FM and the mix: %s", presets[cfg_preset - 1].name, ds_why, mix_why);
        st_set(k, 6, W98SB_ST_DETAIL, b);
        st_set(k, 7, W98SB_ST_TIMER, timer_text());
        b[0] = 0;
        if (makeup_over) wsprintfA(b, "Set on command line: %s%ld dB", makeup_db > 0 ? "+" : "", makeup_db);
        st_set(k, 8, W98SB_ST_BOOST, b);
    }
    RegCloseKey(k);
}

static LRESULT CALLBACK st_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == W98SB_STATUS_ASK) { st_ask = 1; return 0; }
    return DefWindowProcA(w, m, wp, lp);
}

/* The hidden window by which the page finds the helper. Its messages are
 * taken in every round of the loop, so a broadcast never waits for us. */
static void status_window(void)
{
    WNDCLASSA wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = st_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = W98SB_STATUS_CLASS;
    RegisterClassA(&wc);
    st_wnd = CreateWindowExA(0, W98SB_STATUS_CLASS, "W98SBH", WS_POPUP, 0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
}

/* /EXPORT: the status and the log as one text file on the desktop, for
 * the page's button "Export log" (a 16-bit DLL writes no long file names,
 * and nothing may keep Device Manager waiting, so the page starts this and
 * looks for the answer in the registry). A running helper is asked for a
 * fresh log first. The file is written anew each time; its first line has
 * the date. */
static void export_log(void)
{
    static const char *const row[5][2] = { { "Driver", W98SB_ST_DRIVER }, { "Digital sound", W98SB_ST_DIGITAL },
                                           { "FM music", W98SB_ST_FM }, { "Buffers", W98SB_ST_BUFFERS },
                                           { "In detail", W98SB_ST_DETAIL } };
    static char buf[4096], msg[W98SB_EXPORT_MAX];
    char desk[MAX_PATH], path[MAX_PATH + 32], logp[MAX_PATH], v[512], c[8];
    HANDLE e, f, in = INVALID_HANDLE_VALUE;
    SYSTEMTIME t;
    DWORD n, w;
    HKEY k;
    int i, running;
    reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_STATUS, W98SB_ST_LOG, logp, sizeof logp);
    e = OpenEventA(EVENT_MODIFY_STATE, FALSE, "W98SBH_SAVELOG");
    running = e != NULL;
    if (e) {
        if (logp[0]) { SetEvent(e); Sleep(700); }       /* the running helper writes its log now */
        CloseHandle(e);
    }
    reg_str(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders", "Desktop", desk,
            sizeof desk);
    if (!desk[0]) { GetWindowsDirectoryA(desk, sizeof desk - 16); lstrcatA(desk, "\\Desktop"); }
    wsprintfA(path, "%s\\" W98SB_EXPORT_NAME, desk);
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) wsprintfA(msg, "The log could not be written to %s.", path);
    else {
        GetLocalTime(&t);
        fput(f, "W98SB log, exported %04u-%02u-%02u %02u:%02u:%02u by W98SBH " W98SB_VERSION_STR "\r\n", t.wYear, t.wMonth,
             t.wDay, t.wHour, t.wMinute, t.wSecond);
        fput(f, "Helper: %s\r\n", running ? "Running" : "Not running (what follows is from its last run)");
        for (i = 0; i < 5; i++) {
            reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_STATUS, row[i][1], v, sizeof v);
            fput(f, "%s: %s\r\n", row[i][0], v);
        }
        reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, W98SB_REG_PRESET, v, sizeof v);
        reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, W98SB_REG_COMPAT, c, sizeof c);
        fput(f, "Settings: Preset=%s Compatible=%s", v, c);
        reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, W98SB_REG_TIMERFIX, v, sizeof v);
        fput(f, " TimerFix=%s", v);
        reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, W98SB_REG_WINFM, v, sizeof v);
        fput(f, " WinFM=%s", v);
        reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_KEY, W98SB_REG_BOOST, v, sizeof v);
        fput(f, " VolumeBoost=%s\r\n", v);
        reg_str(HKEY_LOCAL_MACHINE, W98SB_REG_RUN, W98SB_REG_RUN_NAME, v, sizeof v);
        fput(f, "Run value: %s\r\n", v);
        if (logp[0]) in = CreateFileA(logp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (in != INVALID_HANDLE_VALUE) {
            fput(f, "---- %s%s\r\n", logp, running ? ", written just now" : ", from the helper's last run");
            while (ReadFile(in, buf, sizeof buf, &n, NULL) && n) WriteFile(f, buf, n, &w, NULL);
            CloseHandle(in);
        } else fput(f, "---- no log file%s%s\r\n", logp[0] ? ": " : " (the helper's command line has no /LOG)", logp);
        CloseHandle(f);
        wsprintfA(msg, "The log is saved as %s.%s", path, in == INVALID_HANDLE_VALUE ?
                  "\n\nThe helper has written no log file, so it holds the status only." :
                  running ? "" : "\n\nThe helper is not running, so it holds the log of its last run.");
    }
    if (status_key(&k)) {
        RegSetValueExA(k, W98SB_ST_EXPORT, 0, REG_SZ, (const BYTE *)msg, (DWORD)lstrlenA(msg) + 1);
        RegCloseKey(k);
    }
}

void __stdcall start(void)
{
    static s16 buf[NBUF][BLOCK * 2];
    static char cmd[1024];
    WAVEFORMATEX wfx;
    HANDLE stop, dev, ev[2];
    MSG msg;
    DWORD r, nev;
    struct w98sb_info info;
    DWORD n;
    char *p = cmd, *a;
    const char *wav_path = NULL, *devname = "none";
    int i, queued, target = TARGET;
    u32 last, now, vq = 0, vq_t, wait = POLL_MS, last_act = 0;
    u64 work_t0;
    int fed = 0;                                /* blocks queued after the last round */
    s32 dry;                                    /* ms the card ran dry before this round, or -1 */

    lstrcpynA(cmd, GetCommandLineA(), sizeof cmd);
    arg_next(&p);
    cfg_load(&target);
    while ((a = arg_next(&p)) != NULL) {
        if (!lstrcmpiA(a, "/BLASTER")) {
            int r = sysini_file(1);
            ExitProcess(blaster_from_ini() < 0 || r < 0 ? 1 : 0);
        }
        else if (!lstrcmpiA(a, "/NOBLASTER")) {
            int r = sysini_file(0);
            ExitProcess(blaster_file(NULL) < 0 || r < 0 ? 1 : 0);
        }
        else if (!lstrcmpiA(a, "/ZERO")) {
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
        } else if (!lstrcmpiA(a, "/EXPORT")) {
            export_log();
            ExitProcess(0);
        } else if (!lstrcmpiA(a, "/RESTART")) {   /* the running instance ends (up to 5 s), this one takes over */
            for (i = 0; i < 100 && (stop = OpenEventA(EVENT_MODIFY_STATE, FALSE, "W98SBH_STOP")) != NULL; i++) {
                SetEvent(stop);
                CloseHandle(stop);
                Sleep(50);
            }
        } else if (!lstrcmpiA(a, "/SAVELOG")) {   /* the log is kept in memory and written on request only */
            HANDLE e = OpenEventA(EVENT_MODIFY_STATE, FALSE, "W98SBH_SAVELOG");
            if (e) { SetEvent(e); Sleep(500); }
            ExitProcess(e ? 0 : 1);
        } else if (!lstrcmpiA(a, "/WAV")) wav_path = arg_next(&p);
        else if (!lstrcmpiA(a, "/LOG")) log_path = arg_next(&p);
        else if (!lstrcmpiA(a, "/NODEV")) nodev = 1;
        else if (!lstrcmpiA(a, "/NODS")) { ds_allow = 0; ds_why = "/NODS"; }
        else if (!lstrcmpiA(a, "/DSSW")) ds_soft = 1;
        else if (!lstrcmpiA(a, "/FL")) {
            const char *q = arg_next(&p);
            u32 m = 0;
            while (q && *q >= '0' && *q <= '9') m = m * 10 + (u32)(*q++ - '0');
            dsm_lead_ms = m < 5 ? 5 : m > 200 ? 200 : m;
            cfg_over |= 8;
        }
        else if (!lstrcmpiA(a, "/DL")) {
            const char *q = arg_next(&p);
            u32 m = 0;
            while (q && *q >= '0' && *q <= '9') m = m * 10 + (u32)(*q++ - '0');
            ds_lead_ms = m < 1 ? 1 : m > 200 ? 200 : m;
        }
        else if (!lstrcmpiA(a, "/DLMAX")) {     /* 0, or no more than /DL: the lead stays as it is set */
            const char *q = arg_next(&p);
            u32 m = 0;
            while (q && *q >= '0' && *q <= '9') m = m * 10 + (u32)(*q++ - '0');
            ds_lead_max_ms = m > 200 ? 200 : m;
            cfg_over |= 16;
            cfg_over |= 4;
        }
        else if (!lstrcmpiA(a, "/Q")) {
            const char *q = arg_next(&p);
            target = 0;
            while (q && *q >= '0' && *q <= '9') target = target * 10 + (*q++ - '0');
            target = (target + 9) / 10;
            if (target < 2) target = 2;
            if (target > NBUF - 2) target = NBUF - 2;
            cfg_over |= 1;
        } else if (!lstrcmpiA(a, "/CP")) {
            const char *q = arg_next(&p);
            u32 m = 0;
            while (q && *q >= '0' && *q <= '9') m = m * 10 + (u32)(*q++ - '0');
            ds_pair_ms = m < 1 ? 1 : m > 1000 ? 1000 : m;
        } else if (!lstrcmpiA(a, "/P")) {
            const char *q = arg_next(&p);
            u32 m = 0;
            while (q && *q >= '0' && *q <= '9') m = m * 10 + (u32)(*q++ - '0');
            if (m < 5) m = 5;
            if (m > 300) m = 300;
            pcm_target = MS_FRAMES(m);
            cfg_over |= 2;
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
            makeup_over = 1;
        } else if (!lstrcmpiA(a, "/IDLE")) {
            const char *q = arg_next(&p);
            u32 m = 0;
            while (q && *q >= '0' && *q <= '9') m = m * 10 + (u32)(*q++ - '0');
            idle_ms = m;
        }
    }
    g_target = wq_base = wq_most = target;
    wq_pcm_base = pcm_target;
    stop = CreateEventA(NULL, TRUE, FALSE, "W98SBH_STOP");
    if (GetLastError() == ERROR_ALREADY_EXISTS) ExitProcess(2);     /* one instance */
    ev[0] = stop;
    ev[1] = CreateEventA(NULL, FALSE, FALSE, "W98SBH_SAVELOG");    /* auto-reset */
    nev = ev[1] ? 2 : 1;

    dev = CreateFileA(W98SB_DEVICE, 0, 0, NULL, 0, 0, NULL);
    memset(&info, 0, sizeof info);
    if (dev == INVALID_HANDLE_VALUE || !DeviceIoControl(dev, W98SB_IOCTL_INFO, NULL, 0, &info, sizeof info, &n, NULL) ||
        info.version != W98SB_VERSION || !info.shm) {
        const char *why = info.version && info.version != W98SB_VERSION ?
            "W98SB.VXD is of another version than W98SBH.EXE: install both from the same kit" : "no W98SB.VXD";
        save_log(why);
        status_write(info.version ? "Not loaded (W98SBH.EXE is of another version)" :
                     "Not loaded (disabled, or Windows not restarted)");
        ExitProcess(3);
    }
    g_dev = dev;
    if (nodev) { ds_allow = 0; ds_why = "/NODEV"; }
    shm = (struct w98sb_shm *)info.shm;
    shm_bytes = info.shm_bytes;
    if (shm->magic != W98SB_MAGIC) { shm = NULL; save_log("bad shared memory"); ExitProcess(3); }
    rd = shm->wr;
    vm_ends = shm->vm_ends;
    timer_switch();
    winfm_switch();
    blaster_check();
    status_window();
    status_write(NULL);

    makeup = 4096;                              /* 10^(dB/20), one dB = 36766/32768 */
    for (i = 0; i < (makeup_db < 0 ? -makeup_db : makeup_db); i++)
        makeup = makeup_db < 0 ? (s32)((s64)makeup * 32768 / 36766) : (s32)((s64)makeup * 36766 >> 15);
    gain[31] = 32768;
    for (i = 30; i > 0; i--) gain[i] = gain[i + 1] * 26029 >> 15;  /* - 2 dB */
    gain[0] = 0;
    OPL3_Reset(&chip, RATE);
    opl_takeover();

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
    if (!nodev && !idle_ms) midi_open();        /* /IDLE 0: open for good (the mix's device opens in the first round) */
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

    vq_t = last = timeGetTime();
    while ((r = WaitForMultipleObjects(nev, ev, FALSE, wait)) != WAIT_OBJECT_0) {
        u32 before = n_pcm_rec, before_opl = n_opl, before_midi = n_midi, gap;
        int active, feed, grow, late;
        u32 us_lost;
        if (r == WAIT_OBJECT_0 + 1) save_log(devname);   /* /SAVELOG: the log now, the sound plays on */
        work_t0 = tsc();
        now = timeGetTime();
        gap = now - last;
        last = now;
        shm->helper++;
        clock_right(now);
        dry = -1;
        if (hwo && fed) {                       /* everything queued has played: the card ran dry */
            for (i = 0; i < NBUF && (hdr[i].dwFlags & WHDR_DONE); i++) ;
            if (i == NBUF) dry = gap > (u32)fed * 10u ? (s32)(gap - (u32)fed * 10u) : 0;
            else if (gap > (u32)fed * 10u + DRY_MS) dry = (s32)(gap - (u32)fed * 10u);  /* not all marked as played yet */
        } else if (!hwo && vq && now - vq_t >= vq * 10u) {
            dry = (s32)(now - vq_t - vq * 10u);
        }
        fed = 0;
        ds_want = 0;
        consume(now);
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        if (st_ask) { st_ask = 0; status_write(NULL); }
        if (ds_on && shm->direct.state == W98SB_DS_WAIT) {
            /* the VxD has the buffer and takes no pair (each took this thread too long): the sound
               stays on the ring meanwhile. After five such pairs the buffer is taken back, and
               the next sound 5 s later tries again */
            if (now - ds_att_ms > 200 && shm->direct.pairs_slow - ds_slow0 >= 5)   /* one slow pair is a hold-off, not a rule */
                ds_off("the driver got no usable cursor pair from DirectSound", 0, 0);
        } else if (ds_want && ds_allow && (!ds_retry_set || (s32)(now - ds_retry) >= 0)) ds_attach(ds_want, now);
        if (ds_on) {
            ds_round(now);
            if (ds_act == now) last_pcm_ms = now;
        }
        if (ds_on && shm->direct.state == W98SB_DS_ON) dig_last = 1;
        else if (!ds_on && n_pcm_rec != before) dig_last = 2;
        if (ds && idle_ms && now - ds_act > idle_ms * 10) {  /* as midiOut: closed when long unused */
            ds_close();
            ds_why = "closed after a time without digital sound";
        }
        if (dry >= 0) lat_dry((u32)dry, (u32)target * BLOCK);  /* the queue is refilled below */
        wait = midi_pump(timeGetTime());
        if (wait > POLL_MS) wait = POLL_MS;
        if (n_pcm_rec != before) last_pcm_ms = now;
        /* open the devices while the DOS program uses the card, close them when it stops */
        active = n_pcm_rec != before || n_opl != before_opl || playing || opl_quiet < OPL_IDLE;
        if (active) last_act = now;
        feed = !idle_ms || now - last_act <= idle_ms;      /* past the idle time: let the queue run out */
        if (!nodev) {
            /* the mix's device: a DirectSound buffer where there is one, else waveOut
               (/DSSW: never waveOut, the driver of a software buffer has no room for it) */
            int closed = !hwo && !dsm_on;
            u32 t0 = timeGetTime();
            if ((active || !idle_ms) && !hwo && !dsm_on && !dsm_start(now) && !ds_soft) {
                wave_open(&wfx);
                if (!hwo && ds && !wave_other) {
                    /* Is DirectSound why? Close it and ask again. If waveOut opens now, the driver
                       cannot do both, and FM needs waveOut: no direct path on this PC. If not,
                       something else holds waveOut, and DirectSound comes back with the next sound. */
                    ds_close();
                    wave_open(&wfx);
                    if (hwo) { ds_allow = 0; ds_why = "waveOut does not open while DirectSound is open"; ds_hr = 0; }
                    else { wave_other = 1; n_wave_busy++; }
                }
                if (hwo) wave_other = 0;
            }
            if (closed && (hwo || dsm_on)) {
                t0 = timeGetTime() - t0;
                if (t0 > open_max) open_max = t0;
                if (!active) wq_rest = 1;       /* /IDLE 0: silence plays first, whose gaps nobody hears */
                if (t0 > OPEN_SLOW) {           /* what came meanwhile is late: go on with the newest */
                    consume(timeGetTime());
                    lat_now((u32)target * BLOCK);
                    last = timeGetTime();       /* and the next round is not a late one */
                }
            }
            if (hwo && !feed && wave_drained()) {
                wave_close();
                pcm_reset();                                /* a remainder below the target never plays */
            }
            if (dsm_on && !feed) {
                dsm_stop();
                pcm_reset();
            }
            if (idle_ms && hmo && !mq_n && n_midi == before_midi && now - last_midi_ms > idle_ms * 10) midi_close();
        }
        if (last_pcm_ms && now - last_pcm_ms < 200) {       /* while a stream runs: how regularly do we get to run? */
            if (gap > max_gap_ms) max_gap_ms = gap;
            gaps[gap <= 10 ? 0 : gap <= 20 ? 1 : gap <= 40 ? 2 : gap <= 80 ? 3 : gap <= 160 ? 4 : 5]++;
        }
        if (active) mix_last = dsm_on ? 1 : hwo ? 2 : mix_last;
        if (hwo && !feed) wq_blocks = 0;        /* the queue runs out on purpose */
        if (vm_ends != shm->vm_ends) {          /* the game's DOS box closed: the next game may do with a shorter queue */
            vm_ends = shm->vm_ends;
            wq_rest = 1;
            if (target > wq_base) {
                g_target = target = wq_base;
                pcm_target = wq_pcm_base;
                wq_back_n++;
            }
        } else if (wq_rest && (n_pcm_rec != before || n_opl != before_opl)) {
            wq_rest = 0;                        /* the next game plays: measure anew */
            wq_blocks = 0;
        }
        if (dsm_on) {
            vq = 0;
            dsm_round(now);
        } else if (hwo && feed) {
            queued = 0;
            for (i = 0; i < NBUF; i++) if (!(hdr[i].dwFlags & WHDR_DONE)) queued++;
            {   /* the card's time against the CPU's clock, or against Windows' where the CPU has none to rely on */
                int by_tsc = shm_bytes >= sizeof *shm && shm->clk.khz;
                u64 t = by_tsc ? tsc() : timeGetTime();
                u32 us;
                if (!wq_blocks) { wq_t0 = t; waveq_start(&wq, 0); }
                us = by_tsc ? (u32)((t - wq_t0) * 1000u / shm->clk.khz) : ((u32)t - (u32)wq_t0) * 1000u;
                late = gap >= (u32)target * 10u;        /* a gap then is the helper's, not the queue's */
                /* after a game only silence plays until the device closes, and its gaps call for nothing */
                us_lost = grow = 0;
                if (!wq_rest) us_lost = waveq_see(&wq, us, (s32)(us - (wq_blocks - (u32)queued) * 10000u), wq_blocks && late, &grow);
                if (us_lost) {
                    wq_n++;
                    wq_ms += (us_lost + 500u) / 1000u;
                    if (wq.held) wq_held_n++;
                }
                if (grow && !(cfg_over & 1) && target < TARGET_MAX) {
                    wq_grown++;
                    target += WQ_STEP;
                    if (target > TARGET_MAX) target = TARGET_MAX;
                    g_target = target;
                    if (target > wq_most) wq_most = target;
                    if (!(cfg_over & 2)) {      /* a driver that takes sound in lots needs more of it waiting, too */
                        pcm_target += MS_FRAMES(WQ_STEP * 10 / 2);
                        if (fifo_n < pcm_target + (u32)(target - queued) * BLOCK) {
                            playing = 0;        /* the longer queue is not filled from what waits */
                            pcm_hold = WQ_STEP;
                        }
                    }
                }
            }
            for (i = 0; i < NBUF && queued < target; i++) {
                if (!(hdr[i].dwFlags & WHDR_DONE)) continue;
                render(buf[i], BLOCK);
                hdr[i].dwFlags &= ~WHDR_DONE;
                waveOutWrite(hwo, &hdr[i], sizeof hdr[i]);
                queued++;
                wq_blocks++;
            }
            fed = queued;
        } else {                                /* no device: the clock plays the queue as a card would */
            if (now - vq_t >= vq * 10u) { vq = 0; vq_t = now; }     /* ran dry: that time is lost */
            else { u32 b = (now - vq_t) / 10u; vq -= b; vq_t += b * 10u; }
            if (nodev || feed) {                /* idle with the device closed: nothing to mix */
                while (vq < (u32)target) { render(buf[0], BLOCK); vq++; }
            }
        }
        /* what this round took of the PC's time, which is the DOS program's while it plays */
        if (last_pcm_ms && now - last_pcm_ms < 200 && shm_bytes >= sizeof *shm && shm->clk.khz) {
            static const u16 lim[7] = { 100, 200, 500, 1000, 2000, 5000, 10000 };
            u32 us = (u32)((tsc() - work_t0) * 1000u / shm->clk.khz), k;
            for (k = 0; k < 7 && us > lim[k]; k++) ;
            work[k]++;
            if (us > work_max) work_max = us;
        }
    }
    wave_close();
    midi_close();
    timeEndPeriod(1);
    if (wavf != INVALID_HANDLE_VALUE) { wav_header(); CloseHandle(wavf); }
    save_log(devname);
    status_write(NULL);
    ds_close();
    ExitProcess(0);
}
