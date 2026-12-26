/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * dsmix.h - the helper's own mix (FM, and digital sound that came through
 * the ring) in a looping DirectSound buffer instead of waveOut's queue
 * (docs/design.md section 12, "FM without the queue"). Pure functions, so
 * that win98/tests/test_dsmix.c checks them on the host.
 *
 * Every round the helper asks where the buffer's cursors are and gets a
 * plan: how much to render and where, and where to write silence. Three
 * frame counters that only grow (position = counter modulo the buffer's
 * length, a power of two):
 *
 *   play  the play cursor,
 *   w     the end of the mix rendered,
 *   clr   silence is written up to here, behind the play cursor.
 *
 * The mix is kept lead frames beyond the write cursor. A round that comes
 * late finds the play cursor beyond w: those frames are a gap (the caller
 * moves its sources on by as much), and because everything outside
 * [play - back, w) is silence, the card played silence there and not the
 * sound of a loop ago.
 */
#ifndef DSMIX_H
#define DSMIX_H

struct dsmix {
    u32 frames, lead, back;
    u32 play, w, clr;
    u32 last;               /* the play cursor's position at the last round */
    int run;
};

struct dsmix_plan {
    int wipe;               /* first: clear the whole buffer (a start, or the cursor went right round) */
    u32 skip;               /* frames the play cursor passed without sound: a gap */
    u32 unsafe;             /* of n, frames between the play and the write cursor */
    u32 at, n;              /* render n frames at this position (it may wrap) */
    u32 clr_at, clr_n;      /* then write silence here */
    u32 short_by;           /* frames the mix stays behind lead after this round (n was cut) */
};

static void dsmix_init(struct dsmix *m, u32 frames, u32 lead, u32 back)
{
    m->frames = frames; m->lead = lead; m->back = back;
    m->play = m->w = m->clr = m->last = 0;
    m->run = 0;
}

/* pp, wp: the play and the write cursor in frames. restart: the last round
 * is so long ago that the play cursor may have gone round the buffer. */
static void dsmix_round(struct dsmix *m, u32 pp, u32 wp, int restart, struct dsmix_plan *p)
{
    u32 mask = m->frames - 1, dist = (wp - pp) & mask, wr, target, hi, wait, room;
    if (dist > m->frames / 4) dist = m->frames / 4;
    p->wipe = 0; p->skip = 0;
    if (!m->run || restart) {
        p->wipe = 1;
        if (m->run) p->skip = m->frames;        /* how much is not known: at least this */
        m->play = (m->play & ~mask) + 4 * m->frames + pp;
        m->w = m->play + dist;                  /* nothing can be heard before the write cursor anyway */
        m->clr = m->play - m->back;
        m->run = 1;
    } else {
        m->play += (pp - m->last) & mask;
        if ((s32)(m->play - m->w) > 0) { p->skip = m->play - m->w; m->w = m->play; }
    }
    m->last = pp;
    wr = m->play + dist;
    target = wr + m->lead;
    p->n = (s32)(target - m->w) > 0 ? target - m->w : 0;
    if (p->n > m->frames / 2) p->n = m->frames / 2;
    p->unsafe = (s32)(wr - m->w) > 0 ? wr - m->w : 0;
    if (p->unsafe > p->n) p->unsafe = p->n;
    p->at = m->w & mask;
    m->w += p->n;
    p->short_by = (s32)(target - m->w) > 0 ? target - m->w : 0;
    /* silence over what has been played, never over what still waits */
    hi = m->play - m->back;
    p->clr_at = m->clr & mask;
    p->clr_n = 0;
    if ((s32)(hi - m->clr) > 0) {
        p->clr_n = hi - m->clr;
        wait = m->w - hi;
        room = wait < m->frames ? m->frames - wait : 0;
        if (p->clr_n > room) { p->clr_at = (hi - room) & mask; p->clr_n = room; }
        m->clr = hi;
    }
}

/* The render cursor against the VxD's clock, once per round: diff is the
 * clock minus the cursor at the mix's end, in ticks. A small difference is
 * the two clocks' drift and the cursors' noise: a quarter of it is taken.
 * A large one (beyond limit) is taken whole: the cursor is somewhere else. */
static s32 dsmix_tie(s32 diff, s32 limit)
{
    if (diff > limit || diff < -limit) return diff;
    return diff / 4;
}

#endif
