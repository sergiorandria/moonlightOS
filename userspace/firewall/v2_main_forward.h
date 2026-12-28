/*
 * v2_main_forward.h - approved delivery gate, packet decision and forwarding.
 *
 * Verbatim split from firewall/v2_main.c; included only inside the firewall_main service loop. Not standalone: uses loop locals.
 */
#ifndef FIREWALL_FORWARD_H
#define FIREWALL_FORWARD_H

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

#endif /* FIREWALL_FORWARD_H */
