/*
 * syscall_info_fill.h - snapshot header, per-task, tail and IPC queue fill.
 *
 * Verbatim split from syscall_info.c; included only by syscall_info.c in the kernel single-TU build. Not standalone: shares snapshot buffer from syscall_info_snapshot.h.
 */
#ifndef SYSCALL_INFO_FILL_H
#define SYSCALL_INFO_FILL_H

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

#endif /* SYSCALL_INFO_FILL_H */
