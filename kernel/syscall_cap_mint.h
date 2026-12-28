/*
 * syscall_cap_mint.h - MINT and GRANT INVOKE operations.
 *
 * Verbatim split from syscall_cap.c; included only by syscall_cap.c
 * inside the INVOKE switch. Not standalone: shares capability state
 * in this TU.
 */
#ifndef SYSCALL_CAP_MINT_H
#define SYSCALL_CAP_MINT_H

    case V2_INV_MINT:
        rc = v2_mint(&caps, (unsigned long)cur, a1, a2, a3);
        break;
    case V2_INV_GRANT:
        /* V2_GRANT_ANY: the kernel picks the receiver's first free slot and
         * returns it (>= 0). A fixed slot would alias that receiver's ELF
         * page caps as soon as its image grows. */
        if (a3 == (uint64_t)V2_GRANT_ANY)
            rc = v2_grant_any(&caps, (unsigned long)cur, a1, a2);
        else
            rc = v2_grant(&caps, (unsigned long)cur, a1, a2, a3);
        break;

#endif /* SYSCALL_CAP_MINT_H */
