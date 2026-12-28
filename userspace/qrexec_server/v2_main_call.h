/*
 * v2_main_call.h - client call routing, allow, ask and deny handling.
 *
 * Verbatim split from qrexec_server/v2_main.c; included only inside the qrexec_main service loop. Not standalone: uses loop locals.
 */
#ifndef QREXEC_CALL_H
#define QREXEC_CALL_H

        if (buf[0] != (uint64_t)T_CALL || n < 2) {
            u_puts("QREXEC: drop unknown\n");
            u_reply(snd, R_DENY);
            continue;
        }

        {
            unsigned long rpc = (unsigned long)buf[1];
            /* Resolve the call to its service qube, then check that qube has
             * an owning service. ml_rpc_qube_of returns 0 for an rpc with no
             * boot row; ml_svc_tid returns 0 for a qube with no service
             * (QUBE_DEMO, QUBE_GUI, or out of catalog). Either is INVALID +
             * deny-audit with no deliver SEND (fail closed). The caller still
             * gets R_DENY: it rendezvous-waits on its own EP. */
            unsigned long qube = ml_rpc_qube_of(rpc);
            /* Pin the hash over the received words at call time
             * (24 bytes max, within the <= 512 caller-len bound). */
            uint64_t h = qube_fnv1a((const uint8_t *)&buf[1],
                                    (unsigned long)(n - 1) * 8UL);
            int dec;
            if (ml_svc_tid(qube) == 0) {
                qube_audit(&pol, sqb, qube, rpc, 0);
                u_puts("AUD: deny rpc=");
                u_putdec((long)rpc);
                u_putc('\n');
                u_reply(snd, R_DENY);
                continue;
            }
            dec = qube_decide(&pol, sqb, qube, rpc);

            u_puts("QREXEC: call src=");
            u_putdec((long)sqb);
            u_puts(" rpc=");
            u_putdec((long)rpc);
            u_putc('\n');

            if (dec == V2_QDEC_ALLOW) {
                /* Service-dst deliver: the decide above ran against the
                 * resolved qube, so delivery targets that qube's owning EP.
                 * The guard below is dead by construction (ml_svc_tid(qube)
                 * was already checked non-zero) but stays fail-closed if the
                 * table is edited. */
                unsigned long dst_tid = ml_svc_tid(qube); /* non-zero: guarded above */
                uint64_t fwd[4];
                int k;
                for (k = 0; k < 4; k++) /* bound: 4 (message words) */
                    fwd[k] = k < n ? buf[k] : 0;
                fwd[0] = T_DELIVER;
                if (dst_tid == 0) {
                    /* No service in that qube: deny-audit, no SEND. */
                    qube_audit(&pol, sqb, qube, rpc, 0);
                    u_puts("AUD: deny rpc=");
                    u_putdec((long)rpc);
                    u_putc('\n');
                    u_reply(snd, R_DENY);
                } else {
                    if (qube_audit_allow(&pol, sqb, qube, rpc) != 0) {
                        /* Audit full: deny-shape print, R_DENY, no SEND. */
                        u_puts("AUD: deny rpc=");
                        u_putdec((long)rpc);
                        u_putc('\n');
                        u_reply(snd, R_DENY);
                    } else {
                        /* Forward first (backpressure), then reply to caller. */
                        u_send(dst_tid, fwd, 4);
                        u_puts("AUD: allow rpc=");
                        u_putdec((long)rpc);
                        u_putc('\n');
                        u_reply(snd, R_OK);
                    }
                }
            } else if (dec == V2_QDEC_ASK) {
                v2_qask_t ask;
                int erc;
                ask.src = sqb;
                ask.dst = qube;
                ask.rpc = rpc;
                ask.hash = h;
                ask.arg0 = n >= 3 ? (unsigned long)buf[2] : 0;
                ask.arg1 = n >= 4 ? (unsigned long)buf[3] : 0;
                erc = qube_ask_enqueue(&pol, &ask);
                if (erc == 0) {
                    uint64_t na[4];
                    na[0] = T_ASK;
                    na[1] = pol.npending - 1;
                    na[2] = rpc;
                    na[3] = h;
                    u_puts("QREXEC: ask queued hash=");
                    u_puthex64(h);
                    u_putc('\n');
                    if (admin_known)
                        u_notify(admin_tid, pol.npending);
                    /* Blocks until the AdminVM RECVs the ask. */
                    u_send(T_ADMIN, na, 4);
                    u_reply(snd, R_PENDING);
                } else {
                    /* Queue full: ask_enqueue already deny-audited. */
                    u_puts("AUD: deny ask-overflow\n");
                    u_reply(snd, R_DENY);
                }
            } else {
                qube_audit(&pol, sqb, qube, rpc, 0);
                u_puts("AUD: deny rpc=");
                u_putdec((long)rpc);
                u_putc('\n');
                u_reply(snd, R_DENY);
            }
        }

#endif /* QREXEC_CALL_H */
