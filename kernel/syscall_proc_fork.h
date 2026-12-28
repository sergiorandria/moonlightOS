/*
 * syscall_proc_fork.h - FORK INVOKE operation.
 *
 * Verbatim split from syscall_proc.c; included only by
 * syscall_proc.c inside the INVOKE switch. Not standalone: shares
 * thread table, capability state and loader helpers in this TU.
 */
#ifndef SYSCALL_PROC_FORK_H
#define SYSCALL_PROC_FORK_H

    case V2_INV_FORK: {
        /* FORK (no args):
         * Create a child thread with a COW copy of the parent's
         * VSpace and caps. The caps model keeps full rights on
         * both sides (it stays the authority); only the hardware
         * PTEs lose W (see v2_cow_write_protect), so the first
         * store to a shared page faults and the handler breaks
         * the share for the faulting thread only.
         * Returns child tid to parent, 0 to child.
         * FAIL CLOSED: any error -> V2_ERR_INVALID/V2_ERR_OVERFLOW. */
        int child = -1;
        for (int t = 0; t < NTHREADS; t++)
        { /* bound: NTHREADS */
            /* deferred-C: T_DEAD is distinct; state alone frees the slot */
            if (threads[t].state == T_DEAD)
            {
                child = t;
                break;
            }
        }
        if (child < 0)
        {
            rc = V2_ERR_OVERFLOW;
            break;
        }
        /* The child inherits the parent's qube (same reason as
         * SPAWN above: a recycled T_DEAD slot must not keep a
         * cleared (0) or stale label). Set before any failure
         * break below. */
        qube_of[child] = qube_of[cur];
        /* Reclaim the slot's previous life first (same leak as
         * SPAWN-reuse had: overwriting caps/vm orphans frames).
         * Shared frames are spared by teardown_owned. */
        {
            unsigned long fork_frames[V2_VPN_SLOTS + V2_CAP_SLOTS];
            int fork_n = 0;
            for (int i = 0; i < V2_VPN_SLOTS; i++)
            {
                if (caps.vm[child][i].valid)
                    fork_frames[fork_n++] = caps.vm[child][i].frame;
            }
            for (int s = 0; s < V2_CAP_SLOTS; s++)
            {
                if (caps.caps[child][s].valid && !caps.caps[child][s].root)
                    fork_frames[fork_n++] = caps.caps[child][s].obj;
            }
            for (int i = 0; i < fork_n; i++)
                frame_teardown_owned((unsigned long)child, fork_frames[i]);
        }
        /* Copy parent's caps table. The child must not inherit
         * allocator authority: root bits stay with the parent. */
        for (int s = 0; s < V2_CAP_SLOTS; s++)
        {
            caps.caps[child][s] = caps.caps[cur][s];
            caps.caps[child][s].root = 0;
        }
        /* Copy parent's mappings verbatim (rights intact: the
         * model is the COW authority, not a rights bit). */
        for (int i = 0; i < V2_VPN_SLOTS; i++)
            caps.vm[child][i] = caps.vm[cur][i];
        /* Build child tables, install the shared mappings, then
         * write-protect both sides in hardware. */
        unsigned long child_root = build_child_vspace((unsigned long)cur, (unsigned long)child);
        if (!child_root)
        {
            rc = V2_ERR_OVERFLOW;
            break;
        }
        threads[child].vspace_root_ppn = child_root;
        for (int i = 0; i < V2_VPN_SLOTS; i++)
        {
            if (caps.vm[child][i].valid)
                v2_pte_install((unsigned long)child, caps.vm[child][i].vpn, caps.vm[child][i].frame,
                               caps.vm[child][i].rights);
        }
        v2_cow_write_protect((unsigned long)cur, (unsigned long)child);
        /* Fresh IPC/notify state for the new life. */
        threads[child].ipc_ptr = 0;
        threads[child].ipc_cap = 0;
        threads[child].notify = 0;
        threads[child].wait_kind = V2_WK_NONE;
        threads[child].state = T_RUNNABLE;
        /* Resume the child at the parent's post-ecall PC. Dispatch already
         * advanced threads[cur].sepc past the ecall (syscall.c INVOKE
         * dispatch), so the child's sepc is that value VERBATIM: the old
         * `+ 4` made the child skip a further instruction on return. */
        threads[child].sepc = threads[cur].sepc;
        /* Copy registers (parent's a0..a7, sp, etc.) */
        for (int r = 0; r < 32; r++)
            threads[child].regs[r] = threads[cur].regs[r];
        /* R1.1: the child runs on its OWN private stack, so its sp must be
         * its own window, not the parent's. Set AFTER the copy (the copy
         * would otherwise clobber it). */
        threads[child].regs[2] = u_sp[child];
        threads[child].regs[10] = 0;   /* child returns 0 in a0 */
        threads[child].regs[11] = cur; /* child gets parent tid in a1 */
        rc = child;                    /* parent returns child tid in a0 */
        break;
    }

#endif /* SYSCALL_PROC_FORK_H */
