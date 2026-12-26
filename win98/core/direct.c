/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * direct.c - the direct path (docs/design.md section 11, "The direct path").
 *
 * The buffer plays in a loop on the sound card's clock. Three frame
 * counters that only grow say where things are in it (position = counter
 * modulo the buffer's length):
 *
 *   est   the play cursor, moved on with the PC's timer at the buffer's
 *         rate and pulled towards each cursor pair the helper reports,
 *   wpos  the end of the sound written,
 *   clr   silence is written up to here, behind the play cursor.
 *
 * The transfer's sound arrives at the PC timer's pace, so wpos - est stays
 * what it was when the stream started: the write cursor's distance plus the
 * lead. A poll that comes late brings its sound late: the frames whose
 * place the play cursor has passed are left out, the rest lands where it
 * belongs, and the delay stays. Everything behind the play cursor is
 * silence, so sound that never came is a gap, not the sound of a loop ago.
 * The card's clock and the PC's differ a little: the lead then grows or
 * shrinks, and single frames are left out or repeated to hold it.
 *
 * Only put() and silence() write the buffer, at offsets taken modulo its
 * length.
 *
 * C99 subset for GCC and Open Watcom, single instance, not reentrant (as
 * sbcore.c).
 */
#include "direct.h"

#define HZ          W98SB_TICK_HZ
#define MS_TICKS(ms) ((u32)(((u64)(ms) * HZ) / 1000u))
#define KNEE        24576           /* the soft limiter starts here, as in the helper's mix */
#define FAR_PAIRS   5u              /* so many pairs in a row more than 20 ms off: the cursor is there */

static struct w98sb_direct *st;
static const u8 *mix;
static s32 voltab[32];              /* SB16 volume steps of 2 dB, 15-bit fixed point */

static struct {
    u8 *base;
    u32 frames, mask, rate, gain;
    u32 lead, back, tol;            /* frames */
    u32 lead_min, lead_max;         /* the automatic lead's range: where it started, how far it may grow */
    u32 t_win, t_calm;              /* the window in which short pieces are counted began; the last one or step down */
    u32 win_gaps, win_late;         /* short pieces in the window, and the most frames one of them lacked */
    u32 t_need;                     /* the poll whose piece was last judged */
    u32 t_swin, win_short, short_late;  /* pieces that began behind the write cursor: the window, how many, the worst */
    s32 need_max;                   /* the longest lead a piece has needed since the last look at a step down */
    u32 t_jwin, win_jumps;          /* the same for pieces much longer than the lead */
    u32 est, wpos, clr, dist;
    u32 t_est, rem;                 /* advance(): when est was right, and the fraction of a frame */
    u32 t_pair, t_tick, t_write, t_adj, t_gap;
    u32 gap_cur, n_far, pairs;
    s32 adj;                        /* the next chunk repeats (1) or leaves out (-1) a frame */
    u8  run;                        /* a stream is placed: its sound continues at wpos */
    u8  dirty;                      /* sound is in the buffer that silence has not covered yet */
    u8  ticked;                     /* the stream already ran at the time-out before */
} d;
static u32 why_last;                /* why the buffer was last given up (ours: the shared copy is the helper's to read) */
/* what the automatic lead had reached when the buffer was given up, for the next one (in ticks: the rate may differ) */
static u32 keep_lead, keep_time;
static u8 keep_valid;

void dsd_init(struct w98sb_direct *stats, const u8 *mixer)
{
    u32 i;
    st = stats;
    mix = mixer;
    voltab[31] = 32768;
    for (i = 30; i > 0; i--) voltab[i] = voltab[i + 1] * 26029 >> 15;   /* - 2 dB */
    voltab[0] = 0;
    d.base = 0;
    keep_valid = 0;
}

int dsd_attached(void) { return d.base != 0; }

static void silence(u32 pos, u32 n)
{
    u32 o = pos & d.mask;
    if (!d.base || n > d.frames) return;
    for (; n; n--) {
        *(u32 *)(d.base + o * 4u) = 0;
        o = (o + 1) & d.mask;
    }
}

/* above KNEE the level bends towards full scale instead of clipping */
static s32 soft(s32 x)
{
    const u32 r = 32767 - KNEE;
    u32 t;
    if (x > KNEE) { t = (u32)(x - KNEE); st->limited++; x = KNEE + (s32)(r * t / (t + r)); }
    else if (x < -KNEE) { t = (u32)(-x - KNEE); st->limited++; x = -KNEE - (s32)(r * t / (t + r)); }
    return x;
}

/* One frame of the DOS program's sound at frame counter pos: converted to
 * 16-bit signed stereo, scaled by the SB16 mixer's voice and master volume
 * (vl, vr) and the make-up gain, limited. */
static void put(u32 pos, const u8 *q, u8 flags, s32 vl, s32 vr)
{
    s32 l, r;
    s16 *p;
    if (!d.base) return;
    if (flags & W98SB_PCM_16BIT) {
        l = (s16)(q[0] | (q[1] << 8));
        r = (flags & W98SB_PCM_STEREO) ? (s16)(q[2] | (q[3] << 8)) : l;
        if (!(flags & W98SB_PCM_SIGNED)) { l = (s16)(l ^ 0x8000); r = (s16)(r ^ 0x8000); }
    } else {
        u8 a = q[0], b = (flags & W98SB_PCM_STEREO) ? q[1] : q[0];
        if (flags & W98SB_PCM_SIGNED) { a ^= 0x80; b ^= 0x80; }
        l = ((s32)a - 128) * 256;
        r = ((s32)b - 128) * 256;
    }
    l = soft(((l * vl) >> 15) * (s32)d.gain >> 12);     /* 32768 * a gain of 24 dB still fits */
    r = soft(((r * vr) >> 15) * (s32)d.gain >> 12);
    p = (s16 *)(d.base + (pos & d.mask) * 4u);
    p[0] = (s16)l;
    p[1] = (s16)r;
}

/* moves the extrapolated play cursor to the time now, in pieces 32 bits can hold */
static void advance(u32 now)
{
    u32 dt = now - d.t_est;
    if ((s32)dt <= 0) return;           /* a pair's time may lie before the last poll */
    d.t_est = now;
    while (dt) {
        u32 x = dt > 20000u ? 20000u : dt, y = x * d.rate + d.rem;     /* 20000 * 100000 + HZ < 2^32 */
        d.est += y / HZ;
        d.rem = y % HZ;
        dt -= x;
    }
}

/* silence over what has been played, but not over sound that still waits */
static void clean(void)
{
    u32 hi = d.est - d.back, n, wait, room;
    if ((s32)(hi - d.clr) <= 0) return;
    if (!d.dirty) { d.clr = hi; return; }
    n = hi - d.clr;
    wait = (s32)(d.wpos - hi) > 0 ? d.wpos - hi : 0;
    room = wait < d.frames ? d.frames - wait : 0;
    if (n > room) { d.clr = hi - room; n = room; }
    silence(d.clr, n);
    d.clr = hi;
    if ((s32)(d.clr - d.wpos) >= 0) d.dirty = 0;
}

static void set_lead(u32 frames)
{
    d.lead = frames;
    d.tol = d.lead / 4u;
    st->lead = d.lead;
    if (d.lead > st->lead_top) st->lead_top = d.lead;
}

/* A gap has just ended: late frames came after the play cursor had passed.
 * A late poll now and then is a hiccup, and every game has them. Only
 * DSD_AUTO_GAPS of them within DSD_AUTO_WINDOW_MS say that this program's
 * sound comes in pieces longer than the lead: the lead grows by what the
 * worst of them lacked and a margin, to the limit when that is less. The
 * sound moves that much further ahead at once, which lengthens this gap and
 * makes no other break. */
static void lead_grow(u32 late, u32 now)
{
    u32 want;
    d.t_calm = now;
    if (!d.win_gaps || now - d.t_win >= MS_TICKS(DSD_AUTO_WINDOW_MS)) { d.t_win = now; d.win_gaps = 0; d.win_late = 0; }
    d.win_gaps++;
    if (late > d.win_late) d.win_late = late;
    if (d.win_gaps < DSD_AUTO_GAPS || d.lead >= d.lead_max) return;
    want = d.lead + d.win_late + DSD_AUTO_MARGIN_MS * d.rate / 1000u;
    if (want > d.lead_max) want = d.lead_max;
    d.wpos += want - d.lead;
    set_lead(want);
    d.win_gaps = 0;
    st->lead_ups++;
}

/* A poll's piece of sound begins where the last one ended. def frames of it
 * lie behind the write cursor (negative: so many beyond it). Between the
 * cursors a card plays what is written only more or less: no gap is counted
 * there, and it crackles. So the lead should be what the pieces need, which
 * is the time between two polls: the program's own timer period, or the
 * time it keeps interrupts off in every frame (docs/design.md section 14).
 * A piece that begins up to half the cursors' distance behind the write
 * cursor is let pass: Doom and Duke Nukem 3D do that all the time on a real
 * PC (their own timers make pieces of 5 to 10 ms) and sound clean. Deeper
 * is short, and one short piece is a hiccup. DSD_AUTO_GAPS of them within
 * DSD_AUTO_SHORT_MS make the lead grow by what the worst of them lacked and
 * a margin, so that the pieces begin beyond the write cursor: one short
 * silence, and no other break. A piece that no lead
 * within the limit would cover is a hole, not this program's pace, and is
 * left to lead_grow. */
static void lead_need(s32 def, u32 now)
{
    s32 need = (s32)d.lead + def;
    u32 want;
    if (need > (s32)d.lead_max) return;
    if (need > d.need_max) d.need_max = need;
    if (def <= (s32)(d.dist / 2u)) return;
    d.t_calm = now;
    if (!d.win_short || now - d.t_swin >= MS_TICKS(DSD_AUTO_SHORT_MS)) { d.t_swin = now; d.win_short = 0; d.short_late = 0; }
    d.win_short++;
    if ((u32)def > d.short_late) d.short_late = (u32)def;
    if (d.win_short < DSD_AUTO_GAPS || d.lead >= d.lead_max) return;
    want = d.lead + d.short_late + DSD_AUTO_MARGIN_MS * d.rate / 1000u;
    if (want > d.lead_max) want = d.lead_max;
    d.wpos += want - d.lead;
    set_lead(want);
    d.win_short = 0;
    st->lead_ups++;
}

/* DSD_AUTO_CALM_MS without a gap or a short piece, and the pieces of that time would
 * still fit with a margin: a step down. The drift correction then takes
 * the surplus out frame by frame (dsd_tick). So the lead stays where a
 * program's pace needs it and does not go looking for the edge again. */
static void lead_calm(u32 now)
{
    u32 step = DSD_AUTO_STEP_MS * d.rate / 1000u;
    s32 need;
    if (d.lead <= d.lead_min || now - d.t_calm < MS_TICKS(DSD_AUTO_CALM_MS)) return;
    d.t_calm = now;
    need = d.need_max;
    d.need_max = 0;
    if (need + (s32)(DSD_AUTO_MARGIN_MS * d.rate / 1000u) + (s32)step > (s32)d.lead) return;
    set_lead(d.lead - d.lead_min > step ? d.lead - step : d.lead_min);
    st->lead_downs++;
}

void dsd_forget(void) { keep_valid = 0; }

void dsd_lead_max(u32 max_ms, u32 now)
{
    u32 m, steps, l, dec;
    if (!d.base) return;
    if (max_ms > 200u) max_ms = 200u;
    m = max_ms * d.rate / 1000u;
    d.lead_max = m > d.lead_min ? m : d.lead_min;
    st->lead_limit = d.lead_max;
    if (!keep_valid) return;
    steps = (now - keep_time) / MS_TICKS(DSD_AUTO_CALM_MS);
    l = (u32)((u64)keep_lead * d.rate / HZ);
    dec = steps * (DSD_AUTO_STEP_MS * d.rate / 1000u);
    l = l > dec ? l - dec : 0;
    if (l > d.lead_max) l = d.lead_max;
    if (l > d.lead_min) { set_lead(l); d.t_calm = now; }
}

u32 dsd_attach(u8 *base, u32 frames, u32 rate, u32 lead_ms, u32 gain, u32 now)
{
    u32 i;
    if (frames < DSD_MIN_FRAMES || frames > DSD_MAX_FRAMES || (frames & (frames - 1)) || rate < 4000 || rate > 100000 ||
        lead_ms < 1 || lead_ms > 200 || frames < rate / 4 || gain > 65536 || !st)
        return W98SB_DS_ERR_FORMAT;
    for (i = 0; i < sizeof d; i++) ((u8 *)&d)[i] = 0;
    d.base = base;
    d.frames = frames; d.mask = frames - 1; d.rate = rate; d.gain = gain;
    d.lead = d.lead_min = d.lead_max = lead_ms * rate / 1000u;
    d.back = DSD_BACK_MS * rate / 1000u;
    d.tol = d.lead / 4u;
    d.t_calm = now;
    st->lead_top = st->lead_limit = d.lead;
    silence(0, frames);                     /* the helper's magic words too */
    d.est = d.wpos = d.clr = 4u * frames;
    d.t_est = d.t_pair = d.t_tick = d.t_adj = now;
    st->rate = rate; st->lead = d.lead; st->dist = 0;
    st->attaches++;
    st->state = W98SB_DS_WAIT;
    return W98SB_DS_OK;
}

void dsd_detach(u32 why, int wipe)
{
    if (!d.base) return;
    if (wipe) silence(0, d.frames);
    if (d.lead_max > d.lead_min) {      /* the automatic lead: the next buffer goes on from here */
        keep_lead = (u32)((u64)d.lead * HZ / d.rate);
        keep_time = d.t_calm;
        keep_valid = 1;
    }
    d.base = 0;
    why_last = why;
    st->state = W98SB_DS_OFF;
    st->why = why;
}

u32 dsd_why(void) { return why_last; }

void dsd_pair(u32 t0, u32 play, u32 write, u32 now)
{
    u32 took = now - t0, pf, dist, a;
    s32 e;
    if (!d.base) return;
    if (took > MS_TICKS(DSD_PAIR_SLOW_MS)) { st->pairs_slow++; return; }
    if (play >= d.frames * 4u || write >= d.frames * 4u) return;
    if (d.pairs && now - d.t_pair > st->pair_gap_max) st->pair_gap_max = now - d.t_pair;
    d.t_pair = now;
    advance(now - took / 2u);
    pf = play / 4u;
    dist = (write / 4u - pf) & d.mask;
    if (dist > d.frames / 4u) dist = d.frames / 4u;
    d.dist = dist;
    st->dist = dist;
    e = (s32)pf - (s32)(d.est & d.mask);    /* the nearest way round the ring */
    if (e > (s32)(d.frames / 2u)) e -= (s32)d.frames;
    if (e < -(s32)(d.frames / 2u)) e += (s32)d.frames;
    a = (u32)(e < 0 ? -e : e);
    if (!d.pairs) {                         /* the first one: here the cursor is */
        d.est += (u32)e;
        d.clr = d.est - d.back;
        d.run = 0;
        st->state = W98SB_DS_ON;
    } else {
        st->err_sum += a;
        if (a > d.rate / 200u) st->err_big++;
        /* A cursor that is suddenly far away is not believed at once (a
         * driver that reports its position in leaps): only FAR_PAIRS of
         * them in a row move the cursor there. A near one pulls it a
         * quarter of the way, which also follows the card's clock. */
        if (a > d.rate / 50u) {
            if (++d.n_far >= FAR_PAIRS) {
                /* nothing in the buffer is where the counters say: all of it becomes silence */
                st->err_far++;
                d.est += (u32)e;
                d.n_far = 0;
                silence(0, d.frames);
                d.clr = d.est - d.back;
                d.run = 0;
                d.dirty = 0;
            }
        } else {
            d.est += (u32)(e / 4);
            d.n_far = 0;
        }
    }
    d.pairs++;
    st->pairs++;
}

int dsd_pcm(u8 flags, u32 rate, u32 now, const u8 *data, u32 n)
{
    u32 bpf = (u32)((flags & W98SB_PCM_16BIT) ? 2 : 1) * ((flags & W98SB_PCM_STEREO) ? 2 : 1), nf = n / bpf, i, k;
    s32 vl, vr, x;
    if (!d.base) return 0;
    if (now - d.t_pair > MS_TICKS(DSD_STALE_MS)) { dsd_detach(W98SB_DS_WHY_STALE, 0); return 0; }
    if (!d.pairs) return 0;
    if (rate != d.rate) { st->ring_chunks++; return 0; }
    advance(now);
    clean();
    st->frames += nf;
    if (!d.run) {
        /* A stream starts. This chunk is the sound up to now, so its end
         * belongs lead frames beyond the write cursor; a first chunk longer
         * than the lead starts at the write cursor instead of being cut. */
        d.wpos = d.est + d.dist + d.lead - (nf < d.lead ? nf : d.lead);
        /* with the automatic lead such a long piece gets a margin: the next ones will be as long (dsd_tick) */
        if (nf >= d.lead && d.lead_max > d.lead) d.wpos += DSD_AUTO_MARGIN_MS * d.rate / 1000u;
        d.run = 1;
        d.adj = 0;
        d.t_need = now;                     /* placed by the cursor: nothing to judge */
        st->starts++;
    }
    if (d.t_need != now) { d.t_need = now; lead_need((s32)(d.est + d.dist - d.wpos), now); }
    x = (s32)(d.est - d.wpos);              /* the play cursor has passed its place: that sound is lost */
    if (x > 0) {
        k = (u32)x < nf ? (u32)x : nf;
        if (d.t_gap != now || !d.gap_cur) { st->gaps++; d.gap_cur = 0; d.t_gap = now; }
        d.gap_cur += k;
        if (d.gap_cur > st->gap_max) st->gap_max = d.gap_cur;
        st->lost += k;
        d.wpos += k; data += k * bpf; nf -= k;
        if (nf) lead_grow(d.gap_cur, now);  /* the rest of the chunk is in time: the gap is over */
    }
    x = (s32)(d.est + d.dist - d.wpos);
    if (x > 0) st->unsafe += (u32)x < nf ? (u32)x : nf;
    x = (s32)(d.frames - 8u) - (s32)(d.wpos - d.clr);   /* never into what silence has not covered */
    if (x < 0) x = 0;
    k = nf > (u32)x ? nf - (u32)x : 0;
    nf -= k;
    st->lost += k;
    vl = (voltab[mix[0x32] >> 3] * voltab[mix[0x30] >> 3]) >> 15;
    vr = (voltab[mix[0x33] >> 3] * voltab[mix[0x31] >> 3]) >> 15;
    /* the drift: one frame twice, or one left out (also when it is the whole chunk: a program
       that reads the card's ports faster than the sample rate gets chunks of one frame) */
    if (nf && d.adj > 0) { put(d.wpos, data, flags, vl, vr); d.wpos++; d.adj = 0; st->dups++; }
    else if (nf && d.adj < 0) { data += bpf; nf--; d.adj = 0; st->drops++; }
    for (i = 0; i < nf; i++) put(d.wpos + i, data + i * bpf, flags, vl, vr);
    d.wpos += nf + k;
    if (nf) d.dirty = 1;
    d.t_write = now;
    return 1;
}

static u32 tick_bucket(u32 t)
{
    return t <= 1790u ? 0 : t <= 2386u ? 1 : t <= 3580u ? 2 : t <= 5966u ? 3 : t <= 11932u ? 4 : t <= 23864u ? 5 :
           t <= 59659u ? 6 : 7;
}

void dsd_tick(u32 now)
{
    s32 ahead, dev;
    u32 dt;
    if (!d.base) return;
    /* Only between two time-outs of a running stream: the time-out rests while nothing plays,
       and the first one of the next stream would count the whole pause. */
    dt = now - d.t_tick;
    d.t_tick = now;
    if (d.ticked && d.run) {
        st->tick_hist[tick_bucket(dt)]++;
        if (dt > st->tick_max) st->tick_max = dt;
    }
    d.ticked = d.run;
    if (now - d.t_pair > MS_TICKS(DSD_STALE_MS)) { dsd_detach(W98SB_DS_WHY_STALE, 0); return; }
    if (!d.pairs) return;
    advance(now);
    clean();
    lead_calm(now);
    if (!d.run) return;
    ahead = (s32)(d.wpos - d.est - d.dist);
    if (d.t_write != now) {                 /* no sound in this poll: paused, stalled or over */
        if (ahead + (s32)d.dist <= 0) d.run = d.ticked = 0;     /* played out: the next sound starts anew */
        return;
    }
    /* The poll just brought the sound up to now: ahead is the lead, free of
     * the time-out's own lateness. */
    if (!st->ahead_n || ahead < st->ahead_min) st->ahead_min = ahead;
    if (!st->ahead_n || ahead > st->ahead_max) st->ahead_max = ahead;
    if (st->ahead_n >= 0x100000u) { st->ahead_n >>= 1; st->ahead_sum >>= 1; }   /* the average stays, no overflow */
    st->ahead_sum += (u32)(ahead > 0 ? ahead : 0);
    st->ahead_n++;
    dev = ahead - (s32)d.lead;
    if (dev > (s32)(DSD_JUMP_MS * d.rate / 1000u) && (u32)ahead <= d.lead_max && d.lead_max > d.lead_min) {
        if (!d.win_jumps || now - d.t_jwin >= MS_TICKS(DSD_AUTO_WINDOW_MS)) { d.t_jwin = now; d.win_jumps = 0; }
        d.win_jumps++;
    }
    if (dev > (s32)(DSD_JUMP_MS * d.rate / 1000u) && (u32)ahead <= d.lead_max && d.win_jumps >= DSD_AUTO_JUMPS) {
        /* The automatic lead: sound that comes in pieces much longer than the lead (the stream's first
           piece lies from the write cursor on) keeps the lead its pieces give it, once DSD_AUTO_JUMPS
           of them have come within the window. Started anew for good, every piece would be a first
           one, laid down by the cursor of its moment, with seams between. */
        set_lead((u32)ahead);
        d.t_calm = now;
        d.win_jumps = 0;
        st->lead_ups++;
    } else if (dev < -(s32)(d.lead / 2u) || dev > (s32)(DSD_JUMP_MS * d.rate / 1000u)) {
        d.run = d.ticked = 0;               /* sound was missing (a stalled DMA channel), or the cursor leapt */
        st->resyncs++;
    } else if (now - d.t_adj >= MS_TICKS(DSD_ADJ_MS)) {
        if (dev > (s32)d.tol) { d.adj = -1; d.t_adj = now; }
        else if (dev < -(s32)d.tol) { d.adj = 1; d.t_adj = now; }
    }
}
