/* userspace/qrexec_server/v2_main.c - S2 qrexec policy broker (U-mode ELF).
 * STAGED: not in `all` or the initrd (see userspace/STAGING.md).
 *
 * Freestanding rv64, V2 UABI only (ecalls 0..7, see kernel/kboot.c). Linked
 * at the frame-window base via userspace/v2_user.ld; entry is _v2_start
 * (qrexec_server/qrexec_start.S) which sets gp and calls qrexec_main.
 *
 * Role: every cross-qube call arrives on EP3 as T_CALL. The kernel stamps
 * the sender tid (a1) and sender qube label (a2) into RECV results, so the
 * client label is unforgable: policy matches on the stamped qube, never on
 * client-supplied bytes (anti-spoof). The payload hash is pinned at call
 * time with qube_fnv1a over the received words; the AdminVM decision must
 * present the same hash or the decide is dropped (re-checked, never
 * trusted).
 *
 * Addressed-EP protocol (received on EP3; all messages <= V2_MSG_MAX = 4 words):
 *   T_CALL    [1, rpc, arg0, arg1]      client -> qrexec
 *   T_DECIDE  [2, idx, approve, hash]   adminvm -> qrexec (hash = pinned)
 *   T_ASK     [3, idx, rpc, hash]       qrexec -> adminvm (queued ask)
 *   T_HELLO   [4, 0, 0, 0]              adminvm -> qrexec (register tid)
 *   T_DELIVER [5, rpc, arg0, arg1]      qrexec -> dst service (approved)
 *   reply     [0] = OK, [1] = PENDING, [-1] = INVALID/DENY
 *
 * Backpressure is explicit rendezvous: SEND queues + blocks the sender
 * until a RECV takes the message (kernel IPC). The broker therefore never
 * drops; a missing AdminVM stalls Ask delivery, it does not bypass it
 * (fail closed). String literals are private rodata (U-mapped); all policy
 * state is stack-local (no globals cross qubes).
 */
#include <stdint.h>

#include "../../kernel/qube.h" /* the policy predicates this broker evaluates */
#include "services/topology.h" /* RPC ids + qube/tid routes, catalog-derived */
#include "services/v2_uabi.h"  /* syscall numbers + ecall stubs, shared */

#define T_CALL 1
#define T_DECIDE 2
#define T_ASK 3
#define T_HELLO 4
#define T_DELIVER 5

/* Routing (services/topology.h): ml_rpc_qube_of(rpc) names the qube that must
 * receive the call, ml_svc_tid(qube) names its owning tid (= its EP). They
 * return 0 for "no route" / "no service", and 0 is never a service tid, so
 * both failures share one guard and are audited as a deny. Written in catalog
 * names, so a renumbered tid or qube cannot leave this file stale. */

#define R_OK 0L
#define R_PENDING 1L
#define R_DENY (-1L)

/* u_ecall3/u_putc/u_puts/u_send/u_recv/u_reply live in services/v2_uabi.h;
 * the decimal and hex formatters below are this file's audit-line helpers. */
static void u_putdec(long v)
{
    if (v < 0) {
        u_putc('-');
        v = -v;
    }
    if (v >= 10)
        u_putdec(v / 10); /* bound: <=20 digits */
    u_putc((char)('0' + (v % 10)));
}

static void u_puthex64(uint64_t v)
{
    int i;
    u_putc('0');
    u_putc('x');
    for (i = 15; i >= 0; i--) { /* bound: 16 (hex digits) */
        unsigned d = (unsigned)((v >> (unsigned)(i * 4)) & 0xFUL);
        u_putc((char)(d < 10 ? '0' + d : 'a' + (d - 10)));
    }
}

static long u_notify(unsigned long t, unsigned long bits)
{
    return u_ecall3(V2_NOTIFY, (long)t, (long)bits, 0);
}

void qrexec_main(void)
{
    /* Explicit field init: `= {0}` on this multi-KB struct would emit a
     * memset call, which does not exist freestanding (-nostdlib). Only
     * slots below nrules/npending/naudit are ever read. */
    v2_qpolicy_t pol;
    unsigned long admin_tid = 0;
    int admin_known = 0;

    /* Boot policy table: keys.sign ASK, clipboard DENY, net.send ASK,
     * filter.reload ASK, vault.unwrap ASK (src 0), vault.rewrap ASK
     * (src 3/AdminVM), vol.format ASK (src 3/AdminVM). First match wins.
     * dst is the SERVICE qube, named from services/topology.h rather than
     * written as a literal; qube_decide(&pol, sqb, qube, rpc) matches it.
     * The FDE rows pin the requester src per rpc (unwrap: QUBE_DEMO;
     * rewrap/format: QUBE_ADMIN) because T_DELIVER carries no src: the
     * vault/cryptblk distinguish requesters by rpc. */
    pol.nrules = 7;
    pol.npending = 0;
    pol.naudit = 0;
    pol.rules[0] = (v2_qrule_t){.src = QUBE_DEMO, .dst = QUBE_VAULT,
                                .rpc = RPC_KEYS_SIGN,
                                .decision = V2_QDEC_ASK};
    pol.rules[1] = (v2_qrule_t){.src = V2_QWILD, .dst = QUBE_VAULT,
                                .rpc = RPC_CLIPBOARD,
                                .decision = V2_QDEC_DENY};
    pol.rules[2] = (v2_qrule_t){.src = QUBE_DEMO, .dst = QUBE_NET,
                                .rpc = RPC_NET_SEND,
                                .decision = V2_QDEC_ASK};
    pol.rules[3] = (v2_qrule_t){.src = QUBE_ADMIN, .dst = QUBE_FW,
                                .rpc = RPC_FILTER_RELOAD,
                                .decision = V2_QDEC_ASK};
    pol.rules[4] = (v2_qrule_t){.src = QUBE_DEMO, .dst = QUBE_VAULT,
                                .rpc = RPC_VAULT_UNWRAP,
                                .decision = V2_QDEC_ASK};
    pol.rules[5] = (v2_qrule_t){.src = QUBE_ADMIN, .dst = QUBE_VAULT,
                                .rpc = RPC_VAULT_REWRAP,
                                .decision = V2_QDEC_ASK};
    pol.rules[6] = (v2_qrule_t){.src = QUBE_ADMIN, .dst = QUBE_CRYPT,
                                .rpc = RPC_VOL_FORMAT,
                                .decision = V2_QDEC_ASK};

    u_puts("QREXEC: up\n");
    u_puts("AUD: boot nrules=7\n");

    for (;;) { /* bound: inf - service loop */
        uint64_t buf[4];
        unsigned long snd = 0;
        unsigned long sqb = 0;
        unsigned long ovf = 0;
        long n = u_recv(T_QREXEC, buf, 4, &snd, &sqb, &ovf);

        if (n < 1) {
            u_reply(snd, R_DENY);
            continue;
        }

        if (buf[0] == (uint64_t)T_HELLO) {
            /* AdminVM registration: kernel-stamped sender tid is the
             * notify target for future asks. */
            admin_tid = snd;
            admin_known = 1;
            u_puts("QREXEC: admin registered\n");
            u_reply(snd, R_OK);
            continue;
        }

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
    }
}
