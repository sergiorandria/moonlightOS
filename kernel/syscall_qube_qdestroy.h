/*
 * syscall_qube_qdestroy.h - QDESTROY INVOKE operation.
 *
 * Verbatim split from syscall_qube.c; included only by
 * syscall_qube.c in the kernel single-TU build. Not standalone:
 * shares thread and qube state defined in this TU.
 */
#ifndef SYSCALL_QUBE_QDESTROY_H
#define SYSCALL_QUBE_QDESTROY_H

    case V2_INV_QDESTROY: {
        /* QDESTROY (a1=label, a2/a3 reserved=0): park every thread
         * in the qube, drop their queued IPC, revoke-drain their
         * caps + clear hardware PTEs, reclaim unshared frames, and
         * revoke their device authority (R1.3): unbind each dying
         * tid's IRQ routes + disable their PLIC lines, and clear
         * their device leaves. Label 0 (base system) can never be
         * destroyed. FAIL CLOSED.
         * POLICY: destroy requires membership or admin capability.
         * The caller must run in the target qube, or hold any QX cap
         * (same gate as cross-qube IPC in sys_send). Without this, any
         * thread could park every thread of vault/cryptblk/gui qubes.
         * - Live BLOCKED survivors stay blocked: a live SENDer queued
         *   for a dead waiter (or RECV waiter for dead senders) keeps
         *   T_BLOCKED with its queue entry intact. Waking them with
         *   an error would break open-ended rendezvous (a future
         *   peer may still arrive), so park-forever is the policy
         *   until timeouts/cancellation land. */
        unsigned long label = (unsigned long)a1;
        int found = 0;
        if (!(a2 == 0 && a3 == 0))
        {
            rc = V2_ERR_INVALID;
            break;
        }
        if (label == 0 || label >= (unsigned long)V2_QUBES_MAX)
        {
            rc = V2_ERR_INVALID;
            break;
        }
        if (qube_of[cur] != (uint8_t)label && !qube_has_qx((unsigned long)cur))
        {
            rc = V2_ERR_INVALID;
            break;
        }
        for (int t = 0; t < NTHREADS; t++)
        { /* bound: NTHREADS */
            if (qube_of[t] == (uint8_t)label)
                found = 1;
        }
        if (!found)
        {
            rc = V2_ERR_INVALID;
            break;
        }
        /* Drop queued IPC entries owned by the qube (compact both
         * queues in place; other qubes' entries are preserved). */
        {
            for (int e = 0; e < V2_NEP; e++)
            { /* bound: V2_NEP (11) */
                v2_ep_t *ep = &eps[e];
                int w = 0;
                for (int i = 0; i < ep->send_len; i++)
                { /* bound: V2_IPC_Q */
                    int idx = (ep->send_head + i) % V2_IPC_Q;
                    unsigned long s = ep->sendq[idx].sender;
                    if (s < (unsigned long)NTHREADS && qube_of[s] == (uint8_t)label)
                        continue; /* drop: sender dies below */
                    if (w != i)
                    {
                        int dst = (ep->send_head + w) % V2_IPC_Q;
                        ep->sendq[dst] = ep->sendq[idx];
                    }
                    w++;
                }
                ep->send_len = w;
                w = 0;
                for (int i = 0; i < ep->recv_len; i++)
                { /* bound: V2_IPC_Q */
                    int idx = (ep->recv_head + i) % V2_IPC_Q;
                    unsigned long tid = ep->recvq[idx];
                    if (tid < (unsigned long)NTHREADS && qube_of[tid] == (uint8_t)label)
                        continue; /* drop: waiter dies below */
                    if (w != i)
                    {
                        int dst = (ep->recv_head + w) % V2_IPC_Q;
                        ep->recvq[dst] = ep->recvq[idx];
                    }
                    w++;
                }
                ep->recv_len = w;
            }
        }
        /* Tear down each dying thread via frame_teardown_owned:
         * SHARED frames (COW sibling in a live qube) lose only the
         * dead side — the old code called v2_revoke per slot,
         * which is system-wide and destroyed live siblings'
         * mappings before the live-check could see them (then freed
         * under their stale PTEs). UNSHARED frames are fully
         * revoked + scrubbed + freed (no QCREATE/QDESTROY pool
         * leak). Dead co-owners resolve by processing order. The
         * teardown body lives in v2_tid_reclaim(), shared with the
         * R1.5 fatal-fault path. */
        for (int t = 0; t < NTHREADS; t++)
        { /* bound: NTHREADS */
            if (qube_of[t] != (uint8_t)label)
                continue;
            (void)v2_tid_reclaim((unsigned long)t);
        }
        v2_sfence_all();
        kputs("QUB: qube");
        kputdec(label);
        kputs(" dead\n");
        rc = V2_OK;
        break;
    }

#endif /* SYSCALL_QUBE_QDESTROY_H */
