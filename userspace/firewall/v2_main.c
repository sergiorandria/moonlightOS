/* userspace/firewall/v2_main.c - S3 firewall ELF (U-mode, phase 1).
 * STAGED: not in `all` or the initrd (see userspace/STAGING.md).
 *
 * Freestanding rv64, V2 UABI only (ecalls 0..7, see kernel/kboot.c). Linked
 * at the frame-window base via userspace/v2_user.ld; entry is _v2_start
 * (firewall/firewall_start.S) which sets gp and calls firewall_main.
 *
 * Role: policy gate between the AppVM client (qube 0) and the net stub
 * (qube 5). Live packets arrive ONLY as broker-approved pushes:
 *   T_DELIVER [5, rpc, slot, len] from sender_qube == 2 (qrexec)
 * with rpc == RPC_NET_SEND. The kernel stamps the sender qube, so the
 * approval provenance is unforgable; a direct T_CALL(net.send) is answered
 * INVALID, forcing clients through the qrexec ASK path.
 *
 * Authorization at this layer is approval + R-only grant + len bound: the
 * T_DELIVER carries no expected frame hash (S2 pinning covers control words
 * only), so NO frame-hash comparison happens here. Byte integrity is
 * verified net-side against the firewall-computed h in T_FWD[slot,len,h].
 * The decide runs against the approved client label 0 (T_DELIVER carries no
 * src; the broker ASK row pinned src == 0 before approval).
 *
 * Addressed-EP protocol handled here (received on EP5; all messages <= 4 words):
 *   T_DELIVER [5, 3, slot, len]  qrexec -> firewall (approved net.send)
 *   T_CALL    [1, 5, slot, len]  adminvm -> firewall (filter reload, qube 3)
 *   T_DONE    [7, slot, 0, 0]    net -> firewall (forward complete)
 *   reply     [0] = OK, [-1] = INVALID
 * Forward path: MAP slot at scratch vpn 8 -> fw_decide over the bytes ->
 *   ALLOW: GRANT the cap to the net thread's IN slot + SEND
 *     T_FWD [6, NET_IN_SLOT, len, h] -> "FW: allow"
 *   ASK:   UNMAP, reply INVALID, "FW: deny" (no prompter path from
 *     the firewall; ASK rows document intent, resolve as deny)
 *   DENY:  UNMAP, reply INVALID, "FW: deny"
 * Single-flight is emergent: one RECV is processed per loop iteration;
 * no state is held across iterations (the scratch vpn is always UNMAPped
 * before continuing), so a second arrival simply processes next.
 *
 * Ruleset v0 (boot): {0, UDP, 53, ALLOW}, {0, TCP, 443, ASK},
 * {ANY, ANY, ANY, DENY}. Reload swaps the table only on
 * fw_reload_validate >= 0, else "FW: reload kept". All policy state is
 * stack-local (no globals cross qubes); string literals are private
 * rodata (U-mapped).
 */
#include <stdint.h>

#include "fw.h"
#include "../../kernel/qube.h" /* qube_fnv1a: the packet hash net verifies */
#include "services/topology.h" /* RPC ids + qube/tid names, catalog-derived */
#include "services/v2_uabi.h"  /* syscall numbers, INVOKE sub-ops, ecall stubs */

#define T_CALL 1
#define T_DELIVER 5
#define T_FWD 6
#define T_DONE 7

#define R_OK 0L
#define R_INVALID (-1L)

/* Boot wiring (kernel/services.h): this compartment is T_FIREWALL, the net
 * stub is T_NET, and the recompute-grant names the net thread id because cap
 * ops address tids. */

#define FW_SCRATCH_MAP_VPN 8
/* Cap-table capacity, mirrored from kernel/caps.h: the payload announcement
 * names the slot its grant landed in (the kernel picks it), bounded by this.
 * A pinned slot number is never safe here - the compartment's own ELF page
 * caps occupy the low slots, so slot 8 became a code page as the image grew. */
#define FW_CAP_SLOTS 64

/* Scratch vpn 8 -> 0x80808000 (the ELF image occupies only the low vpns;
 * verified < 8 pages at build). One frame-window formula: ML_U_FRAME_VA. */
#define FW_SCRATCH_VA ML_U_FRAME_VA(FW_SCRATCH_MAP_VPN)

/* Reload blob bound: 1 count byte + FW_MAX_RULES * 8B entries = 129 max;
 * 256 is a generous page-local bound for the pre-validate length check. */
#define FW_RELOAD_MAXLEN 256UL

/* u_ecall3/u_ecall4/u_putc/u_puts/u_send/u_recv/u_invoke/u_reply come from
 * services/v2_uabi.h; this compartment keeps no syscall port of its own. */

void firewall_main(void)
{
    /* Boot ruleset v0: DNS out, HTTPS to Ask, everything else DENY.
     * Sized FW_MAX_RULES so a validated reload can swap in place. */
    fw_rule_t rules[FW_MAX_RULES];
    unsigned long nrules = 3;

    rules[0] = (fw_rule_t){.src_qube = 0,
                           .proto = (unsigned long)FW_PROTO_UDP,
                           .dport = 53,
                           .verdict = FW_ALLOW};
    rules[1] = (fw_rule_t){.src_qube = 0,
                           .proto = (unsigned long)FW_PROTO_TCP,
                           .dport = 443,
                           .verdict = FW_ASK};
    rules[2] = (fw_rule_t){.src_qube = FW_ANY_QUBE,
                           .proto = (unsigned long)FW_ANY_PROTO,
                           .dport = (unsigned long)FW_ANY_PORT,
                           .verdict = FW_DENY};

    u_puts("FW: up\n");

    for (;;) { /* bound: inf - service loop */
        uint64_t buf[4];
        unsigned long snd = 0;
        unsigned long sqb = 0;
        unsigned long ovf = 0;
        unsigned long tag;
        long n = u_recv(5, buf, 4, &snd, &sqb, &ovf);

        if (n < 1) {
            u_reply(snd, R_INVALID);
            continue;
        }
        tag = (unsigned long)buf[0];

        if (tag == (unsigned long)T_DONE) {
            /* Net completion: net is never waiting (its SEND completed
             * at our RECV), so no reply is sent. Closes the audit trail. */
            if (sqb == (unsigned long)QUBE_NET)
                u_puts("FW: done\n");
            continue;
        }

        if (tag == (unsigned long)T_CALL) {
            /* Direct calls never carry approval: INVALID forces the ASK
             * path through qrexec. Sole exception: FILTER_RELOAD sent
             * directly by the AdminVM qube (kernel-stamped). */
            if (n >= 4 &&
                (unsigned long)buf[1] == (unsigned long)RPC_FILTER_RELOAD) {
                unsigned long slot = (unsigned long)buf[2];
                unsigned long len = (unsigned long)buf[3];
                const uint8_t *bp;
                fw_rule_t tmp[FW_MAX_RULES];
                unsigned long j;
                int rc;
                if (sqb != (unsigned long)QUBE_ADMIN) {
                    u_puts("FW: reload kept\n");
                    u_reply(snd, R_INVALID);
                    continue;
                }
                if (slot >= (unsigned long)FW_CAP_SLOTS || len < 1 ||
                    len > (unsigned long)FW_RELOAD_MAXLEN ||
                    u_invoke(V2_INV_MAP, (long)slot,
                             (long)FW_SCRATCH_MAP_VPN, 0) != 0) {
                    u_puts("FW: reload kept\n");
                    u_reply(snd, R_INVALID);
                    continue;
                }
                bp = (const uint8_t *)FW_SCRATCH_VA;
                rc = fw_reload_validate(bp, len, tmp,
                                        (unsigned long)FW_MAX_RULES);
                u_invoke(V2_INV_UNMAP, (long)FW_SCRATCH_MAP_VPN, 0, 0);
                /* Release our copy of the granted blob (owner-local). */
                if (u_invoke(V2_INV_PT_FREE, (long)slot, 0, 0) != 0) u_puts("FW: pt_free failed\n");
                if (rc < 0) {
                    u_puts("FW: reload kept\n");
                    u_reply(snd, R_INVALID);
                    continue;
                }
                for (j = 0; j < (unsigned long)rc; j++) {
                    /* bound: FW_MAX_RULES (validate caps count) */
                    if (j >= (unsigned long)FW_MAX_RULES)
                        break;
                    rules[j] = tmp[j];
                }
                nrules = (unsigned long)rc;
                u_puts("FW: reload ok\n");
                u_reply(snd, R_OK);
                continue;
            }
            u_reply(snd, R_INVALID);
            continue;
        }

        if (tag == (unsigned long)T_DELIVER && n >= 4 &&
            (unsigned long)buf[1] == (unsigned long)RPC_FILTER_RELOAD) {
            /* Broker-forwarded reload: approval is not provenance.
             * Only a direct AdminVM T_CALL carries sqb == 3. */
            u_puts("FW: reload kept\n");
            continue;
        }

        if (tag != (unsigned long)T_DELIVER || n < 4 ||
            (unsigned long)buf[1] != (unsigned long)RPC_NET_SEND)
            continue; /* not ours: silent drop, no reply (no waiter) */
        if (sqb != (unsigned long)QUBE_QREXEC)
            continue; /* approval provenance is the kernel stamp */

        {
            unsigned long slot = (unsigned long)buf[2];
            unsigned long len = (unsigned long)buf[3];
            const uint8_t *pkt;
            uint64_t h;
            int dec;
            /* Single-flight slot + len bound before touching memory.
             * The hash loop and fw_decide both need len <= FW_PKT_MAX. */
            if (slot >= (unsigned long)FW_CAP_SLOTS ||
                len > (unsigned long)FW_PKT_MAX ||
                u_invoke(V2_INV_MAP, (long)slot,
                         (long)FW_SCRATCH_MAP_VPN, 0) != 0) {
                u_reply(snd, R_INVALID);
                continue;
            }
            pkt = (const uint8_t *)FW_SCRATCH_VA;
            /* Computed for the net side (T_FWD[3]); never compared here:
             * no expected value exists on this path. */
            h = qube_fnv1a(pkt, len);
            dec = fw_decide(rules, nrules, 0UL, pkt, len);
            if (dec == FW_ALLOW) {
                uint64_t fwd[4];
                long grc;
                /* The kernel picks net's destination slot and reports it; the
                 * announcement carries that index (word 1). */
                grc = u_invoke(V2_INV_GRANT, (long)slot, (long)T_NET,
                               (long)V2_GRANT_ANY);
                if (grc >= 0) {
                    fwd[0] = (uint64_t)T_FWD;
                    fwd[1] = (uint64_t)grc;
                    fwd[2] = (uint64_t)len;
                    fwd[3] = h;
                    /* Handoff: blocks until net RECVs (backpressure). */
                    if (u_send(6, fwd, 4) == 0) {
                        u_puts("FW: allow\n");
                        u_invoke(V2_INV_UNMAP,
                                 (long)FW_SCRATCH_MAP_VPN, 0, 0);
                        /* Release our copy of the payload cap: the frame
                         * returns to the pool once net PT_FREEs its granted
                         * side. Without this the slot stays occupied and the
                         * next packet's grant cannot land. */
                        if (u_invoke(V2_INV_PT_FREE, (long)slot, 0, 0) != 0) u_puts("FW: pt_free failed\n");
                        continue;
                    }
                }
                /* Forwarding failed: fail closed, no allow marker. */
                u_invoke(V2_INV_UNMAP, (long)FW_SCRATCH_MAP_VPN, 0, 0);
                if (u_invoke(V2_INV_PT_FREE, (long)slot, 0, 0) != 0) u_puts("FW: pt_free failed\n");
                u_reply(snd, R_INVALID);
                continue;
            }
            if (dec == FW_ASK) {
                /* no prompter path from firewall; ASK rows document intent, resolve as deny */
                u_invoke(V2_INV_UNMAP, (long)FW_SCRATCH_MAP_VPN, 0, 0);
                if (u_invoke(V2_INV_PT_FREE, (long)slot, 0, 0) != 0) u_puts("FW: pt_free failed\n");
                u_reply(snd, R_INVALID);
                u_puts("FW: deny\n");
                continue;
            }
            u_invoke(V2_INV_UNMAP, (long)FW_SCRATCH_MAP_VPN, 0, 0);
            if (u_invoke(V2_INV_PT_FREE, (long)slot, 0, 0) != 0) u_puts("FW: pt_free failed\n");
            u_reply(snd, R_INVALID);
            u_puts("FW: deny\n");
        }
    }
}
