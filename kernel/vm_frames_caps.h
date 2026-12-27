/*
 * vm_frames_caps.h - frame allocation and capability-slot minting.
 *
 * Verbatim split from vm.c; included only by vm.c as the single kernel
 * translation unit. Not standalone: shares page-table arrays, capability
 * tables and helpers defined earlier in the TU.
 */
#ifndef VM_FRAMES_CAPS_H
#define VM_FRAMES_CAPS_H

/* PT_ALLOC: allocate a zeroed frame and mint a cap to it. Returns cap slot
 * index in a0, or V2_ERR_OVERFLOW if no frames available. */
int frame_alloc_slot(v2_caps_t *caps, unsigned long tid)
{
    int f = frame_alloc();
    if (f < 0)
        return V2_ERR_OVERFLOW;
    frame_zero(f);
    /* Find an empty cap slot and mint a RW cap to the frame */
    for (int i = 0; i < V2_CAP_SLOTS; i++)
    { /* bound: V2_CAP_SLOTS */
        if (!caps->caps[tid][i].valid)
        {
            caps->caps[tid][i].valid = 1;
            caps->caps[tid][i].obj = (unsigned long)f;
            caps->caps[tid][i].rights = V2_RIGHT_RW;
            caps->caps[tid][i].root = 0;
            return i; /* return cap slot index, not V2_OK */
        }
    }
    frame_free(f);
    return V2_ERR_OVERFLOW;
}

/* Mint a cap to an already-allocated frame for tid (COW-break path:
 * the frame came from raw frame_alloc, not frame_alloc_slot, so no cap
 * names it yet). Returns the slot, or -1 when the table is full (caller
 * fails closed: frame freed, fault becomes park-like). Mirrors the mint
 * half of frame_alloc_slot. */
int frame_mint_slot(v2_caps_t *caps, unsigned long tid, unsigned long frame)
{
    for (int i = 0; i < V2_CAP_SLOTS; i++)
    { /* bound: V2_CAP_SLOTS */
        if (!caps->caps[tid][i].valid)
        {
            caps->caps[tid][i].valid = 1;
            caps->caps[tid][i].obj = frame;
            caps->caps[tid][i].rights = V2_RIGHT_RW;
            caps->caps[tid][i].root = 0;
            return i;
        }
    }
    return -1;
}

#endif /* VM_FRAMES_CAPS_H */
