/* syscall_info.c - V2_INV_SYSINFO: one read-only kernel state snapshot.
 *
 * Split out of syscall.c (one file per INVOKE operation class, like
 * syscall_cap/mem/proc/qube). The snapshot is the honest replacement for
 * the shell's fabricated ps/mem/ipc tables (production-readiness S4/R4.2).
 *
 * Access policy: V2_T_INIT only. The snapshot exposes thread PCs, qube
 * labels and per-thread resource counts, which are not public information;
 * the shell is the machine's init and the only consumer. Everyone else
 * gets V2_ERR_INVALID, exactly like an unknown op.
 */
#include <stdint.h>

#include "ipc.h"
#include "kinternal.h"
#include "supervise.h"
#include "kernel_monitor.h"
#include "sysinfo.h"

/* The snapshot is a fixed 1.1 KiB: keep it in kernel BSS rather than on the
 * 4 KiB trap stack that also carries the whole syscall path (K9). Only
 * V2_T_INIT may call, and the kernel is single-hart here, so one buffer
 * cannot be observed half-written. */
static v2_sysinfo_t sysinfo_snapshot;

static uint64_t sysinfo_frames_free(void)
{
    uint64_t n = 0;
    for (int f = 0; f < V2_FRAME_TOTAL; f++) /* bound: V2_FRAME_TOTAL */
    {
        if (frame_bitmap[f])
            n++;
    }
    return n;
}

static void sysinfo_fill(void)
{
    v2_sysinfo_t *out = &sysinfo_snapshot;
    const kernel_global_stats_t *gs = kernel_monitor_get_global_stats();
    uint64_t send_queued = 0;
    uint64_t recv_waiting = 0;
    int t;

    out->magic = V2_SYSINFO_MAGIC;
    out->version = V2_SYSINFO_VERSION;
    out->uptime_ticks = gs ? gs->uptime_ticks : 0;
    out->uptime_ms = gs ? gs->uptime_ms : 0;
    out->frames_total = V2_FRAME_TOTAL;
    out->frames_free = sysinfo_frames_free();
    out->threads_total = NTHREADS;
    out->endpoints_total = V2_NEP;
    /* reserved[] stays zero (BSS; never written by this function). */

    for (t = 0; t < NTHREADS; t++) /* bound: NTHREADS */
    {
        v2_sysinfo_task_t *st = &out->task[t];
        /* The snapshot lives across calls, so every slot is cleared before
         * it is filled. Without this the counted fields (caps_used,
         * frames_used) would report 2x, 3x, ... the real usage on each
         * later ps/mem, and a stale reserved value would survive too.
         * (Explicit stores, not a compound literal: this TU is freestanding
         * and a structure assignment emits an unresolved memset.) */
        st->state = (uint64_t)(uint32_t)threads[t].state;
        st->wait_kind = (uint64_t)(uint32_t)threads[t].wait_kind;
        st->sepc = threads[t].sepc;
        st->qube = qube_of[t];
        st->notify = threads[t].notify;
        st->caps_used = 0;
        st->frames_used = 0;
        st->reserved = 0;
        for (int s = 0; s < V2_CAP_SLOTS; s++) /* bound: V2_CAP_SLOTS */
        {
            if (caps.caps[t][s].valid)
                st->caps_used++;
        }
        for (int v = 0; v < V2_VPN_SLOTS; v++) /* bound: V2_VPN_SLOTS */
        {
            if (caps.vm[t][v].valid)
                st->frames_used++;
        }
        if (threads[t].state == T_BLOCKED && threads[t].wait_kind == V2_WK_RECV)
            recv_waiting++;
    }
    /* Slots above NTHREADS are zeroed by BSS; make that explicit so a
     * future NTHREADS change cannot expose stale bytes from an earlier
     * snapshot in the unused tail. */
    for (t = NTHREADS; t < V2_SYSINFO_TASKS; t++) /* bound: V2_SYSINFO_TASKS */
    {
        out->task[t].state = 0;
        out->task[t].wait_kind = 0;
        out->task[t].sepc = 0;
        out->task[t].qube = 0;
        out->task[t].caps_used = 0;
        out->task[t].frames_used = 0;
        out->task[t].notify = 0;
        out->task[t].reserved = 0;
    }
    for (int i = 0; i < V2_NEP; i++) /* bound: V2_NEP */
        send_queued += (uint64_t)eps[i].send_len;
    out->ipc_send_queued = send_queued;
    out->ipc_recv_waiting = recv_waiting;
}

int syscall_info_handles(uint64_t op)
{
    return op == V2_INV_SYSINFO || op == V2_INV_SELF || op == V2_INV_TIMEBASE || op == V2_INV_KLOG ||
           op == V2_INV_RESPAWN;
}

/* Snapshot staging for V2_INV_KLOG (8 KiB BSS, never on the trap stack). */
static char klog_snapshot[8192];

long syscall_info_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3)
{
    (void)a3; /* reserved */
    /* SELF: the caller's tid, which is also the only endpoint RECV will
     * accept for it. A spawned compartment cannot learn its slot number
     * any other way (SPAWN's return value goes to the spawner), and the
     * display server's client ABI needs it to address input events. */
    if (op == V2_INV_SELF)
    {
        if (a1 != 0 || a2 != 0)
            return V2_ERR_INVALID;
        return (long)cur;
    }
    /* TIMEBASE: rdtime Hz for deadline scaling. Not info-disclosive
     * (the DTB is firmware-public), so unlike SYSINFO every tid may
     * call it; services cache the answer instead of assuming 10 MHz. */
    if (op == V2_INV_TIMEBASE)
    {
        if (a1 != 0 || a2 != 0)
            return V2_ERR_INVALID;
        return (long)v2_tick_hz();
    }
    /* RESPAWN: init-driven reclaim+respawn of a supervised service.
     * Same budget/eligibility as the fault and park-exit hooks
     * (elf_loader.c); exists so supervision is exercisable live
     * (shell `respawn <tid>`) instead of only on a real fault. */
    if (op == V2_INV_RESPAWN)
    {
        unsigned tid;
        if (cur != V2_T_INIT)
            return V2_ERR_INVALID;
        tid = (unsigned)a1;
        if (a1 < 0 || a1 >= (long)NTHREADS)
            return V2_ERR_INVALID;
        if (!v2_respawn_eligible(tid))
        {
            kputs("[supervise] tid=");
            kputdec((unsigned long)tid);
            kputs(" not supervised\n");
            return V2_ERR_INVALID;
        }
        (void)v2_tid_reclaim((unsigned long)tid);
        return elf_loader_respawn(tid) ? 0 : V2_ERR_OVERFLOW;
    }
    /* KLOG: drain the kernel log ring (console.c) into the caller's
     * frame-window buffer. tid1 only, like SYSINFO: boot/fault history
     * is init's business. cap must be a whole-word multiple <= ring. */
    if (op == V2_INV_KLOG)
    {
        unsigned long n;
        if (cur != V2_T_INIT)
            return V2_ERR_INVALID;
        if (a2 == 0 || (a2 % 8u) != 0 || a2 > (uint64_t)sizeof(klog_snapshot))
            return V2_ERR_INVALID;
        if (!v2_u_range_ok((uintptr_t)a1, (unsigned long)(a2 / 8u)))
            return V2_ERR_INVALID;
        n = klog_ring_snapshot(klog_snapshot, (unsigned long)a2);
        for (unsigned long i = n; i < (unsigned long)a2; i++) /* bound: a2 <= 8192 */
            klog_snapshot[i] = 0;
        u_copy_out((uintptr_t)a1, (const uint64_t *)klog_snapshot, (unsigned long)(a2 / 8u));
        return (long)n;
    }
    if (op != V2_INV_SYSINFO)
        return V2_ERR_INVALID;
    if (cur != V2_T_INIT)
        return V2_ERR_INVALID;
    /* Exact-size handshake: a caller built against another version gets
     * INVALID instead of a silently truncated/reinterpreted snapshot. */
    if (a2 != (uint64_t)sizeof(v2_sysinfo_t))
        return V2_ERR_INVALID;
    if (!v2_u_range_ok((uintptr_t)a1, (unsigned long)(sizeof(v2_sysinfo_t) / 8)))
        return V2_ERR_INVALID;

    sysinfo_fill();
    u_copy_out((uintptr_t)a1, (const uint64_t *)&sysinfo_snapshot,
               (unsigned long)(sizeof(v2_sysinfo_t) / 8));
    return (long)sizeof(v2_sysinfo_t);
}
