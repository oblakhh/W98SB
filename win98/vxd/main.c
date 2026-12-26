/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * main.c - W98SB.VXD: a Sound Blaster 16 for the DOS virtual machines of
 * Windows 98 (docs/design.md). Static VxD (SYSTEM.INI [386Enh]
 * device=): I/O handlers can only be installed during initialisation.
 *
 * This file is the environment of win98/core/sbcore.c: the I/O traps, the
 * virtual DMA channels (VDMAD), the virtual interrupt (VPICD, or
 * Simulate_Int), the millisecond time-out that advances a transfer, the
 * shared memory and the DeviceIoControl interface for the helper.
 *
 * Contexts: the I/O traps and VDMAD's notification run in the DOS VM that
 * did the I/O; the time-out runs in whatever VM is current. Events and
 * time-outs are dispatched when VMM returns to a VM, never inside one of
 * our handlers, so the core needs no lock.
 */
#include "vxd.h"
#include "timerfix.h"
#include "w98sbcfg.h"

static void vxd_control(void);
static void io_entry(void);
static void tick_entry(void);
static void dma_notify_entry(void);
static void irq_hw_entry(void);
static void irq_virt_entry(void);
static void irq_event_entry(void);
static void irq_ret_entry(void);
static void irq_iret_entry(void);
static void step_entry(void);

/* Exported as ordinal 1 (Makefile: export W98SB_DDB.1). */
struct vxd_ddb W98SB_DDB = {
    0, DDB_SDK_VERSION_95, UNDEFINED_DEVICE_ID, W98SB_VERSION_MAJOR, W98SB_VERSION_MINOR, 0,
    { 'W', '9', '8', 'S', 'B', ' ', ' ', ' ' },
    UNDEFINED_INIT_ORDER,
    (u32)vxd_control, 0, 0, 0, 0, 0, 0, 0, 0,
    DDB_SIG_PREV, sizeof(struct vxd_ddb), { DDB_SIG_RSV1, DDB_SIG_RSV2, DDB_SIG_RSV3 }
};

struct w98sb_shm *g_shm;

struct dma_chan {
    u32 handle;
    u16 reg_addr, reg_cnt;          /* the VM's base registers: bytes (words on a 16-bit channel), count - 1 */
    u8  ff;                         /* our copy of the flip-flop: 0 = the low byte is next */
    u8  dirty, have, logged;
    u16 latch;                      /* the value whose low byte the VM has read: its high byte comes from here */
    u32 page;                       /* the VM's address of the channel's page, from VDMAD's state */
    u32 mode;                       /* DL/DH of VDMAD's virtual state: 8237 mode, DMA_MASKED */
    u32 base_addr, base_count;      /* the programmed region: high linear address, bytes */
    u32 cur_addr, cur_count;        /* our position in it: next byte, bytes left */
    u32 lock_page, lock_n;
};

static struct {
    u32 port, irq, dma, hdma, mpu, irq_mode_cfg, verbose;
    u32 sys_vm, owner;
    u32 irq_handle, irq_mode, irq_event, ev_flags, ev_boost;
    u32 in_service, irq_pending, service_vm; /* Simulate_Int mode: the game's handler runs (in that VM), a block ended meanwhile */
    u32 boosted;                            /* Simulate_Int mode: service_vm keeps the event's boost until the IRET */
    u32 wait_pm;                            /* Simulate_Int mode: an interrupt waits for the owner's protected-mode program */
    u32 pm_flags, ev_pm;                    /* the event flags that wait for protected mode ([W98SB] PmWait), the pending event has them */
    struct dma_chan ch[8];
    u32 tick, fast, idle;
    u32 irq_want, irq_want_t;           /* mode 1: a request VPICD has not delivered yet, and when it was made */
    u32 in_isr, irq_held;               /* mode 1: the game's handler runs (simulated, not yet at its IRET); a request
                                           made meanwhile waits for that IRET */
    u32 last_tick;
    u32 prof_iret;                  /* [W98SB] Prof=1: VPICD reports the end of each simulated interrupt */
    u32 step, step_vm, step_ms;     /* instructions left until a short block ends, in this VM; when that began */
    u32 ds_page, ds_pages, ds_proc; /* the direct path: the locked pages of the helper's buffer, its process */
    u8  ready;
} g;

/* ------------------------------------------------------------ profiling
 * Running totals in cycles, published to the shared memory by stats(). */
static struct {
    u64 io_cyc[W98SB_PROF_CLASSES], poll_cyc, tick_cyc, dlv_cyc, isr_cyc;
    u64 t_req, t_dlv;
    u32 io_n[W98SB_PROF_CLASSES], io_max, tick_n, tick_max;
    u32 irq_req, irq_dlv, dlv_max, irq_iret, iret_to, isr_max;
    u32 seen_zero;
    u32 cpu_flags, msr_ms;              /* what the CPU offers; when the MSRs were last read */
    u64 aperf0, mperf0, c3_0, c6_0;     /* at zero_tsc */
} pf;

#define MSR_MPERF        0xE7
#define MSR_APERF        0xE8
#define MSR_CORE_C3_RES  0x3FC
#define MSR_CORE_C6_RES  0x3FD

/* APERF/MPERF: CPUID 6 ECX bit 0. The core C-state residency counters:
   Nehalem and Westmere (family 6, models 1Ah 1Eh 1Fh 25h 2Ch 2Eh 2Fh) */
static void prof_cpu_probe(void)
{
    u32 a, fam, model;
    pf.cpu_flags = 0;
    if (cpuid_a(0) < 6) return;
    if (cpuid_c(6) & 1) pf.cpu_flags |= 1;
    a = cpuid_a(1);
    fam = (a >> 8) & 0xF;
    model = ((a >> 4) & 0xF) | (((a >> 16) & 0xF) << 4);
    if (fam == 6 && (model == 0x1A || model == 0x1E || model == 0x1F || model == 0x25 || model == 0x2C ||
                     model == 0x2E || model == 0x2F)) pf.cpu_flags |= 2;
}

static void prof_msr_base(void)
{
    if (pf.cpu_flags & 1) { pf.aperf0 = rdmsr(MSR_APERF); pf.mperf0 = rdmsr(MSR_MPERF); }
    if (pf.cpu_flags & 2) { pf.c3_0 = rdmsr(MSR_CORE_C3_RES); pf.c6_0 = rdmsr(MSR_CORE_C6_RES); }
}

/* at most every 100 ms: the MSRs' progress since zero_tsc into the shared memory */
static void prof_msr_publish(void)
{
    u32 ms = vmm_get_system_time();
    if (!g_shm || !pf.cpu_flags || ms - pf.msr_ms < 100) return;
    pf.msr_ms = ms;
    g_shm->prof.cpu_flags = pf.cpu_flags;
    if (pf.cpu_flags & 1) {
        g_shm->prof.aperf_k = (u32)((rdmsr(MSR_APERF) - pf.aperf0) >> 10);
        g_shm->prof.mperf_k = (u32)((rdmsr(MSR_MPERF) - pf.mperf0) >> 10);
    }
    if (pf.cpu_flags & 2) {
        g_shm->prof.core_c3_k = (u32)((rdmsr(MSR_CORE_C3_RES) - pf.c3_0) >> 10);
        g_shm->prof.core_c6_k = (u32)((rdmsr(MSR_CORE_C6_RES) - pf.c6_0) >> 10);
    }
}

/* The counters cost nothing until the first W98SBH /ZERO: then they run until
 * Windows ends. */
static u8 prof_on;

static void prof_zero_check(void)
{
    u64 t;
    u32 *p;
    u32 i;
    if (!g_shm || g_shm->prof.zero_req == pf.seen_zero) return;
    p = (u32 *)&pf;
    for (i = 0; i < sizeof pf / 4; i++) p[i] = 0;
    prof_cpu_probe();
    prof_msr_base();
    pf.seen_zero = g_shm->prof.zero_req;
    prof_on = 1;
    t = rdtsc();
    g_shm->prof.zero_tsc_lo = (u32)t;
    g_shm->prof.zero_tsc_hi = (u32)(t >> 32);
}

static void prof_publish(void)
{
    struct w98sb_prof *q = &g_shm->prof;
    u32 i;
    q->magic = W98SB_PROF_MAGIC;
    for (i = 0; i < W98SB_PROF_CLASSES; i++) { q->io_n[i] = pf.io_n[i]; q->io_kcyc[i] = (u32)(pf.io_cyc[i] >> 10); }
    q->io_max = pf.io_max;
    q->poll_kcyc = (u32)(pf.poll_cyc >> 10);
    q->tick_n = pf.tick_n; q->tick_kcyc = (u32)(pf.tick_cyc >> 10); q->tick_max = pf.tick_max;
    q->irq_req = pf.irq_req; q->irq_dlv = pf.irq_dlv; q->irq_dlv_kcyc = (u32)(pf.dlv_cyc >> 10);
    q->irq_dlv_max = pf.dlv_max;
    q->irq_iret = pf.irq_iret; q->irq_iret_to = pf.iret_to; q->irq_isr_kcyc = (u32)(pf.isr_cyc >> 10);
    q->irq_isr_max = pf.isr_max;
}

static void prof_delivered(void)
{
    u64 now;
    u32 d;
    if (!prof_on) return;
    now = rdtsc();
    pf.irq_dlv++;
    if (pf.t_req) {
        d = (u32)(now - pf.t_req);
        pf.dlv_cyc += d;
        if (d > pf.dlv_max) pf.dlv_max = d;
        pf.t_req = 0;
    }
    pf.t_dlv = now;
}

static const char sect[] = "W98SB";

/* The Sybase Open Watcom Public License 1.0, section 2.2(d), asks for this
 * notice "in the code itself": the VxD links three modules of Open Watcom's
 * C run-time library (64-bit division, multiplication, shift). */
const char w98sb_ow_notice[] =
    "W98SB.VXD contains code of the Open Watcom C run-time library. Its "
    "Source Code is available under the Sybase Open Watcom Public License 1.0 "
    "from https://github.com/open-watcom/open-watcom-v2 .";

void copy_bytes(void *dst, const void *src, u32 n);
#pragma aux copy_bytes = "rep movsb" parm [edi] [esi] [ecx] modify exact [edi esi ecx];

/* ------------------------------------------------------------ the card's clock
 * docs/design.md section 15, "The card's clock". VTD_Get_Real_Time counts the
 * timer chip's interrupts, and Windows 98 hands that chip to a DOS program
 * that programs it: a program that keeps interrupts off for longer than its
 * own timer period, or sets the timer anew before it has run out (Epic
 * Pinball, at every vertical retrace), makes VTD's clock lose that time, and
 * the card would play too slowly. So the card's time is the CPU's time stamp
 * counter, in VTD's unit (W98SB_TICK_HZ), on a CPU that says its counter
 * keeps one rate (CPUID 80000007h EDX bit 8), and with [W98SB] Clock=2 on
 * any CPU that has one. Its rate is measured against VTD
 * after Windows has started, in windows of 250 ms: VTD's clock only loses
 * time, so a window in which it did shows too many cycles per tick, and the
 * rate is that of the lowest three windows of the last 16 that agree within
 * 0.1 %. That rate stays: VTD's clock is no measure once a DOS program has
 * the timer. Until it is found, on any other CPU and with Clock=0 the
 * clock is VTD's, through the timer fix's hook when that is on. It never
 * steps back: VTD's does, by up to a timer period, while a program writes
 * the timer's ports. */
#define CLK_WINDOWS 16u
#define CLK_CAL_MS  250u
#define CLK_CAL_MAX 2400u           /* give up after 10 minutes */
static struct {
    u32 cfg, ok, have;
    u64 hz, tsc0;                   /* cycles per second; ticks = base + (TSC - tsc0) in ticks */
    u32 base, vtd0, last;           /* without the TSC: base + (VTD - vtd0) */
    u32 cal_to, cal_n, cal_vtd, win[CLK_WINDOWS];   /* windows: cycles per second / 16 */
    u64 cal_tsc;
    u32 cmp_vtd, cmp_own, cmp_on;
    u64 run, lost, ahead;           /* clk_compare's sums, ticks */
} ck;
static void cal_entry(void);
static u32 __cdecl vtd_raw(void);

u32 cpuid_d(u32 leaf);
#pragma aux cpuid_d = 0x31 0xC9 0x0F 0xA2 parm [eax] value [edx] modify exact [eax ebx ecx edx];
/* nonzero: the CPU has CPUID (the ID bit of EFLAGS can be changed) */
u32 cpu_has_cpuid(void);
#pragma aux cpu_has_cpuid = "pushfd" "pop eax" "mov ecx, eax" "xor eax, 200000h" "push eax" "popfd" "pushfd" "pop eax" \
    "push ecx" "popfd" "xor eax, ecx" "and eax, 200000h" value [eax] modify exact [eax ecx];

static u32 clk_raw(void)
{
    u64 d;
    if (!ck.ok) return ck.base + ((u32)vtd_get_real_time() - ck.vtd0);
    d = rdtsc() - ck.tsc0;
    return ck.base + (u32)(d / ck.hz) * W98SB_TICK_HZ + (u32)(((d % ck.hz) * W98SB_TICK_HZ) / ck.hz);
}

/* Not for interrupt time: it keeps the last value. */
static u32 now_ticks(void)
{
    u32 t = clk_raw(), back = ck.last - t;
    if (ck.have && back - 1u < W98SB_TICK_HZ) {     /* behind the last value by up to a second: VTD stepped back */
        t = ck.last;
        if (g_shm) g_shm->clk.back++;
    }
    ck.last = t;
    ck.have = 1;
    return t;
}

/* the lowest rate that three windows share, 0: none yet */
static u32 clk_cluster(void)
{
    u32 i, j, n, sum, best = 0;
    for (i = 0; i < CLK_WINDOWS; i++) {
        if (!ck.win[i] || (best && ck.win[i] >= best)) continue;
        for (j = 0, n = 0, sum = 0; j < CLK_WINDOWS; j++)
            if (ck.win[j] >= ck.win[i] && ck.win[j] - ck.win[i] <= ck.win[i] >> 10 && n < 3) { n++; sum += ck.win[j] - ck.win[i]; }
        if (n == 3) best = ck.win[i] + sum / 3;
    }
    return best;
}

void __cdecl w98sb_cal(void)
{
    u32 f, vtd, dv, r;
    u64 tsc;
    ck.cal_to = 0;
    if (!g.ready) return;
    f = cpu_save_flags_cli();
    vtd = (u32)vtd_get_real_time();
    tsc = rdtsc();
    cpu_restore_flags(f);
    dv = vtd - ck.cal_vtd;
    if (ck.cal_n && dv > W98SB_TICK_HZ / 8u && dv < W98SB_TICK_HZ)
        ck.win[ck.cal_n % CLK_WINDOWS] = (u32)((((tsc - ck.cal_tsc) * W98SB_TICK_HZ) / dv) >> 4);
    ck.cal_vtd = vtd; ck.cal_tsc = tsc; ck.cal_n++;
    r = clk_cluster();
    if (r) {
        ck.base = now_ticks();
        ck.tsc0 = rdtsc();
        ck.hz = (u64)r << 4;
        ck.ok = 1;
        if (g_shm) { g_shm->clk.mode = 1; g_shm->clk.khz = (u32)(ck.hz / 1000u); g_shm->clk.windows = ck.cal_n - 1; }
        sbh_log("clock: the time stamp counter at %u kHz, measured in %u windows", (u32)(ck.hz / 1000u), ck.cal_n - 1);
        return;
    }
    if (ck.cal_n < CLK_CAL_MAX) ck.cal_to = vmm_set_global_time_out(CLK_CAL_MS, 0, cal_entry);
    else sbh_log("clock: the time stamp counter shows no steady rate: VTD_Get_Real_Time stays the clock");
}

static void clk_start(void)
{
    if (g_shm) g_shm->clk.magic = W98SB_CLK_MAGIC;
    if (!ck.cfg) { sbh_log("clock: VTD_Get_Real_Time (Clock=0)"); return; }
    if (!cpu_has_cpuid() || cpuid_a(0) < 1 || !(cpuid_d(1) & 0x10)) { sbh_log("clock: VTD_Get_Real_Time (the CPU has no time stamp counter)"); return; }
    if (ck.cfg != 2 && !(cpuid_a(0x80000000u) >= 0x80000007u && (cpuid_d(0x80000007u) & 0x100u))) {
        sbh_log("clock: VTD_Get_Real_Time (the CPU does not say that its time stamp counter keeps one rate)");
        return;
    }
    w98sb_cal();
}

static u32 clk_bucket(u32 t)        /* <=1.5 ms, 2, 3, 5, 10, 20, 50, more */
{
    return t <= 1790u ? 0 : t <= 2386u ? 1 : t <= 3580u ? 2 : t <= 5966u ? 3 : t <= 11932u ? 4 : t <= 23864u ? 5 :
           t <= 59659u ? 6 : 7;
}

/* At each time-out: how the time-outs of a running transfer are spaced, and
 * what VTD's clock did meanwhile (counts for the helper's log). */
static void clk_compare(u32 now, int running)
{
    u32 vtd = vtd_raw(), dt = now - ck.cmp_own;    /* VTD's own figure, not the timer fix's */
    s32 d;
    if (!g_shm) return;
    if (running && ck.cmp_on) {
        g_shm->clk.tick_hist[clk_bucket(dt)]++;
        if (dt > g_shm->clk.tick_max) g_shm->clk.tick_max = dt;
    }
    if (running && ck.cmp_on && ck.ok) {
        ck.run += dt;
        d = (s32)(dt - (vtd - ck.cmp_vtd));
        if (d > 0) ck.lost += (u32)d; else ck.ahead += (u32)-d;
        g_shm->clk.run_ms = (u32)(ck.run * 1000u / W98SB_TICK_HZ);
        g_shm->clk.vtd_lost_ms = (u32)(ck.lost * 1000u / W98SB_TICK_HZ);
        g_shm->clk.vtd_ahead_ms = (u32)(ck.ahead * 1000u / W98SB_TICK_HZ);
    }
    ck.cmp_on = (u32)running; ck.cmp_own = now; ck.cmp_vtd = vtd;
}

/* interrupt timing (struct w98sb_diag): request and delivery times in ticks, 0 = none */
static struct { u32 t_req, t_dlv, t_def, dlv[W98SB_DIAG_BUCKETS], isr[W98SB_DIAG_BUCKETS], def[W98SB_DIAG_BUCKETS],
                 coalesced, masked, higher, lower, v86, v86_pm, deferred, pm_miss, again, held, nested, iret_to, in_irq0, other_t, other_max; } dg;

static void dg_delivered(void)
{
    u32 now = now_ticks();
    if (dg.t_req) dg.dlv[sb_ms_bucket(now - dg.t_req)]++;
    dg.t_req = 0;
    dg.t_dlv = now | 1;
}

static void dg_returned(void)
{
    if (dg.t_dlv) dg.isr[sb_ms_bucket(now_ticks() - dg.t_dlv)]++;
    dg.t_dlv = 0;
}

/* ------------------------------------------------------------ the ring */
void sbh_out(u8 type, u8 flags, u32 time, const void *a, u32 alen, const void *b, u32 blen)
{
    struct w98sb_rec h;
    u32 len = alen + blen, total = 8 + ((len + 3) & ~3u), pos, i, part;
    const u8 *src[3];
    u32 cnt[3];
    if (!g_shm) return;
    h.type = type; h.flags = flags; h.len = (u16)len; h.time = time;
    src[0] = (const u8 *)&h; cnt[0] = 8;
    src[1] = (const u8 *)a;  cnt[1] = alen;
    src[2] = (const u8 *)b;  cnt[2] = blen;
    pos = g_shm->wr & (W98SB_RING_BYTES - 1);
    for (i = 0; i < 3; i++) {
        while (cnt[i]) {
            part = W98SB_RING_BYTES - pos;
            if (part > cnt[i]) part = cnt[i];
            copy_bytes(&g_shm->ring[pos], src[i], part);
            src[i] += part; cnt[i] -= part;
            pos = (pos + part) & (W98SB_RING_BYTES - 1);
        }
    }
    g_shm->wr += total;             /* the padding bytes are whatever was there */
}

/* ------------------------------------------------------------ the direct path
 * The helper lends a looping DirectSound buffer, and the transfer's sound is
 * written straight into it (win98/core/direct.c, docs/design.md section 11).
 * This is memory of DirectSound or of the sound card's driver, so the VxD
 * takes it only above 2 GB (the same address in every context), only when it
 * reads the helper's magic words at both ends, and only when its pages lock:
 * the time-out writes it and may not fault. It lets go when the helper says
 * so, closes its handle or ends (DIOC_CLOSEHANDLE), when no cursor pair came
 * for DSD_STALE_MS, and at System_Exit. */
int sbh_pcm(u8 flags, u32 rate, u32 now, const u8 *data, u32 n)
{
    return dsd_pcm(flags, rate, now, data, n);
}

static const char *const ds_why[] = { "?", "the helper said so", "no cursor pair for 3 s", "the helper's handle was closed",
                                      "Windows ends" };

/* the pages stay locked until the core has let the buffer go, by whichever way */
static void ds_unlock(void)
{
    if (!g.ds_pages || dsd_attached()) return;
    vmm_lin_page_unlock(g.ds_page, g.ds_pages, 0);
    g.ds_pages = 0;
    sbh_log("direct: stopped (%s)", ds_why[dsd_why() < 5 ? dsd_why() : 0]);    /* the VxD's own copy: the helper can
                                                                               write the shared one */
}

static void ds_detach(u32 why, int wipe)
{
    dsd_detach(why, wipe);
    ds_unlock();
}

static u32 ds_attach(const struct w98sb_ds_attach *a, u32 size, u32 proc)
{
    const u32 *w;
    u32 r, page, pages;
    ds_detach(W98SB_DS_WHY_HELPER, 0);  /* the helper detaches first when it wants the old buffer cleared */
    if (a->addr < 0x80000000u || (a->addr & 3) || (a->bytes & 3) || a->bytes < DSD_MIN_FRAMES * 4u ||
        a->bytes > DSD_MAX_FRAMES * 4u || a->addr > 0xFFC00000u - a->bytes)
        return W98SB_DS_ERR_RANGE;
    /* Lock first: an address with nothing behind it would fault in ring 0 at
     * the first read. _LinPageLock refuses such a range, and what it took is
     * present. */
    page = a->addr >> 12;
    pages = ((a->addr + a->bytes + 4095u) >> 12) - page;
    if (!vmm_lin_page_lock(page, pages, 0)) return W98SB_DS_ERR_LOCK;
    w = (const u32 *)a->addr;
    r = w[0] != W98SB_DS_MAGIC0 || w[1] != W98SB_DS_MAGIC1;
    w = (const u32 *)(a->addr + a->bytes - 8);
    r |= w[0] != W98SB_DS_MAGIC0 || w[1] != W98SB_DS_MAGIC1;
    if (r) r = W98SB_DS_ERR_MAGIC;
    else r = dsd_attach((u8 *)a->addr, a->bytes / 4u, a->rate, a->lead_ms, a->gain, now_ticks());
    if (r) { vmm_lin_page_unlock(page, pages, 0); return r; }
    g.ds_page = page; g.ds_pages = pages; g.ds_proc = proc;
    if (size >= sizeof *a && a->lead_max_ms > a->lead_ms) dsd_lead_max(a->lead_max_ms, now_ticks());
    sbh_log("direct: buffer at %x, %u bytes, %u Hz, %u ms beyond the write cursor, up to %u by itself", a->addr, a->bytes, a->rate,
            a->lead_ms, size >= sizeof *a && a->lead_max_ms > a->lead_ms ? a->lead_max_ms : a->lead_ms);
    return W98SB_DS_OK;
}

/* ------------------------------------------------------------ virtual DMA */
static void dma_unlock(struct dma_chan *d)
{
    if (d->lock_n) vmm_lin_page_unlock(d->lock_page, d->lock_n, 0);
    d->lock_n = 0;
}

/* Keep the buffer's pages present: the time-out reads them at event time,
 * where a page fault is not allowed. Called in the VM's own context. */
static void dma_lock(struct dma_chan *d, u32 addr, u32 count)
{
    u32 page = addr >> 12, n;
    if (!count) return;
    n = ((addr + count - 1) >> 12) - page + 1;
    if (d->lock_n && d->lock_page == page && d->lock_n == n) return;
    dma_unlock(d);
    if (vmm_lin_page_lock(page, n, 0)) { d->lock_page = page; d->lock_n = n; }
    else sbh_log("dma: _LinPageLock(%x, %u pages) failed", page, n);
}

/* The channel's two ports (current address, current count) are ours
 * (dma_ports_take): VDMAD would hand a reading VM the address it wrote and
 * the physical 8237's count, neither of which moves. Mode, mask and the
 * page register stay VDMAD's; its notification tells us when they change. */
static u32 dma_shift(u32 chan) { return chan < 4 ? 0 : 1; }
static u32 dma_hl(void) { return ((const struct vm_cb *)g.owner)->high_linear; }

/* VDMAD's part of the channel: mode, mask, page. */
static void dma_refresh(u32 chan, struct dma_chan *d)
{
    struct vdma_state st;
    u32 page;
    vdmad_get_virt_state(d->handle, g.owner, &st);
    page = (st.addr - dma_hl()) & (chan < 4 ? 0xFFFF0000u : 0xFFFE0000u);
    if (page != d->page) { d->page = page; d->dirty = 1; }
    d->mode = st.mode;
}

/* The VM's programming becomes the region and our position. In the VM's context (locks pages). */
static void dma_resolve(u32 chan, struct dma_chan *d)
{
    if (!d->dirty) return;
    d->base_addr = d->cur_addr = dma_hl() + d->page + ((u32)d->reg_addr << dma_shift(chan));
    d->base_count = d->cur_count = ((u32)d->reg_cnt + 1) << dma_shift(chan);
    d->dirty = 0;
    d->have = 1;
    dma_lock(d, d->base_addr, d->base_count);
    if (g.verbose) sbh_log("dma%u: programmed: VM address %x, %u bytes, mode %x", chan, d->base_addr - dma_hl(),
                           d->base_count, d->mode);
}

void sbh_dma_prepare(u32 chan)
{
    struct dma_chan *d = &g.ch[chan & 7];
    if (!d->handle || !g.owner) return;
    dma_refresh(chan, d);
    dma_resolve(chan, d);
}

u32 sbh_dma_read(u32 chan, u8 *dst, u32 n)
{
    struct dma_chan *d = &g.ch[chan & 7];
    u32 done = 0, take;
    if (!d->handle || !g.owner || !d->have || d->dirty || (d->mode & DMA_MASKED)) return 0;
    if ((d->mode & DMA_MODE_DIR_MASK) != DMA_MODE_READ) {
        if (!d->logged) { d->logged = 1; sbh_log("dma%u: mode %x is not a read from memory", chan, d->mode); }
        return 0;
    }
    if (!d->lock_n) return 0;       /* not locked: the pages may be absent, do not touch them */
    while (done < n) {
        if (!d->cur_count) {
            if (!(d->mode & DMA_MODE_AUTOINIT) || !d->base_count) break;
            d->cur_addr = d->base_addr;
            d->cur_count = d->base_count;
        }
        take = n - done;
        if (take > d->cur_count) take = d->cur_count;
        if ((d->cur_addr >> 12) < d->lock_page || ((d->cur_addr + take - 1) >> 12) >= d->lock_page + d->lock_n) break;
        copy_bytes(dst + done, (const void *)d->cur_addr, take);
        d->cur_addr += take;
        d->cur_count -= take;
        done += take;
    }
    if (!d->cur_count && (d->mode & DMA_MODE_AUTOINIT) && d->base_count) {
        d->cur_addr = d->base_addr;
        d->cur_count = d->base_count;
    }
    return done;
}

u32 sbh_dma_lap(u32 chan)
{
    const struct dma_chan *d = &g.ch[chan & 7];
    return d->handle && d->have && !d->dirty && (d->mode & DMA_MODE_AUTOINIT) ? d->base_count : 0;
}

/* VDMAD: the VM wrote the channel's mode or mask (or its page register). */
void __cdecl w98sb_dma_notify(u32 handle, u32 vm)
{
    u32 c;
    for (c = 0; c < 8; c++) {
        struct dma_chan *d = &g.ch[c];
        if (d->handle != handle) continue;
        if (vm != g.owner) return;
        d->ff = 0;                  /* a programming sequence starts with the flip-flop cleared */
        dma_refresh(c, d);
        if (!(d->mode & DMA_MASKED)) dma_resolve(c, d);
        return;
    }
}

/* The VM reads or writes the channel's address (which = 0) or count (1) port. */
static u32 dma_port_io(u32 chan, u32 which, int out, u32 data, u32 now)
{
    struct dma_chan *d = &g.ch[chan];
    u16 *reg = which ? &d->reg_cnt : &d->reg_addr;
    u32 v, hi;
    (void)now;
    hi = d->ff;
    d->ff ^= 1;
    if (out) {
        *reg = (u16)(hi ? ((*reg & 0x00FF) | ((data & 0xFF) << 8)) : ((*reg & 0xFF00) | (data & 0xFF)));
        d->dirty = 1;
        if (hi && which) {          /* the count is written last: a channel reprogrammed while unmasked */
            dma_refresh(chan, d);
            if (!(d->mode & DMA_MASKED)) dma_resolve(chan, d);
        }
        return data;
    }
    /* both bytes of one reading come from the same moment: the transfer moves on between the
     * two port reads, and a program that reads across a carry must not get a mixed value
     * (the Apogee Sound System computes its mixing page from the address in its interrupt
     * handler: a wrong one is a wild pointer) */
    if (hi) return d->latch >> 8;
    if (d->dirty || !d->have) v = *reg;
    else if (which) v = ((d->cur_count >> dma_shift(chan)) - 1) & 0xFFFF;
    else v = ((d->cur_addr - dma_hl()) >> dma_shift(chan)) & 0xFFFF;
    d->latch = (u16)v;
    return v & 0xFF;
}

static u32 dma_port(u32 chan, u32 which) { return chan < 4 ? chan * 2 + which : 0xC0 + (chan & 3) * 4 + which * 2; }

/* At Init_Complete, after VDMAD has installed its handlers: replace the
 * ones of our channels' address and count ports. */
static void dma_ports_take(u32 chan)
{
    u32 w, port;
    if (!g.ch[chan].handle) return;
    for (w = 0; w < 2; w++) {
        port = dma_port(chan, w);
        if (!vmm_remove_io_handler(port)) sbh_log("init: DMA port %x had no handler", port);
        if (!vmm_install_io_handler(port, io_entry)) sbh_log("init: DMA port %x: Install_IO_Handler failed", port);
    }
}

/* ------------------------------------------------------------ the interrupt */
void sbh_irq(int level)
{
    if (!g.owner) return;
    if (prof_on && level && !pf.t_req) { pf.t_req = rdtsc(); pf.irq_req++; }
    if (level && !dg.t_req) dg.t_req = now_ticks() | 1;
    if (g.verbose > 1 && level) sbh_log("irq: request at %u ms, tick %x", vmm_get_system_time(), now_ticks());
    if (g.irq_mode == 1) {
        /* The state first: VPICD may start the handler (w98sb_irq_virt) before Set_Int_Request returns. */
        if (level && !g.irq_want) g.irq_want_t = now_ticks();
        g.irq_want = (u32)level;
        /* While the handler runs, a request waits for its IRET (w98sb_irq_iret): VPICD takes one
           that is set after the handler's EOI and then lets it lie until the next call (docs/design.md
           section 5). */
        if (level && g.in_isr) { if (!g.irq_held) dg.held++; g.irq_held = 1; }
        else if (level) vpicd_set_int_request(g.irq_handle, g.owner);
        else { vpicd_clear_int_request(g.irq_handle, g.owner); g.irq_held = 0; }
    } else if (g.irq_mode == 2 && level && !g.irq_event && !g.wait_pm) {  /* waiting for protected mode: the tick delivers it */
        g.ev_pm = 0;
        g.irq_event = vmm_call_priority_vm_event(g.ev_boost, g.owner, g.ev_flags | PEF_DONT_UNBOOST, 0, irq_event_entry, 0);
        if (g.verbose) sbh_log("irq: event %x scheduled for VM %x", g.irq_event, g.owner);
    }
    if (level && g_shm) g_shm->stat_irqs++;
}

#define IRQ_AGAIN_TICKS (20u * W98SB_TICK_HZ / 1000u)
/* The watchdog: a request VPICD has had for 20 ms without starting the
 * handler, outside a handler of ours, is made again (at the time-out and at
 * port accesses), and counted for the log. Requests are held back while the
 * handler runs, so this should stay rare: a VM that keeps interrupts off or
 * the IRQ masked that long gets its request once more, which changes
 * nothing for VPICD's level. */
static void irq_again(u32 now)
{
    if (g.irq_mode != 1 || !g.irq_want || g.in_isr || !g.owner || (s32)(now - g.irq_want_t) < (s32)IRQ_AGAIN_TICKS) return;
    vpicd_set_int_request(g.irq_handle, g.owner);
    g.irq_want_t = now;
    dg.again++;
}

/* VPICD has started the simulated interrupt: drop the request, or the
 * level-triggered virtual PIC would raise it again after the EOI. (Not at
 * the EOI itself: that would also drop the request for a block that ended
 * while the handler ran; seen with Duke Nukem 3D's 5.8 ms blocks.) */
void __cdecl w98sb_irq_virt(u32 handle, u32 vm)
{
    prof_delivered();
    dg_delivered();
    if (g.in_isr) dg.nested++;          /* simulated again before the last one's IRET */
    if (vpicd_get_irq_complete_status(0, vm) & VPICD_STAT_IN_SERVICE) dg.in_irq0++;
    g.in_isr = 1;
    g.irq_want = 0;
    if (g.verbose > 1) sbh_log("irq: simulated in VM %x, status %x", vm, vpicd_get_complete_status(handle, vm));
    vpicd_clear_int_request(handle, vm);
}

/* Simulate_Int mode (no VPICD handle): in the owner's context, interrupts
 * enabled, not in a critical section. Delivered the way VPICD delivers one,
 * without waiting in ring 0: Call_When_VM_Returns, then Simulate_Int. The
 * interrupt is in service until its IRET (the callback), and a block that
 * ends meanwhile waits as irq_pending, like an IRQ held back by the PIC's
 * in-service bit. The event is scheduled with PEF_Dont_Unboost, so the
 * handler keeps the time-critical boost until its IRET, as VPICD's do:
 * unboosted, Duke Nukem 3D got half the interrupts. A DOS box closed or
 * killed while its handler runs leaves nothing behind: VM_Not_Executeable
 * clears the state. Plain Simulate_Int
 * without the in-service state let Duke Nukem 3D's handler be interrupted
 * again and again ("transfer stack overflow on interrupt 0Dh"), and running
 * the handler in a nested execution block kept a DOS box killed meanwhile
 * from ever ending (docs/design.md section 5). */
/* An IRQ of higher priority than ours is in service in the VM's virtual PIC
 * (a real PIC would hold ours back until its EOI). */
static u32 higher_in_service(u32 vm)
{
    u32 i, top = g.irq < 8 ? g.irq : 8 + (g.irq - 8);
    for (i = 0; i < top; i++) {
        if (g.irq >= 8 && i == 2) continue;                 /* the cascade: its own state is the slave's */
        if (g.irq >= 8 && i >= 8 && i >= g.irq) break;
        if (vpicd_get_irq_complete_status(i, vm) & VPICD_STAT_IN_SERVICE) return 1;
    }
    return 0;
}

/* An IRQ of lower priority than ours is in service: the game's non-specific
 * EOI, meant for ours, would end that one instead (the PICs' order: 0, 1,
 * 8-15 on the cascade, 3-7). */
static u32 lower_in_service(u32 vm)
{
    static const u8 order[15] = { 0, 1, 8, 9, 10, 11, 12, 13, 14, 15, 3, 4, 5, 6, 7 };
    u32 i, seen = 0;
    for (i = 0; i < 15; i++) {
        if (seen && (vpicd_get_irq_complete_status(order[i], vm) & VPICD_STAT_IN_SERVICE)) return 1;
        if (order[i] == g.irq) seen = 1;
    }
    return 0;
}

/* Mode 2 and a protected-mode program (DOS/4GW) that runs real-mode code
 * just now (a DOS call, a real-mode callback): Simulate_Int would run the
 * V86 interrupt routine, not the program's handler, and the program would
 * miss a block (crackling in Doom and Comanche 3). VPICD reflects such an
 * interrupt to the protected-mode handler, which W98SB cannot do without a
 * nested execution block. So the interrupt waits until the VM is back in
 * protected mode: an event with PEF_Wait_In_PM and a 20 ms time-out
 * ([W98SB] PmWait, 0 = none), and the 1 ms tick as well, which checks the
 * mode and schedules the event again (docs/design.md section 5). The event
 * checks the mode itself in any case. A real-mode program gets the
 * interrupt at once, as before. */
static void tick_arm(void);

static int pm_app_in_v86(u32 vm)
{
    u32 st = ((const struct vm_cb *)vm)->status;
    return (st & VMSTAT_PM_APP) && !(st & VMSTAT_PM_EXEC);
}

static void irq_wait_pm_check(void)
{
    if (!g.owner) { g.wait_pm = 0; return; }
    if (pm_app_in_v86(g.owner)) return;
    g.wait_pm = 0;
    if (g.in_service) g.irq_pending = 1;
    else if (!g.irq_event) {
        g.ev_pm = 0;
        g.irq_event = vmm_call_priority_vm_event(g.ev_boost, g.owner, g.ev_flags | PEF_DONT_UNBOOST, 0, irq_event_entry, 0);
    }
}

void __cdecl w98sb_irq_event(u32 vm, u32 crs)
{
    u32 vec, st;
    g.irq_event = 0;
    prof_delivered();
    if (g.verbose) sbh_log("irq: event callback, VM %x, status %x", vm, g_shm ? g_shm->mixer[0x82] : 0xEE);
    if (g.in_service) { g.irq_pending = 1; dg.coalesced++; goto unboost; }
    if (vm != g.owner || !g_shm || !(g_shm->mixer[0x82] & 3)) { dg.t_req = 0; goto unboost; }
    vec = vpicd_convert_irq_to_int(g.irq, vm);
    if (g.verbose) sbh_log("irq: event in VM %x, vector %x, PIC status IRQ %u %x, IRQ 0 %x", vm, vec, g.irq,
                           vpicd_get_irq_complete_status(g.irq, vm), vpicd_get_irq_complete_status(0, vm));
    if (!vec) { dg.t_req = 0; goto unboost; }
    if (pm_app_in_v86(vm)) {
        g.wait_pm = 1;
        dg.deferred++;
        if (g.ev_pm) dg.pm_miss++;
        if (!dg.t_def) dg.t_def = now_ticks() | 1;
        tick_arm();
        vmm_adjust_exec_priority(-(s32)g.ev_boost, vm);
        g.ev_pm = 0;
        if (g.pm_flags) {
            g.ev_pm = 1;
            g.irq_event = vmm_call_priority_vm_event(g.ev_boost, vm, g.ev_flags | PEF_DONT_UNBOOST | g.pm_flags, 0,
                                                     irq_event_entry, 20);
        }
        return;
    }
    g.wait_pm = 0;
    if (dg.t_def) { dg.def[sb_ms_bucket(now_ticks() - dg.t_def)]++; dg.t_def = 0; }
    dg_delivered();
    if (vpicd_get_irq_complete_status(g.irq, vm) & VPICD_STAT_VIRT_MASK) dg.masked++;
    if (higher_in_service(vm)) dg.higher++;
    if (lower_in_service(vm)) dg.lower++;
    st = ((const struct vm_cb *)vm)->status;
    if (!(st & VMSTAT_PM_EXEC)) { dg.v86++; if (st & VMSTAT_PM_APP) dg.v86_pm++; }
    g.in_service = 1;
    g.service_vm = vm;
    g.boosted = 1;                      /* the handler runs time-critical until its IRET, as with VPICD */
    vmm_simulate_hw_int(vec, vm, crs, irq_ret_entry, -500);
    return;
unboost:                                /* scheduled with PEF_Dont_Unboost: give the boost back */
    vmm_adjust_exec_priority(-(s32)g.ev_boost, vm);
}

/* the handler's IRET reached the point where the interrupt was simulated
 * (carry clear), or 500 ms passed without it (carry set, called again at
 * the IRET) */
void __cdecl w98sb_irq_returned(u32 vm, u32 timeout)
{
    if (timeout || vm != g.service_vm) return;
    dg_returned();
    if (g.boosted) { g.boosted = 0; vmm_adjust_exec_priority(-(s32)g.ev_boost, vm); }
    g.in_service = 0;
    g.service_vm = 0;
    if (g.irq_pending && vm == g.owner && !g.irq_event) {
        g.irq_pending = 0;
        g.ev_pm = 0;
        g.irq_event = vmm_call_priority_vm_event(g.ev_boost, g.owner, g.ev_flags | PEF_DONT_UNBOOST, 0, irq_event_entry, 0);
    }
}

/* ------------------------------------------------------------ a short block
 * A program that tests the card with a block of one byte waits for the
 * interrupt in a counted loop without a port access (docs/design.md section
 * 9, "Findings that shaped the design"): a fast CPU leaves the loop in
 * microseconds, long before a time-out can run, and an interrupt raised
 * within the command comes before the program has cleared its flag. So the
 * block ends BRIEF_STEPS instructions after the command: the VM runs them
 * with the trap flag set, and the debug exceptions are counted here. V86
 * mode only: a protected-mode program gets the end within the command.
 * A copy of the flags the program saved meanwhile (PUSHF, an interrupt)
 * can bring the trap flag back later: it is cleared for BRIEF_GUARD_MS. */
#define BRIEF_STEPS     32u
#define BRIEF_GUARD_MS  2000u
#define CLIENT_EFLAGS   0x2Cu       /* Client_Reg_Struc: Client_EFlags */
#define EFL_TF          0x00000100u
#define EFL_VM          0x00020000u

static u32 step_prev = 0xFFFFFFFFu;

int sbh_brief(void)
{
    u32 *fl;
    if (step_prev == 0xFFFFFFFFu || !g.owner || vmm_get_cur_vm_handle() != g.owner) return 0;
    fl = (u32 *)(((const struct vm_cb *)g.owner)->client_regs + CLIENT_EFLAGS);
    if (!(*fl & EFL_VM) || (*fl & EFL_TF)) return 0;    /* protected mode, or somebody steps it already */
    *fl |= EFL_TF;
    g.step = BRIEF_STEPS;
    g.step_vm = g.owner;
    g.step_ms = vmm_get_system_time();
    return 1;
}

/* the debug exception of a V86 VM: nonzero when it was ours */
u32 __cdecl w98sb_step(u32 vm, u32 crs)
{
    u32 *fl = (u32 *)(crs + CLIENT_EFLAGS);
    if (!g.step_vm || vm != g.step_vm || vm != g.owner) return 0;
    if (!g.step) {
        if (vmm_get_system_time() - g.step_ms > BRIEF_GUARD_MS) { g.step_vm = 0; return 0; }
        *fl &= ~EFL_TF;
        return 1;
    }
    if (--g.step) return 1;
    *fl &= ~EFL_TF;
    sb_brief_end(now_ticks());
    return 1;
}

/* ------------------------------------------------------------ the time-out */
static void tick_arm(void)
{
    if (!g.tick) g.tick = vmm_set_global_time_out(1, 0, tick_entry);
}

void sbh_wake(void)
{
    g.idle = 0;
    if (!g.fast) g.fast = vtd_begin_min_int_period(1);
    tick_arm();
}

/* VPICD: the VM returned from the simulated interrupt (timed_out: after iret_time_out ms) */
void __cdecl w98sb_irq_iret(u32 handle, u32 vm, u32 timed_out)
{
    u32 d;
    (void)handle;
    /* The handler is back (or VPICD gave up waiting for it, after iret_time_out): what a block end
       or an acknowledgement asked for meanwhile is requested now, where VPICD acts on it. */
    g.in_isr = 0;
    if (timed_out) dg.iret_to++;
    if (g.irq_held) {
        g.irq_held = 0;
        if (g.irq_want && vm == g.owner) { vpicd_set_int_request(g.irq_handle, vm); g.irq_want_t = now_ticks(); }
    }
    if (!timed_out) dg_returned();
    if (!prof_on) return;
    if (timed_out) { pf.iret_to++; return; }
    pf.irq_iret++;
    if (pf.t_dlv) {
        d = (u32)(rdtsc() - pf.t_dlv);
        pf.isr_cyc += d;
        if (d > pf.isr_max) pf.isr_max = d;
        pf.t_dlv = 0;
    }
}

#define TICKS_US(t) ((u32)(((u64)(t) * 1000000u) / W98SB_TICK_HZ))

/* ------------------------------------------------------------ the timer fix
 * docs/design.md section 15, "The timer fix". Windows' timer device (VTD)
 * never passes a DOS program's control word on to the timer chip: it writes
 * the count alone, and the chip takes that when the running period ends. A
 * program that sets a long count and soon after a short one (Epic Pinball,
 * at every vertical retrace) can be left waiting 55 ms for its next tick.
 * The fix does what the program asked for:
 *   - hooks on fault 0Dh (V86 and protected mode) see every trapped port
 *     access before VMM hands it on, and remember an OUT to port 43h that
 *     carries a control word for counter 0. They only look.
 *   - VTD calls its service VTD_Adjust_VM_Count with every count a VM has
 *     written, before it programs the chip, and the service does nothing by
 *     itself. The hook there starts the chip anew (34h and the count) when
 *     a control word came with the count, and leaves a count alone to VTD,
 *     which is the 8254's rule. Only for the VM whose count VTD writes to
 *     the chip: the one with the focus (VTD's rule, followed in
 *     w98sb_control), and a count that is not 65536 (Windows' own period
 *     stays then).
 *   - VTD credits a period it believes has ended at each IRQ 0, so a period
 *     cut short makes its clock gain what the chip had left, less the new
 *     count. That is known to the tick, and hooks on VTD_Get_Real_Time and
 *     on VMM's Update_System_Clock (through which VTD feeds Get_System_Time,
 *     timeGetTime, GetTickCount and the time-outs) take it out
 *     (win98/core/timerfix.c). The time of day is counted by VTD itself:
 *     the helper sets it right (SetSystemTime) by the same sum.
 * The switch is the registry's HKLM\Software\W98SB, TimerFix. "0" at
 * Device_Init: nothing is hooked. Otherwise the hooks are installed for good
 * (a static VxD does not unhook) and act while timer_on is set, which the
 * helper passes on when the Settings page changes it (W98SB_IOCTL_TIMERFIX).
 * The hooks run with interrupts off and call no service but the one before
 * them; the two clock hooks also run at interrupt time. */
#define FX_MIN  0x4A7u              /* VTD's lowest count for a VM */
#define FX_NEAR 120u                /* ticks before a period's end: 100 us */
static struct tfx tx;
static u32 timer_on;                /* the hooks act */
static struct { u32 hooked, why, focus, cw, cw_n, starts, alone, waited, missed; } fx;  /* cw: the focus VM sent a control word */
static u32 grt_prev, usc_prev, avc_prev, gpv_prev, gpp_prev;    /* written by VMM: the handlers before ours */

/* VTD's own clock, whether or not VTD_Get_Real_Time is hooked */
__declspec(naked) static u32 __cdecl vtd_raw(void)
{
    _asm {
        cmp     dword ptr grt_prev, 0
        jz      plain
        call    dword ptr grt_prev
        ret
    plain:
        int     20h
        dw      0007h
        dw      0005h
        ret
    }
}

static void fx_publish(void)
{
    struct w98sb_clock *c;
    u32 f;
    if (!g_shm) return;
    c = &g_shm->clk;
    f = cpu_save_flags_cli();           /* the clock hooks write tx at interrupt time */
    c->fix_ms = tfx_ahead_ms(&tx);
    c->fix_sys_ms = (s32)(tx.ms_out - tx.ms_in);
    cpu_restore_flags(f);
    c->fix = fx.hooked | (timer_on ? 2u : 0u) | (fx.why << 8);
    c->fix_cw = fx.cw_n; c->fix_starts = fx.starts; c->fix_alone = fx.alone;
    c->fix_waited = fx.waited; c->fix_missed = fx.missed;
}

/* the hook on VTD_Get_Real_Time, interrupts off: VTD's value in, ours out */
void __cdecl w98sb_grt(u64 *v) { *v = tfx_real_time(&tx, *v); }
/* the hook on Update_System_Clock, interrupts off: the milliseconds VTD says have passed */
void __cdecl w98sb_usc(u32 *ms) { *ms = tfx_clock_ms(&tx, *ms); }

/* A hook procedure as Windows 95 wants it (section 3): eight bytes before
 * its entry, a short jump over a jump through the variable VMM keeps the
 * previous handler in. The entry is the naked function's address + 8. */
__declspec(naked) static void grt_hook(void)    /* VTD_Get_Real_Time: -> EDX:EAX, everything else as it came */
{
    _asm {
        jmp     short body
        jmp     dword ptr grt_prev
    body:
        pushfd
        cli
        call    dword ptr grt_prev
        push    edx
        push    eax
        push    ecx
        lea     ecx, [esp + 4]
        push    ecx
        call    w98sb_grt
        add     esp, 4
        pop     ecx
        pop     eax
        pop     edx
        popfd
        ret
    }
}

__declspec(naked) static void usc_hook(void)    /* Update_System_Clock: ECX ms. With none left it is not called */
{
    _asm {
        jmp     short body
        jmp     dword ptr usc_prev
    body:
        pushfd
        cli
        push    eax
        push    edx
        push    ecx
        push    esp
        call    w98sb_usc
        add     esp, 4
        pop     ecx
        pop     edx
        pop     eax
        or      ecx, ecx
        jz      none
        popfd
        jmp     dword ptr usc_prev
    none:
        popfd
        ret
    }
}

/* Fault 0Dh of the VM with the focus (only its counts reach the chip): is
 * it an OUT of a control word for counter 0? Only looked at.
 * Client_Reg_Struc (section 3): EDX 14h, EAX 1Ch, EIP 24h, CS 28h. The
 * bytes are read only where the instruction can be: TFX_CODE_BYTES within
 * the code segment's limit (a program that jumped past it faults with any
 * EIP), and in V86 mode within the segment's 64 KB. */
u32 cpu_lsl(u32 sel);               /* the selector's limit, 0 when it has none */
#pragma aux cpu_lsl = 0x0F 0x03 0xC0 /* lsl eax, eax */ 0x74 0x02 /* jz +2 */ 0x33 0xC0 parm [eax] value [eax] modify exact [eax];

void __cdecl w98sb_gp(u32 vm, u32 crs, u32 pm)
{
    const u32 *r = (const u32 *)crs;
    u32 base, ip = r[0x24 / 4], cs = r[0x28 / 4] & 0xFFFFu, k;
    if (vm != fx.focus || vm == g.sys_vm) return;
    if (!pm) {
        if (!(r[CLIENT_EFLAGS / 4] & EFL_VM)) return;
        ip &= 0xFFFFu;
        if (!tfx_code_ok(ip, 0xFFFFu)) return;
        base = cs << 4;
    } else {
        if (!tfx_code_ok(ip, cpu_lsl(cs))) return;
        base = vmm_selector_map_flat(vm, cs, 0);
        if (base == 0xFFFFFFFFu) return;
    }
    k = (u32)tfx_out43((const u8 *)(base + ip), r[0x14 / 4], r[0x1C / 4]);
    if (!k) return;
    fx.cw = k == 1;
    if (k == 1) fx.cw_n++;
}

__declspec(naked) static void gpv_hook(void)    /* V86 fault 0Dh: EBX VM, EBP client registers */
{
    _asm {
        jmp     short body
        jmp     dword ptr gpv_prev
    body:
        cmp     dword ptr timer_on, 0
        jz      on
        pushfd
        pushad
        push    0
        push    ebp
        push    ebx
        call    w98sb_gp
        add     esp, 12
        popad
        popfd
    on:
        jmp     dword ptr gpv_prev
    }
}

__declspec(naked) static void gpp_hook(void)    /* the same of a protected-mode program */
{
    _asm {
        jmp     short body
        jmp     dword ptr gpp_prev
    body:
        cmp     dword ptr timer_on, 0
        jz      on
        pushfd
        pushad
        push    1
        push    ebp
        push    ebx
        call    w98sb_gp
        add     esp, 12
        popad
        popfd
    on:
        jmp     dword ptr gpp_prev
    }
}

/* The counter as VTD reads it: the latch command, two bytes. Interrupts off. */
static u32 pit_latch(void)
{
    u32 v;
    io_out8(0x43, 0x00);
    v = io_in8(0x40);
    return v | ((u32)io_in8(0x40) << 8);
}

/* VTD_Adjust_VM_Count: the count a VM has written (0: 65536) */
void __cdecl w98sb_avc(u32 count, u32 vm)
{
    u32 n = count & 0xFFFFu, f, c, c2, i, d = 4, cw;
    u64 t0;
    if (vm != fx.focus) return;
    cw = fx.cw;
    fx.cw = 0;
    if (!timer_on || !g.ready || vm == g.sys_vm) return;
    /* The program is at the timer's ports, in its own context, as at one of the card's: the card
       catches up here too. A game that sets the timer when its wait for the retrace is over (Epic
       Pinball) gets no tick during that wait and for a period after it: with this poll its sound
       comes in two pieces instead of one of 10 to 20 ms (docs/design.md section 14). */
    if (vm == g.owner) sb_poll(now_ticks());
    if (!n) return;
    if (n < FX_MIN) n = FX_MIN;
    if (!cw) { fx.alone++; fx_publish(); return; }      /* a count alone: VTD's way is the chip's */
    f = cpu_save_flags_cli();
    t0 = rdtsc();
    c = pit_latch();
    /* Near a period's end VTD keeps off the chip until the next has begun, and the count it wrote
       last is loaded first: ours would wait for that period's end (seen on a real PC, with a
       retrace wait of just one period). And a period that ends between our reading and our
       writing would spoil the sum. So wait for the start, at most FX_NEAR ticks, and act then. */
    if (c < FX_NEAR) {
        for (i = 0, c2 = c; i < 400u && c2 <= c; i++) { c = c2; c2 = pit_latch(); }
        if (c2 <= c) { fx.missed++; cpu_restore_flags(f); fx_publish(); return; }
        fx.waited++;
        t0 = rdtsc();
        c = pit_latch();
    }
    /* three port accesses to read the counter; the chip starts with the fifth after the latch
       command, 5/3 of that time later (about 3 us on a PC when the counter's rate is not known) */
    if (ck.ok) d = (u32)(((rdtsc() - t0) * W98SB_TICK_HZ) / ck.hz);
    io_out8(0x43, 0x34);
    io_out8(0x40, (u8)n);
    io_out8(0x40, (u8)(n >> 8));
    tfx_start(&tx, c - d * 5u / 3u, n);
    fx.starts++;
    cpu_restore_flags(f);
    fx_publish();
}

__declspec(naked) static void avc_hook(void)    /* VTD_Adjust_VM_Count: EAX count, EBX VM -> EAX */
{
    _asm {
        jmp     short body
        jmp     dword ptr avc_prev
    body:
        call    dword ptr avc_prev
        pushfd
        pushad
        push    ebx
        push    eax
        call    w98sb_avc
        add     esp, 8
        popad
        popfd
        ret
    }
}

/* 1: the function starts with the eight bytes VMM looks for */
static u32 hook_shape(const u8 *p, const u32 *prev)
{
    return p[0] == 0xEB && p[1] == 6 && p[2] == 0xFF && p[3] == 0x25 && *(const u32 *)(p + 4) == (u32)prev;
}

static u32 reg_read(const char *key, const char *value, void *buf, u32 size);

/* The fix rests on how one VTD keeps its books (section 15): Windows 98's,
 * VMM 4.10, whose VTD has 18 services, a bare return as VTD_Adjust_VM_Count
 * and a VTD_Get_Real_Time that begins as the one read does. Anything else,
 * another VxD's hook in front of those services included: no fix. */
static u32 timer_vtd_known(void)
{
    static const u8 grt[4] = { 0x56, 0x9C, 0x33, 0xD2 };
    const struct vxd_ddb *d = (const struct vxd_ddb *)vmm_get_ddb(5, NULL);
    const u8 *const *tab;
    u32 i;
    if ((vmm_get_vmm_version() & 0xFFFFu) != 0x040Au || !d || d->service_count != 18u || !d->service_table) return 0;
    tab = (const u8 *const *)d->service_table;
    if (*tab[9] != 0xC3) return 0;
    for (i = 0; i < 4; i++) if (tab[7][i] != grt[i]) return 0;
    return 1;
}

/* Device_Init: VTD is there (its init order comes before ours). All or
 * nothing: the shapes are checked first, and the hook that starts the chip
 * comes last, so that it never acts without the clock hooks. A fault hook
 * must be able to pass the fault on: VMM writes the handler before ours
 * into the variable (Windows 95 and later), and what the service returns is
 * taken where it did not. */
static void timer_start(void)
{
    char v[4] = { 0, 0, 0, 0 };
    u32 pm, e;
    fx.focus = g.sys_vm;
    if (reg_read(W98SB_REG_KEY, W98SB_REG_TIMERFIX, v, sizeof v - 1) && v[0] == '0' && !v[1]) {
        fx.why = W98SB_FIX_WHY_OFF;
        sbh_log("timer: the timer fix is switched off (TimerFix=0 in the registry): nothing hooked");
        return;
    }
    if (!timer_vtd_known()) {
        fx.why = W98SB_FIX_WHY_VERSION;
        sbh_log("timer: this is not the VTD of Windows 98 (VMM %x): no timer fix", vmm_get_vmm_version() & 0xFFFFu);
        return;
    }
    fx.why = W98SB_FIX_WHY_HOOK;
    if (!hook_shape((const u8 *)grt_hook, &grt_prev) || !hook_shape((const u8 *)usc_hook, &usc_prev) ||
        !hook_shape((const u8 *)avc_hook, &avc_prev) || !hook_shape((const u8 *)gpv_hook, &gpv_prev) ||
        !hook_shape((const u8 *)gpp_hook, &gpp_prev)) { sbh_log("timer: the hook procedures are not built right: nothing hooked"); return; }
    if (!vmm_hook_device_service(0x00050007u, (u32)grt_hook + 8) || !vmm_hook_device_service(0x000100C0u, (u32)usc_hook + 8)) {
        sbh_log("timer: VTD_Get_Real_Time or Update_System_Clock could not be hooked: no timer fix");
        return;
    }
    e = vmm_hook_v86_fault(0x0D, (void (*)(void))((u32)gpv_hook + 8));
    if (e != 0xFFFFFFFFu && !gpv_prev) gpv_prev = e;
    if (e == 0xFFFFFFFFu) { sbh_log("timer: fault 0Dh could not be hooked: no timer fix"); return; }
    if (!gpv_prev) sbh_log("timer: no handler of fault 0Dh before ours: DOS programs will stop at their first trapped port");
    e = vmm_hook_pm_fault(0x0D, (void (*)(void))((u32)gpp_hook + 8));
    if (e != 0xFFFFFFFFu && !gpp_prev) gpp_prev = e;
    pm = e != 0xFFFFFFFFu;
    if (pm && !gpp_prev) sbh_log("timer: no handler of protected-mode fault 0Dh before ours");
    if (!gpv_prev || (pm && !gpp_prev)) return;
    if (!vmm_hook_device_service(0x00050009u, (u32)avc_hook + 8)) {
        sbh_log("timer: VTD_Adjust_VM_Count could not be hooked: no timer fix");
        return;
    }
    fx.why = 0;
    fx.hooked = 1;
    timer_on = 1;
    sbh_log("timer: the timer fix is on%s", pm ? "" : " (not for protected-mode programs: their fault 0Dh could not be hooked)");
    fx_publish();
}


static void tick_body(void);

/* How long one of our handlers took, into a histogram of the shared memory
 * (<=10 us, 20, 50, 100, 200, 500, 1000, more): what W98SB takes of the DOS
 * program's time. Counted where the counter's rate is known. */
static void trace_time(u64 t0, volatile u32 *hist, volatile u32 *max)
{
    static const u16 lim[7] = { 10, 20, 50, 100, 200, 500, 1000 };
    u32 us, i;
    if (!ck.ok || !g_shm) return;
    us = (u32)(rdtsc() - t0) / ((u32)(ck.hz / 1000000u) + 1u);
    for (i = 0; i < 7 && us > lim[i]; i++) ;
    hist[i]++;
    if (us > *max) *max = us;
}

void __cdecl w98sb_tick(void)
{
    u64 t0;
    u32 d;
    if (!prof_on) {
        t0 = rdtsc();
        tick_body();
        if (g_shm) trace_time(t0, g_shm->trace.tick_hist, &g_shm->trace.tick_max);
        return;
    }
    t0 = rdtsc();
    prof_msr_publish();
    tick_body();
    d = (u32)(rdtsc() - t0);
    pf.tick_n++;
    pf.tick_cyc += d;
    if (d > pf.tick_max) pf.tick_max = d;
}

static void tick_body(void)
{
    u32 ms, now;
    int run;
    g.tick = 0;
    if (!g.ready) return;
    now = now_ticks();
    if (g_shm) {
        g_shm->stat_ticks++;
        ms = TICKS_US(now - g.last_tick) / 1000u;
        if (g.last_tick && ms > g_shm->stat_late_ms) g_shm->stat_late_ms = ms;
        g.last_tick = now | 1;
    }
    run = sb_poll(now);
    clk_compare(now, run);
    fx_publish();
    if (run) {
        g.idle = 0;
        /* how long does the program go without the CPU while its sound plays? (a count for the log) */
        if (g.owner && vmm_get_cur_vm_handle() != g.owner) {
            if (!dg.other_t) dg.other_t = now | 1;
            else if (now - dg.other_t > dg.other_max) dg.other_max = now - dg.other_t;
        } else dg.other_t = 0;
    } else { g.idle++; dg.other_t = 0; }
    irq_again(now);
    dsd_tick(now);                      /* after the poll: it judges the lead the poll left */
    ds_unlock();
    if (g.wait_pm) irq_wait_pm_check();
    if (g.idle < 2000 || g.wait_pm) { tick_arm(); return; }
    if (g.fast) { vtd_end_min_int_period(1); g.fast = 0; }     /* two seconds without a transfer */
    g.last_tick = 0;
}

/* ------------------------------------------------------------ I/O traps */
static void stats(void)
{
    u32 i;
    if (!g_shm) return;
    g_shm->stat_blocks = sb_stats.blocks;
    g_shm->stat_pcm_bytes = sb_stats.pcm_bytes;
    g_shm->stat_opl = sb_stats.opl;
    g_shm->stat_midi = sb_stats.midi;
    g_shm->stat_dma_stall = sb_stats.stall;
    g_shm->diag.late = sb_stats.late;
    for (i = 0; i < W98SB_DIAG_BUCKETS; i++) {
        g_shm->diag.ack_ms[i] = sb_stats.ack[i];
        g_shm->diag.dlv_ms[i] = dg.dlv[i];
        g_shm->diag.isr_ms[i] = dg.isr[i];
        g_shm->diag.def_ms[i] = dg.def[i];
    }
    g_shm->diag.coalesced = dg.coalesced;
    g_shm->diag.masked = dg.masked;
    g_shm->diag.higher = dg.higher;
    g_shm->diag.v86 = dg.v86;
    g_shm->diag.v86_pm = dg.v86_pm;
    g_shm->diag.deferred = dg.deferred;
    g_shm->diag.lower = dg.lower;
    g_shm->diag.pm_miss = dg.pm_miss;
    g_shm->diag.ack_idle = sb_stats.ack_idle;
    g_shm->irq_again = dg.again;
    g_shm->irq_held = dg.held;
    g_shm->irq_nested = dg.nested;
    g_shm->irq_iret_to = dg.iret_to;
    g_shm->irq_in_irq0 = dg.in_irq0;
    g_shm->card_held = sb_stats.held;
    g_shm->card_held_ms = (u32)(((u64)sb_stats.held_ticks * 1000u) / W98SB_TICK_HZ);
    g_shm->other_vm_ms = (u32)(((u64)dg.other_max * 1000u) / W98SB_TICK_HZ);
    prof_zero_check();
    if (prof_on) prof_publish();
}

static void owner_release(u32 now)
{
    u32 c;
    if (!g.owner) return;
    sb_stop(now);
    if (g.irq_mode == 1) vpicd_clear_int_request(g.irq_handle, g.owner);
    if (g.irq_event) { vmm_cancel_priority_vm_event(g.irq_event); g.irq_event = 0; }
    g.irq_pending = 0;
    g.irq_want = g.irq_held = g.in_isr = 0;
    dsd_forget();                       /* the next program starts with the lead it is given */
    g.wait_pm = 0;
    g.step = g.step_vm = 0;
    for (c = 0; c < 8; c++) {
        dma_unlock(&g.ch[c]);
        g.ch[c].have = g.ch[c].logged = g.ch[c].ff = 0;
        g.ch[c].latch = 0;
        g.ch[c].dirty = 1;
        g.ch[c].reg_addr = 0; g.ch[c].reg_cnt = 0; g.ch[c].page = 0;
    }
    g.owner = 0;
}

static u32 io_body(u32 vm, u32 port, u32 type, u32 data);

/* the profiling class of a trapped port */
static u32 io_class(u32 port)
{
    u32 r;
    if (port >= g.port && port < g.port + 0x10) {
        r = port - g.port;
        return r == 6 ? 0 : r == 0xA ? 1 : r == 0xC ? 2 : r == 0xE ? 3 : r == 0xF ? 4 : (r == 4 || r == 5) ? 5 : 6;
    }
    if (port >= 0x388 && port <= 0x38B) return 7;
    if (port == g.mpu || port == g.mpu + 1) return 8;
    return 9;
}

u32 __cdecl w98sb_io(u32 vm, u32 port, u32 type, u32 data)
{
    u64 t0;
    u32 v, d, c;
    if (vm == g.sys_vm || !g.ready) return io_body(vm, port, type, data);
    if (!prof_on) {
        t0 = rdtsc();
        v = io_body(vm, port, type, data);
        trace_time(t0, g_shm->trace.trap_hist, &g_shm->trace.trap_max);
        return v;
    }
    t0 = rdtsc();
    v = io_body(vm, port, type, data);
    d = (u32)(rdtsc() - t0);
    c = io_class(port);
    pf.io_n[c]++;
    pf.io_cyc[c] += d;
    if (d > pf.io_max) pf.io_max = d;
    return v;
}

static void irq_claim(void);

static u32 io_run, io_last;         /* the last port access came while a transfer ran, and when */

static u32 io_body(u32 vm, u32 port, u32 type, u32 data)
{
    int run;
    u32 now, v = 0xFF;
    u64 tp;
    int out = type == IO_BYTE_OUTPUT;
    if (vm == g.sys_vm || !g.ready) {   /* Windows itself: the real ports */
        if (out) { io_out8(port, (u8)data); return data; }
        return io_in8(port);
    }
    if (!g.irq_mode) irq_claim();       /* the first DOS program to touch the card: Windows' drivers have their IRQs */
    now = now_ticks();
    if (vm != g.owner) {
        owner_release(now);
        g.owner = vm;
        sbh_log("owner: VM %x", vm);
    }
    g_shm->stat_io++;
    if (prof_on) {
        tp = rdtsc();
        run = sb_poll(now);
        pf.poll_cyc += rdtsc() - tp;
    } else run = sb_poll(now);
    /* How evenly does the program get to its ports while it plays? A game reads the DMA count or the
       status many times a frame, so a time in which it did not run shows here, on either path. */
    if (run && io_run) {
        if (now - io_last > g_shm->trace.io_max) g_shm->trace.io_max = now - io_last;
        g_shm->trace.io_hist[clk_bucket(now - io_last)]++;
    }
    io_run = (u32)run; io_last = now;
    if (port == dma_port(g.dma, 0) || port == dma_port(g.dma, 1)) {
        v = dma_port_io(g.dma, port - dma_port(g.dma, 0), out, data, now);
    } else if (port == dma_port(g.hdma, 0) || port == dma_port(g.hdma, 1)) {
        v = dma_port_io(g.hdma, (port - dma_port(g.hdma, 0)) >> 1, out, data, now);
    } else if (port >= g.port && port < g.port + 0x10) {
        if (out) sb_write(port - g.port, (u8)data, now);
        else v = sb_read(port - g.port, now);
    } else if (port >= 0x388 && port <= 0x38B) {
        if (out) sb_opl_write(port - 0x388, (u8)data, now);
        else v = sb_opl_read(port - 0x388, now);
    } else if (port == g.mpu || port == g.mpu + 1) {
        if (out) sb_mpu_write(port - g.mpu, (u8)data, now);
        else v = sb_mpu_read(port - g.mpu, now);
    }
    irq_again(now);
    if (g.verbose > 1) sbh_log("io %s %x %x", out ? "out" : "in ", port, out ? (data & 0xFF) : v);
    stats();
    return out ? data : v;
}

/* ------------------------------------------------------------ initialisation */
static u32 trap_range(u32 first, u32 count)
{
    u32 i, ok = 0;
    for (i = 0; i < count; i++) {
        if (vmm_install_io_handler(first + i, io_entry)) ok++;
        else sbh_log("init: port %x has a handler already: not trapped", first + i);
    }
    return ok;
}

static void dma_claim(u32 chan)
{
    struct dma_chan *d = &g.ch[chan & 7];
    if (d->handle) return;
    d->handle = vdmad_virtualize_channel(chan, dma_notify_entry);
    if (!d->handle) sbh_log("init: VDMAD_Virtualize_Channel(%u) failed: the channel has an owner", chan);
}

static struct vpicd_irq_descriptor vid;

/* The IRQ is claimed when a DOS program first touches the card, not at
 * Device_Init: a sound card's own driver loads after the static VxDs and
 * virtualizes its IRQ, often without sharing. Claimed first, W98SB's shared
 * virtual IRQ makes that driver fail (the real card goes silent); claimed
 * later, W98SB shares with a driver that shares. When the IRQ's owner does
 * not share, W98SB leaves the IRQ alone and raises no interrupt (mode 3):
 * the log asks for another IRQ. Mode 2 (Simulate_Int) is an experiment,
 * used only with IrqMode=2 (docs/design.md section 5). */
static void irq_claim(void)
{
    g.irq_mode = 2;
    if (g.irq_mode_cfg != 2) {
        vid.irq_number = (u16)g.irq;
        vid.options = VPICD_OPT_CAN_SHARE;
        vid.hw_int_proc = (u32)irq_hw_entry;
        vid.virt_int_proc = (u32)irq_virt_entry;
        vid.eoi_proc = 0;       /* nothing to do at the VM's EOI: a request made meanwhile must survive it */
        vid.mask_change_proc = 0;
        vid.iret_proc = (u32)irq_iret_entry;        /* always: requests wait for the handler's IRET */
        vid.iret_time_out = 100;
        vid.hw_int_ref = 0;
        g.irq_handle = vpicd_virtualize_irq(&vid);
        if (g.irq_handle) g.irq_mode = 1;
        else {
            g.irq_mode = 3;
            sbh_log("irq: VPICD_Virtualize_IRQ(%u, can share) refused: another driver owns it", g.irq);
            sbh_log("irq: IRQ %u is taken by a driver that does not share it. Games get no interrupt: "
                    "choose another IRQ (Irq= in [W98SB], I in BLASTER, the game's setup)", g.irq);
        }
    }
    if (g.irq_mode != 3)
        sbh_log("irq: IRQ %u by %s", g.irq, g.irq_mode == 1 ? "VPICD virtual IRQ (shared)" : "Simulate_Int (IrqMode=2, experimental)");
    /* Mode 2 bypasses VPICD, so the VM's virtual PIC never shows the IRQ in
     * service. Games that read the in-service register to tell a spurious
     * IRQ 7 or 15 from a real one (DMX: Doom) then ignore every interrupt
     * (docs/design.md section 5). */
    if (g.irq_mode == 2 && (g.irq == 7 || g.irq == 15))
        sbh_log("irq: on IRQ %u some games (Doom) ignore these interrupts: they check the PIC for a spurious IRQ %u", g.irq, g.irq);
    if (g_shm) g_shm->irq_mode = g.irq_mode;
}

static u32 shm_alloc(void)
{
    u32 pages = (sizeof(struct w98sb_shm) + 4095u) >> 12, lin;
    lin = vmm_page_reserve(PR_SHARED, pages, PR_FIXED);
    if (lin == 0xFFFFFFFFu || !lin) { sbh_log("init: _PageReserve(shared, %u pages) failed", pages); return 0; }
    if (!vmm_page_commit(lin >> 12, pages, PD_FIXEDZERO, 0, PC_FIXED | PC_WRITEABLE | PC_USER)) {
        sbh_log("init: _PageCommit(%x, %u pages) failed", lin, pages);
        return 0;
    }
    g_shm = (struct w98sb_shm *)lin;
    g_shm->magic = W98SB_MAGIC;
    g_shm->version = W98SB_VERSION;
    g_shm->ring_bytes = W98SB_RING_BYTES;
    g_shm->diag.magic = W98SB_DIAG_MAGIC;
    g_shm->trace.magic = W98SB_TRACE_MAGIC;
    dsd_init(&g_shm->direct, g_shm->mixer);
    log_attach();
    return 1;
}

/* ------------------------------------------------------------ Device Manager
 * The installer makes a root device (Enum\Root\W98SB\0000) that Device
 * Manager shows and names it in the VxD's key (value Enum). The device
 * loads nothing itself (DevLoader *CONFIGMG): W98SB.VXD is static and asks
 * at Device_Init whether the device is still there and not disabled in the
 * current hardware profile (CSConfigFlags bit 0 disabled, bit 1 removed
 * from the profile). Device Manager asks for a restart after either. */
static u32 reg_read(const char *key, const char *value, void *buf, u32 size)
{
    u32 h, cb = size, r;
    if (vmm_reg_open_key(HKEY_LOCAL_MACHINE, key, &h)) return 0;
    r = vmm_reg_query_value_ex(h, value, 0, 0, buf, &cb);
    vmm_reg_close_key(h);
    return r ? 0 : cb;                  /* the bytes read, 0 when absent */
}

static char *str_add(char *d, char *end, const char *s)
{
    while (*s && d < end) *d++ = *s++;
    *d = 0;
    return d;
}

/* 1 when Device Manager switched W98SB off */
static u32 device_manager_off(void)
{
    char enm[64], cc[8], key[112], *p, *e = key + sizeof key - 1;
    u32 h, flags = 0, i;
    for (i = 0; i < sizeof enm; i++) enm[i] = 0;
    for (i = 0; i < sizeof cc; i++) cc[i] = 0;
    if (!reg_read("System\\CurrentControlSet\\Services\\VxD\\W98SB", "Enum", enm, sizeof enm - 1))
        return 0;                       /* installed by hand: no device */
    p = str_add(key, e, "Enum\\");
    str_add(p, e, enm);
    if (vmm_reg_open_key(HKEY_LOCAL_MACHINE, key, &h)) {
        sbh_log("init: removed in Device Manager (%s is gone): not loaded", key);
        return 1;
    }
    vmm_reg_close_key(h);
    if (!reg_read("System\\CurrentControlSet\\control\\IDConfigDB", "CurrentConfig", cc, sizeof cc - 1))
        return 0;
    p = str_add(key, e, "Config\\");
    p = str_add(p, e, cc);
    p = str_add(p, e, "\\Enum\\");
    str_add(p, e, enm);
    if (reg_read(key, "CSConfigFlags", &flags, sizeof flags) && (flags & 3)) {
        sbh_log("init: disabled in Device Manager (%s CSConfigFlags %x): not loaded", key, flags);
        return 1;
    }
    return 0;
}

static u32 device_init(void)
{
    struct sb_cfg cfg;
    u32 n;
    /* W98SB has no registered device ID, so VMM loads it once per mention:
     * a device= line left in SYSTEM.INI beside the registry's StaticVxD
     * loads two copies. The one whose DDB Get_DDB does not return fails
     * its Device_Init before claiming anything, and VMM removes it. */
    if (vmm_get_ddb(0, W98SB_DDB.name) != &W98SB_DDB) {
        sbh_log("init: another W98SB.VXD is loaded already (a device= line beside the registry?): this copy unloads");
        return 1;
    }
    if (device_manager_off()) return 1;
    g.sys_vm = vmm_get_sys_vm_handle();
    g.port = vmm_get_profile_hex_int(0x220, sect, "Port");
    g.irq = vmm_get_profile_decimal_int(5, sect, "Irq");
    g.dma = vmm_get_profile_decimal_int(1, sect, "Dma");
    g.hdma = vmm_get_profile_decimal_int(5, sect, "HDma");
    g.mpu = vmm_get_profile_hex_int(0x330, sect, "Mpu");
    g.irq_mode_cfg = vmm_get_profile_decimal_int(0, sect, "IrqMode");
    g.verbose = vmm_get_profile_decimal_int(0, sect, "Verbose");
    g.ev_flags = vmm_get_profile_hex_int(PEF_WAIT_FOR_STI | PEF_ALWAYS_SCHED, sect, "EvFlags");
    g.ev_boost = vmm_get_profile_hex_int(TIME_CRITICAL_BOOST, sect, "EvBoost");
    g.prof_iret = vmm_get_profile_decimal_int(0, sect, "Prof");
    ck.cfg = vmm_get_profile_decimal_int(1, sect, "Clock");
    g.pm_flags = vmm_get_profile_hex_int(PEF_WAIT_IN_PM | PEF_TIME_OUT, sect, "PmWait");
    sbh_log("W98SB.VXD " W98SB_VERSION_STR ": A%x I%u D%u H%u P%x, IrqMode %u, sys VM %x", g.port, g.irq,
            g.dma, g.hdma, g.mpu, g.irq_mode_cfg, g.sys_vm);
    if (g.dma > 3 || g.hdma > 7 || g.irq > 15) { sbh_log("init: bad configuration, not loaded"); return 0; }
    if (!shm_alloc()) return 0;         /* stay loaded, emulate nothing */
    g_shm->cfg_port = g.port; g_shm->cfg_irq = g.irq; g_shm->cfg_dma = g.dma;
    g_shm->cfg_hdma = g.hdma; g_shm->cfg_mpu = g.mpu;
    cfg.irq = g.irq; cfg.dma = g.dma; cfg.hdma = g.hdma;
    sb_init(&cfg, g_shm->mixer);
    n = trap_range(g.port, 0x10);
    n += trap_range(0x388, 4);
    n += trap_range(g.mpu, 2);
    dma_claim(g.dma);
    dma_claim(g.hdma);
    step_prev = vmm_hook_v86_fault(1, step_entry);
    if (step_prev == 0xFFFFFFFFu) sbh_log("init: Hook_V86_Fault(1) failed: short blocks end within the command");
    g.irq_mode = 0;                     /* claimed at the first DOS access (irq_claim) */
    timer_start();
    g.ready = 1;
    sbh_log("init: %u of 22 ports trapped, DMA handles %x %x, shared memory at %x", n, g.ch[g.dma].handle,
            g.ch[g.hdma & 7].handle, (u32)g_shm);
    return 0;
}

static u32 ioctl(struct dioc_params *p)
{
    struct w98sb_info *info;
    switch (p->io_control_code) {
    case DIOC_OPEN:
        return 0;
    case DIOC_CLOSEHANDLE:              /* also when the helper dies: Windows closes its handles. The buffer may be
                                           gone already, so nothing more is written, not even silence */
        if (g.ds_pages && p->process_tag == g.ds_proc) ds_detach(W98SB_DS_WHY_CLOSED, 0);
        return 0;
    case W98SB_IOCTL_DS_ATTACH:
        if (!g_shm || !p->in_buf || p->in_size < W98SB_DS_ATTACH_MIN || !p->out_buf || p->out_size < 4)
            return ERROR_INVALID_PARAMETER;
        *(u32 *)p->out_buf = ds_attach((const struct w98sb_ds_attach *)p->in_buf, p->in_size, p->process_tag);
        if (p->bytes_returned) *(u32 *)p->bytes_returned = 4;
        return 0;
    case W98SB_IOCTL_DS_DETACH:         /* in: u32, nonzero: the buffer may be gone (lost), do not clear it */
        if (g_shm) ds_detach(W98SB_DS_WHY_HELPER, !(p->in_buf && p->in_size >= 4 && *(const u32 *)p->in_buf));
        return 0;
    case W98SB_IOCTL_DS_TIME:
        if (!p->out_buf || p->out_size < 4) return ERROR_INVALID_PARAMETER;
        *(u32 *)p->out_buf = now_ticks();
        if (p->bytes_returned) *(u32 *)p->bytes_returned = 4;
        return 0;
    case W98SB_IOCTL_DS_PAIR:
        if (!g_shm || !p->in_buf || p->in_size < sizeof(struct w98sb_ds_pair)) return ERROR_INVALID_PARAMETER;
        dsd_pair(((const struct w98sb_ds_pair *)p->in_buf)->time, ((const struct w98sb_ds_pair *)p->in_buf)->play,
                 ((const struct w98sb_ds_pair *)p->in_buf)->write, now_ticks());
        return 0;
    case W98SB_IOCTL_TIMERFIX:          /* in: u32, the Settings page's switch. It acts where the hooks are (timer_start) */
        if (!p->in_buf || p->in_size < 4) return ERROR_INVALID_PARAMETER;
        if (fx.hooked && timer_on != (*(const u32 *)p->in_buf != 0))
            sbh_log("timer: the timer fix is switched %s (the Settings page's switch)", timer_on ? "off" : "on");
        timer_on = fx.hooked && *(const u32 *)p->in_buf;
        fx.cw = 0;
        fx_publish();
        return 0;
    case W98SB_IOCTL_INFO:
        if (!p->out_buf || p->out_size < sizeof *info) return ERROR_INVALID_PARAMETER;
        info = (struct w98sb_info *)p->out_buf;
        info->version = W98SB_VERSION;
        info->shm = (u32)g_shm;
        info->shm_bytes = sizeof(struct w98sb_shm);
        info->ring_bytes = W98SB_RING_BYTES;
        if (p->bytes_returned) *(u32 *)p->bytes_returned = sizeof *info;
        return 0;
    default:
        return ERROR_NOT_SUPPORTED;
    }
}

u32 __cdecl w98sb_control(u32 msg, u32 vm, u32 esi, u32 edx)
{
    /* Whose count VTD writes to the timer chip (the timer fix): the VM with the focus, set for all devices or for
       the keyboard's, and the System VM again when that VM is suspended or ends (VTD's rule, section 15). */
    if (msg == SET_DEVICE_FOCUS && (!edx || edx == VKD_DEVICE_ID) && fx.focus != vm) { fx.focus = vm; fx.cw = 0; }
    if ((msg == VM_SUSPEND || msg == VM_NOT_EXECUTEABLE) && vm == fx.focus) { fx.focus = g.sys_vm; fx.cw = 0; }
    switch (msg) {
    case DEVICE_INIT:
        return device_init();
    case INIT_COMPLETE:
        if (g.ready) {
            dma_ports_take(g.dma);
            if (g.hdma != g.dma) dma_ports_take(g.hdma);
            clk_start();
        }
        return 0;
    case VM_NOT_EXECUTEABLE:
        if (vm == g.service_vm) {           /* it ended inside its handler: the IRET never comes */
            sbh_log("irq: VM %x ends inside its interrupt handler", vm);
            g.in_service = g.irq_pending = g.service_vm = g.boosted = 0;
        }
        if (g.ready && vm == g.owner) { sbh_log("owner: VM %x ends", vm); owner_release(now_ticks()); }
        return 0;
    case SYSTEM_EXIT:
        if (g_shm) ds_detach(W98SB_DS_WHY_EXIT, 0);
        g.ready = 0;
        if (g.tick) { vmm_cancel_time_out(g.tick); g.tick = 0; }
        if (ck.cal_to) { vmm_cancel_time_out(ck.cal_to); ck.cal_to = 0; }
        if (g.fast) { vtd_end_min_int_period(1); g.fast = 0; }
        return 0;
    case W32_DEVICEIOCONTROL:
        return ioctl((struct dioc_params *)esi);
    default:
        return 0;
    }
}

/* ------------------------------------------------------------ entries from VMM
 * Register interfaces turned into __cdecl calls. */

/* control procedure: EAX message, EBX VM, ESI message data; carry = failure */
__declspec(naked) static void vxd_control(void)
{
    _asm {
        push    ecx
        push    edx
        push    edx
        push    esi
        push    ebx
        push    eax
        call    w98sb_control
        add     esp, 16
        pop     edx
        pop     ecx
        cmp     eax, 1
        cmc
        ret
    }
}

/* I/O trap: EAX data, EBX VM, ECX type, EDX port, EBP client registers.
 * Anything but a plain byte access goes to Simulate_IO (VMM 0094h, jump
 * form), which breaks it into byte accesses and calls us again. */
__declspec(naked) static void io_entry(void)
{
    _asm {
        test    ecx, 0FFFFFFFBh
        jnz     complex
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        push    eax
        push    ecx
        push    edx
        push    ebx
        call    w98sb_io
        add     esp, 16
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
    complex:
        int     20h
        dw      8094h
        dw      0001h
    }
}

__declspec(naked) static void tick_entry(void)
{
    _asm {
        pushad
        call    w98sb_tick
        popad
        ret
    }
}

__declspec(naked) static void cal_entry(void)
{
    _asm {
        pushad
        call    w98sb_cal
        popad
        ret
    }
}

/* VDMAD: EAX DMA handle, EBX VM */
__declspec(naked) static void dma_notify_entry(void)
{
    _asm {
        pushad
        push    ebx
        push    eax
        call    w98sb_dma_notify
        add     esp, 8
        popad
        ret
    }
}

/* VPICD hardware interrupt procedure: the line's physical interrupts are
 * never ours; carry set passes them to the IRQ's other owners. */
__declspec(naked) static void irq_hw_entry(void)
{
    _asm {
        stc
        ret
    }
}

/* VPICD: EAX IRQ handle, EBX VM */
__declspec(naked) static void irq_virt_entry(void)
{
    _asm {
        pushad
        push    ebx
        push    eax
        call    w98sb_irq_virt
        add     esp, 8
        popad
        ret
    }
}

/* VPICD IRET procedure: EAX IRQ handle, EBX VM, carry set when the time-out ran out */
__declspec(naked) static void irq_iret_entry(void)
{
    _asm {
        pushad
        setc    cl
        movzx   ecx, cl
        push    ecx
        push    ebx
        push    eax
        call    w98sb_irq_iret
        add     esp, 12
        popad
        ret
    }
}

/* V86 fault 1 (debug exception): EBX VM, EBP client registers. Handled: a
 * near return. Not ours: on to the previous handler, every register as it came. */
__declspec(naked) static void step_entry(void)
{
    _asm {
        pushad
        push    ebp
        push    ebx
        call    w98sb_step
        add     esp, 8
        or      eax, eax
        popad
        jz      pass
        ret
    pass:
        cmp     dword ptr step_prev, 0
        jz      none
        jmp     dword ptr step_prev
    none:
        ret
    }
}

/* priority VM event: EBX VM, EDX reference, EBP client registers */
__declspec(naked) static void irq_event_entry(void)
{
    _asm {
        pushad
        push    ebp
        push    ebx
        call    w98sb_irq_event
        add     esp, 8
        popad
        ret
    }
}

/* Call_When_VM_Returns callback: EBX VM, EDX reference, EBP client
 * registers, carry set on the time-out */
__declspec(naked) static void irq_ret_entry(void)
{
    _asm {
        pushad
        sbb     eax, eax
        push    eax
        push    ebx
        call    w98sb_irq_returned
        add     esp, 8
        popad
        ret
    }
}
