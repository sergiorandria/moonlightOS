/*
 * syscall_cap_pt.h - PT_ALLOC and owner-local PT_FREE INVOKE operations.
 *
 * Verbatim split from syscall_cap.c; included only by syscall_cap.c
 * inside the INVOKE switch. Not standalone: shares capability state
 * in this TU.
 */
#ifndef SYSCALL_CAP_PT_H
#define SYSCALL_CAP_PT_H

    case V2_INV_PT_ALLOC:
        rc = frame_alloc_slot(&caps, (unsigned long)cur);
        break;
    case V2_INV_PT_FREE: {
        /* Owner-local teardown: drop the caller's own cap + mappings for the
         * frame behind a1, free it only when nothing else references it.
         * This is the op clients hold shared server frames with: REVOKE is
         * system-wide and would also destroy the server's cap to a frame it
         * keeps re-granting (the net S_DATA reply frame), so a client must
         * never REVOKE a frame it does not exclusively own. Roots are not
         * droppable (allocator authority); a root slot is reported INVALID. */
        if (a1 < (uint64_t)V2_CAP_SLOTS && caps.caps[cur][a1].valid &&
            !caps.caps[cur][a1].root)
        {
            frame_teardown_owned((unsigned long)cur, caps.caps[cur][a1].obj);
            rc = V2_OK;
        }
        break;
    }

#endif /* SYSCALL_CAP_PT_H */
