/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * test_waveq.c - the growing waveOut queue (win98/helper/waveq.h) on the
 * host, against a model of a driver that takes blocks early, hands them back
 * in lots and plays silence when it has none. `make test`.
 */
#include <stdio.h>
#include "w98sb.h"
#include "waveq.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* The card takes a block every 10 ms, from those that were queued at least
   ahead ms before (the driver's own buffer), and returns finished blocks every
   lot ms. ppm: the card's clock against the CPU's. */
struct model {
    int ahead, lot, ppm, target, grown, lost_ms, gaps;
    int queued, fin, back;          /* blocks with the driver, finished, handed back */
    double t, next, t_open;
    struct waveq q;
};

static void m_open(struct model *m, int target, int ahead, int lot, int ppm)
{
    double t = m->t;
    *m = (struct model){ .ahead = ahead, .lot = lot, .ppm = ppm, .target = target };
    m->t = m->t_open = t;
    m->next = t + ahead;
    m->queued = target;
    waveq_start(&m->q, (u32)(t * 1000));
}

/* rounds of 5 ms; the first `stall` ms of them do not take place */
static void m_run(struct model *m, int ms, int stall)
{
    int i, grow, first = stall > 0;
    u32 lost;
    for (i = 0; i < ms; i++) {
        m->t += 1;
        while (m->t >= m->next) {               /* a block is due at the mixer */
            m->next += 10.0 * (1 + m->ppm * 1e-6);
            if ((m->queued - 1) * 10 >= m->ahead) { m->queued--; m->fin++; } else m->gaps++;
        }
        if (!((int)m->t % m->lot)) m->back = m->fin;
        if (i < stall || (int)m->t % 5) continue;
        lost = waveq_see(&m->q, (u32)(m->t * 1000), (s32)((m->t - m->t_open) * 1000) - m->back * 10000,
                         first && stall >= m->target * 10, &grow);
        first = 0;
        m->lost_ms += (int)((lost + 500) / 1000);
        if (grow) { m->target += WQ_STEP; m->grown++; }
        m->queued = m->fin - m->back + m->target > m->queued + m->fin - m->back ? m->target : m->queued;
    }
}

int main(void)
{
    static struct model m;
    int ppm, lot, i;

    /* a driver content with the queue: nothing lost, nothing grows, whatever its lots and its clock */
    for (lot = 10; lot <= 40; lot += 10)
        for (ppm = -400; ppm <= 400; ppm += 200) {
            m_open(&m, 6, 20, lot, ppm);
            m_run(&m, 60000, 0);
            CHECK(!m.gaps && !m.lost_ms && !m.grown);
        }

    /* one that needs more than there is: gaps are seen, and the queue grows until they end */
    m_open(&m, 6, 70, 10, 0);
    m_run(&m, 10000, 0);
    CHECK(m.gaps > 0 && m.lost_ms > 0 && m.grown >= 1 && m.target * 10 > 70);
    m.gaps = m.grown = 0;
    m_run(&m, 60000, 0);
    CHECK(!m.gaps && !m.grown);

    /* the helper held off for longer than the queue: the loss is counted, the queue stays */
    m_open(&m, 6, 20, 10, 0);
    m_run(&m, 5000, 0);
    m_run(&m, 2000, 300);
    CHECK(m.gaps > 0 && m.lost_ms >= 200 && !m.grown);
    m_run(&m, 1000, 300);
    m_run(&m, 5000, 0);
    CHECK(!m.grown && m.target == 6);

    /* gaps all along with a queue that may not grow (/Q): most of the lost time is counted */
    m_open(&m, 6, 70, 10, 0);
    for (i = 0; i < 40; i++) { m_run(&m, 250, 0); m.target = 6; }
    CHECK(m.lost_ms > m.gaps * 10 * 7 / 10 && m.lost_ms <= m.gaps * 10);

    /* the CPU's clock in us wraps after 71 minutes */
    m.t = 4294967.0 - 2000;
    m_open(&m, 6, 20, 20, 0);
    m_run(&m, 10000, 0);
    CHECK(!m.lost_ms && !m.grown);

    if (fails) { printf("test_waveq: %d check(s) failed\n", fails); return 1; }
    printf("test_waveq: all checks pass\n");
    return 0;
}
