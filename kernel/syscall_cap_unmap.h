/*
 * syscall_cap_unmap.h - UNMAP INVOKE operation with PTE clearing.
 *
 * Verbatim split from syscall_cap.c; included only by syscall_cap.c
 * inside the INVOKE switch. Not standalone: shares capability state
 * in this TU.
 */
#ifndef SYSCALL_CAP_UNMAP_H
#define SYSCALL_CAP_UNMAP_H

    case V2_INV_UNMAP:
        rc = v2_unmap(&caps, (unsigned long)cur, a1);
        if (rc == V2_OK)
        { /* model validated the mapping exists */
            v2_pte_clear((unsigned long)cur, a1);
            v2_sfence_all();
        }
        break;

#endif /* SYSCALL_CAP_UNMAP_H */
