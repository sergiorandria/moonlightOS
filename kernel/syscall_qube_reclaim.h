/*
 * syscall_qube_reclaim.h - full per-tid teardown shared by destroy and fatal faults.
 *
 * Verbatim split from syscall_qube.c; included only by
 * syscall_qube.c in the kernel single-TU build. Not standalone:
 * shares thread and qube state defined in this TU.
 */
#ifndef SYSCALL_QUBE_RECLAIM_H
#define SYSCALL_QUBE_RECLAIM_H

/* v2_tid_reclaim: the full per-tid teardown (R1.5). Drops every frame the
 * tid names (shared frames are spared by frame_teardown_owned), clears its
 * hardware PTEs, revokes its device authority (every IRQ route it owns +
 * the PLIC line + its device leaves), and marks the slot T_DEAD so a later
 * SPAWN/FORK/QCREATE can reuse it. This is the one home for the teardown
 * QDESTROY used inline and the fatal-fault path now needs: without it a
 * fatal fault only parked the offender, leaking its frames and caps until
 * something else reused the slot (~10 faults exhausted the 128-frame pool).
 * Fail closed: a bad tid is a no-op returning 0. Returns the number of
 * frames named/reclaimed. */
unsigned long v2_tid_reclaim(unsigned long t)
{
    unsigned long frames[V2_VPN_SLOTS + V2_CAP_SLOTS];
    int n, i;
    if (t >= (unsigned long)NTHREADS)
        return 0;
    n = v2_frames_of_tid(&caps, t, frames, (int)(V2_VPN_SLOTS + V2_CAP_SLOTS));
    for (i = 0; i < n; i++) /* bound: V2_VPN_SLOTS + V2_CAP_SLOTS */
        frame_teardown_owned(t, frames[i]);
    for (i = 0; i < V2_VPN_SLOTS; i++) /* bound: V2_VPN_SLOTS */
        v2_pte_clear(t, (unsigned long)i);
    (void)irq_release_tid((int)t);
    vm_clear_device_leaves((int)t);
    /* R2.5: a dead waiter must not leave a wait-for edge behind, or the
     * cycle scanner would treat a freed tid as a live participant. */
    ipc_deadlock_wait_end((int)t);
    threads[t].state = T_DEAD;
    threads[t].wait_kind = V2_WK_NONE;
    threads[t].ipc_ptr = 0;
    threads[t].ipc_cap = 0;
    threads[t].notify = 0;
    threads[t].sig_pending = 0;
    threads[t].sig_ignored = 0;
    threads[t].sig_stopped = 0;
    threads[t].grnd_pending = 0;
    threads[t].grnd_inflight = 0;
    threads[t].personality = 0;
    qube_of[t] = 0;
    v2_sfence_all();
    return (unsigned long)n;
}

#endif /* SYSCALL_QUBE_RECLAIM_H */
