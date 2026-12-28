/*
 * syscall_cap_map.h - MAP INVOKE operation with PTE installation.
 *
 * Verbatim split from syscall_cap.c; included only by syscall_cap.c
 * inside the INVOKE switch. Not standalone: shares capability state
 * in this TU.
 */
#ifndef SYSCALL_CAP_MAP_H
#define SYSCALL_CAP_MAP_H

    case V2_INV_MAP: {
        /* vpn must index a real l0_u_t[t][vpn] slot: guard before
         * the model call so rc stays V2_ERR_INVALID for vpn >=
         * V2_VPN_SLOTS (the model itself does not bound vpn). The
         * model call stays authoritative: on V2_OK the mapping is
         * recorded in caps.vm, then we install the real leaf PTE. */
        int m; /* bound: vpn < V2_VPN_SLOTS (checked below) */
        if (a2 < (uint64_t)V2_VPN_SLOTS)
            rc = v2_map(&caps, (unsigned long)cur, a1, a2);
        if (rc == V2_OK)
        {
            m = v2_vm_find(&caps, (unsigned long)cur, a2);
            if (m >= 0)
            { /* model recorded it: must be findable */
                v2_pte_install((unsigned long)cur, a2, caps.vm[cur][m].frame, caps.vm[cur][m].rights);
                v2_sfence_all();
            }
        }
        break;
    }

#endif /* SYSCALL_CAP_MAP_H */
