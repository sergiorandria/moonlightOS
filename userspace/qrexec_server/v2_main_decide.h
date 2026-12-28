/*
 * v2_main_decide.h - AdminVM decide handling and approved delivery.
 *
 * Verbatim split from qrexec_server/v2_main.c; included only inside the qrexec_main service loop. Not standalone: uses loop locals.
 */
#ifndef QREXEC_DECIDE_H
#define QREXEC_DECIDE_H

        if (buf[0] == (uint64_t)T_DECIDE) {
            /* Decide path: re-check the pinned hash, then deliver.
             * The decider is not waiting, so no reply is sent. */
            if (n >= 4) {
                unsigned long idx = (unsigned long)buf[1];
                int approve = buf[2] ? 1 : 0;
                uint64_t h = buf[3];
                if (idx < pol.npending && idx < (unsigned long)V2_PENDING_MAX &&
                    pol.pending[idx].hash == h) {
                    unsigned long rpc = pol.pending[idx].rpc;
                    unsigned long a0 = pol.pending[idx].arg0;
                    unsigned long a1 = pol.pending[idx].arg1;
                    unsigned long dstq = pol.pending[idx].dst;
                    unsigned long dst_tid = ml_svc_tid(dstq);
                    unsigned long srcq = pol.pending[idx].src;
                    if (!qube_audit_room(&pol)) {
                        /* Audit full: dequeue as deny (record best-effort),
                         * deny-shape print, no SEND, no reply. */
                        (void)qube_decide_idx(&pol, idx, 0);
                        u_puts("AUD: deny rpc=");
                        u_putdec((long)rpc);
                        u_putc('\n');
                    } else {
                        int arc = qube_decide_idx(&pol, idx, approve);
                        (void)arc;
                        if (approve) {
                            uint64_t fwd[4];
                            fwd[0] = T_DELIVER;
                            fwd[1] = rpc;
                            fwd[2] = a0;
                            fwd[3] = a1;
                            if (dst_tid == 0) {
                                /* No service in that qube: deny-audit, no SEND. */
                                qube_audit(&pol, srcq, dstq, rpc, 0);
                                u_puts("AUD: deny rpc=");
                                u_putdec((long)rpc);
                                u_putc('\n');
                            } else {
                                /* Backpressure: blocks until a service RECVs. */
                                u_send(dst_tid, fwd, 4);
                                u_puts("AUD: allow rpc=");
                                u_putdec((long)rpc);
                                u_putc('\n');
                            }
                        } else {
                            u_puts("AUD: deny rpc=");
                            u_putdec((long)rpc);
                            u_putc('\n');
                        }
                    }
                } else {
                    /* Hash mismatch or bad index: drop, deny-audit,
                     * no state change to the pending entry. */
                    u_puts("AUD: deny spoofed-decide\n");
                }
            } else {
                u_puts("AUD: deny short-decide\n");
            }
            continue;
        }

#endif /* QREXEC_DECIDE_H */
