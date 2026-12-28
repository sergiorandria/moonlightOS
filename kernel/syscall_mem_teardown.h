/*
 * syscall_mem_teardown.h - owner-scoped shared-frame teardown.
 *
 * Verbatim split from syscall_mem.c; included only by syscall_mem.c in the kernel single-TU build. Not standalone: shares frame state with syscall_mem_release.h.
 */
#ifndef SYSCALL_MEM_TEARDOWN_H
#define SYSCALL_MEM_TEARDOWN_H

/* frame_teardown_owned: drop ONE thread's side of a frame, freeing the
 * frame only when nothing references it anymore. The revoke in
 * frame_release is system-wide: calling it on a COW-shared frame would
 * destroy live siblings' mappings (then free under their stale PTEs).
 * So: drop owner's mappings + PTEs + non-root caps first, then free only
 * if no valid mapping AND no valid non-root cap survives anywhere (a
 * granted-but-unmapped live cap must also block the free, or a later
 * realloc lets it map somebody else's page). Dead co-owners are handled
 * by processing order (each dead side drops in turn; the last one frees).
 * Roots are never cleared here (mirror v2_revoke). No-op on frame 0 /
 * out-of-range / already-free / bad owner (fail closed). */

void frame_teardown_owned(unsigned long owner, unsigned long frame)
{
    unsigned long u;
    int i, live;
    if (owner >= (unsigned long)NTHREADS)
        return;
    if (frame >= (unsigned long)V2_FRAME_TOTAL)
        return;
    if (frame == 0 || frame_bitmap[frame] != 0)
        return; /* kernel-reserved / already free: no state change */
    /* Drop owner's mappings + PTEs for this frame. bound: V2_VPN_SLOTS. */
    for (i = 0; i < V2_VPN_SLOTS; i++)
    {
        if (caps.vm[owner][i].valid && caps.vm[owner][i].frame == frame)
        {
            v2_pte_clear(owner, caps.vm[owner][i].vpn);
            caps.vm[owner][i].valid = 0;
        }
    }
    /* Drop owner's non-root caps for this frame. bound: V2_CAP_SLOTS. */
    for (i = 0; i < V2_CAP_SLOTS; i++)
    {
        v2_capslot_t *c = &caps.caps[owner][i];
        if (c->valid && !c->root && c->obj == frame)
            c->valid = 0;
    }
    /* Free only when no valid mapping AND no valid non-root cap survives
     * anywhere (roots exempt: allocator authority). bound: threads x slots. */
    live = 0;
    for (u = 0; u < (unsigned long)NTHREADS && !live; u++)
    {
        for (i = 0; i < V2_VPN_SLOTS; i++)
        {
            if (caps.vm[u][i].valid && caps.vm[u][i].frame == frame)
            {
                live = 1;
                break;
            }
        }
        for (i = 0; i < V2_CAP_SLOTS && !live; i++)
        {
            const v2_capslot_t *c = &caps.caps[u][i];
            if (c->valid && !c->root && c->obj == frame)
                live = 1;
        }
    }
    if (!live)
        frame_release(frame); /* full revoke (stragglers) + scrub + free */
    else
        v2_sfence_all(); /* owner's PTE clears above need fencing */
}

#endif /* SYSCALL_MEM_TEARDOWN_H */
