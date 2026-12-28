/*
 * v2_main_reload.h - direct AdminVM reload and DENY-direct call handling.
 *
 * Verbatim split from firewall/v2_main.c; included only inside the firewall_main service loop. Not standalone: uses loop locals.
 */
#ifndef FIREWALL_RELOAD_H
#define FIREWALL_RELOAD_H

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

#endif /* FIREWALL_RELOAD_H */
