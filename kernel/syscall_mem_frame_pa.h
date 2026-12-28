/*
 * syscall_mem_frame_pa.h - FRAME_PA INVOKE operation.
 *
 * Verbatim split from syscall_mem.c; included only by syscall_mem.c inside the INVOKE switch.
 */
#ifndef SYSCALL_MEM_FRAME_PA_H
#define SYSCALL_MEM_FRAME_PA_H

    case V2_INV_FRAME_PA: {
        /* FRAME_PA (a1=vpn, a2/a3 reserved=0): return the physical
         * address of the frame mapped at vpn in the caller's VSpace.
         * Pure address math (V2_FRAME_PHYS_BASE + frame*4096): no
         * state change, no copy. Miss or nonzero reserved -> INVALID. */
        int m; /* bound: V2_VPN_SLOTS (v2_vm_find scan) */
        if (a2 != 0 || a3 != 0)
        {
            rc = V2_ERR_INVALID;
            break;
        }
        m = v2_vm_find(&caps, (unsigned long)cur, a1);
        if (m < 0)
        {
            rc = V2_ERR_INVALID;
            break;
        }
        rc = (long)(V2_FRAME_PHYS_BASE + caps.vm[cur][m].frame * 4096UL);
        break;
    }

#endif /* SYSCALL_MEM_FRAME_PA_H */
