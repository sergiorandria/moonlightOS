/*
 * v2_main_boot.h - boot policy table initialization.
 *
 * Verbatim split from qrexec_server/v2_main.c; included only inside qrexec_main in v2_main.c. Not standalone: uses qrexec_main locals.
 */
#ifndef QREXEC_BOOT_H
#define QREXEC_BOOT_H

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

#endif /* QREXEC_BOOT_H */
