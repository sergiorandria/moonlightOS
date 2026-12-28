/*
 * syscall_cap_revoke.h - REVOKE INVOKE operation with pair capture and PTE clearing.
 *
 * Verbatim split from syscall_cap.c; included only by syscall_cap.c
 * inside the INVOKE switch. Not standalone: shares capability state
 * in this TU.
 */
#ifndef SYSCALL_CAP_REVOKE_H
#define SYSCALL_CAP_REVOKE_H

    case V2_INV_REVOKE: {
        /* Revoke drops every mapping to the frame system-wide; the
         * model clears caps.vm but not hardware PTEs. Capture the
         * affected (t, vpn) pairs BEFORE the model destroys them,
         * clear them only if the model approves (fail closed). */
        unsigned long f = 0;
        unsigned long npair = 0;
        int have_f = 0;
        if (a1 < (uint64_t)V2_CAP_SLOTS && caps.caps[cur][a1].valid)
        {
            f = caps.caps[cur][a1].obj;
            have_f = 1;
        }
        if (have_f)
        {
            for (unsigned long u = 0; u < caps.nthreads; u++)
                /* bound: V2_CAP_THREADS */
                for (int i = 0; i < V2_VPN_SLOTS; i++)
                {
                    /* bound: V2_VPN_SLOTS */
                    if (caps.vm[u][i].valid && caps.vm[u][i].frame == f &&
                        npair < (unsigned long)(V2_CAP_THREADS * V2_VPN_SLOTS))
                    {
                        v2_revoke_pairs[npair].t = u;
                        v2_revoke_pairs[npair].vpn = caps.vm[u][i].vpn;
                        npair++;
                    }
                }
        }
        rc = v2_revoke(&caps, (unsigned long)cur, a1);
        if (rc == V2_OK)
        {
            for (unsigned long i = 0; i < npair; i++)
            {
                /* bound: V2_CAP_THREADS * V2_VPN_SLOTS */
                if (v2_revoke_pairs[i].t < (unsigned long)NTHREADS)
                    v2_pte_clear(v2_revoke_pairs[i].t, v2_revoke_pairs[i].vpn);
            }
            v2_sfence_all();
        }
        break;
    }

#endif /* SYSCALL_CAP_REVOKE_H */
