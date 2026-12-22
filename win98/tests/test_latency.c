/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * test_latency.c - the helper's delay control (win98/helper/latency.h) on
 * the host: the decision per window, and a model of the PCM path through
 * a time the helper did not get to run. `make test`.
 */
#include <stdio.h>
#include "w98sb.h"
#include "latency.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

#define RATE   44100
#define BLOCK  441                          /* 10 ms */
#define FR(ms) ((s32)(ms) * RATE / 1000)

/* the helper's PCM path in 10 ms steps: the DOS program delivers one block
   of frames per step, the card plays one, the helper keeps q blocks queued;
   it renders a block when one has been played and samples the FIFO's level
   after it, as w98sbh.c render() does */
struct model {
    s32 fifo, target, q, queued, frames, drain, jumps;
    struct lat_win w;
};

static void m_render(struct model *m)
{
    s32 take = BLOCK, x;
    if (m->drain) {
        take = BLOCK + BLOCK * LAT_DRAIN_PPM / 1000000;
        if (m->fifo - take <= m->target) { take = m->fifo > m->target ? m->fifo - m->target : 0; m->drain = 0; }
        if (take < BLOCK) take = BLOCK;
    }
    if (take > m->fifo) take = m->fifo;
    m->fifo -= take;
    m->queued++;
    lat_see_min(&m->w, m->fifo);
    m->frames += BLOCK;
    if (m->frames >= FR(LAT_WIN_MS)) {
        m->frames -= FR(LAT_WIN_MS);
        switch (lat_decide(&m->w, m->target, FR(LAT_HYST_MS), FR(LAT_JUMP_MS), FR(5), &x)) {
        case LAT_JUMP: m->fifo -= x; m->jumps++; m->drain = 0; break;
        case LAT_DRAIN: m->drain = 1; break;
        default: m->drain = 0; break;
        }
    }
}

/* steps of 10 ms; stall: the helper does not run for that many steps */
static void m_run(struct model *m, int steps, int stall)
{
    int i;
    for (i = 0; i < steps; i++) {
        m->fifo += BLOCK;                   /* the DOS program goes on */
        if (m->queued) m->queued--;         /* the card plays, or runs dry */
        if (i < stall) continue;
        while (m->queued < m->q) m_render(m);
    }
}

int main(void)
{
    struct lat_win w = { 0, 0 };
    struct model m;
    s32 x;

    /* a window keeps its smallest or largest value, and starts anew after a decision */
    lat_see_min(&w, 50); lat_see_min(&w, 30); lat_see_min(&w, 40);
    CHECK(w.have && w.v == 30);
    CHECK(lat_decide(&w, 30, 10, 70, 5, &x) == LAT_KEEP && x == 0 && !w.have);
    lat_see_min(&w, 25); lat_see_min(&w, 10);
    CHECK(w.v == 10);
    CHECK(lat_decide(&w, 30, 10, 70, 5, &x) == LAT_KEEP);   /* below the target: nothing */
    /* within the hysteresis: kept; beyond: drained by at most per_win; far beyond: all at once */
    lat_see_min(&w, 40);
    CHECK(lat_decide(&w, 30, 10, 70, 5, &x) == LAT_KEEP);
    lat_see_min(&w, 43);
    CHECK(lat_decide(&w, 30, 10, 70, 5, &x) == LAT_DRAIN && x == 5);
    lat_see_min(&w, 100);
    CHECK(lat_decide(&w, 30, 10, 70, 5, &x) == LAT_DRAIN && x == 5);
    lat_see_min(&w, 101);
    CHECK(lat_decide(&w, 30, 10, 70, 5, &x) == LAT_JUMP && x == 71);
    CHECK(lat_decide(&w, 30, 10, 70, 5, &x) == LAT_KEEP);   /* nothing seen: nothing to do */

    /* steady: the level stays at the target, no correction */
    m = (struct model){ FR(30), FR(30), 6, 6, 0, 0, 0, { 0, 0 } };
    m_run(&m, 500, 0);
    CHECK(m.fifo == FR(30) && !m.jumps && !m.drain);

    /* the helper stalls 110 ms with 60 ms queued: 60 ms more delay, drained 2 % faster */
    m_run(&m, 12, 11);
    CHECK(m.fifo == FR(90));
    m_run(&m, 400, 0);                      /* 4 s */
    CHECK(m.fifo <= FR(30 + LAT_HYST_MS) && !m.jumps);

    /* a stall of 300 ms: 250 ms behind, skipped within two windows (the one
       the stall falls into still holds the level from before) */
    m_run(&m, 31, 30);
    CHECK(m.fifo >= FR(280));
    m_run(&m, 2 * LAT_WIN_MS / 10, 0);
    CHECK(m.jumps == 1 && m.fifo <= FR(30 + LAT_HYST_MS));

    if (fails) { printf("test_latency: %d check(s) failed\n", fails); return 1; }
    printf("test_latency: all checks pass\n");
    return 0;
}
