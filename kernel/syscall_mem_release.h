/*
 * syscall_mem_release.h - system-wide frame release and scrub.
 *
 * Verbatim split from syscall_mem.c; included only by syscall_mem.c in the kernel single-TU build.
 */
#ifndef SYSCALL_MEM_RELEASE_H
#define SYSCALL_MEM_RELEASE_H

/* frame_release: kernel-authority teardown of one frame (satisfies the
 * caps.h contract). Revoke every non-root cap + every mapping
 * system-wide, clear any hardware PTE still naming the frame, scrub the
 * page and return it to the pool. No-op on frame 0 / out-of-range /
 * already-free frames (fail-closed: never double-frees, never scrubs a
 * live frame). EVERY free path funnels through here (ELF rollback, EXEC,
 * REVOKE-adjacent teardown) so a freed frame is never reachable via a
 * stale cap, mapping, or PTE: use-after-free across fork+exec would be
 * an isolation break, while a leak would only exhaust the pool.
 * NOTE: intentionally NOT owner-checked: the kernel is the authority
 * (mirrors v2_revoke_frame, not v2_revoke). Ownership audits use
 * v2_frames_next_owned on the frames.h side.
 * ROOTS SURVIVE: v2_revoke_frame preserves thread-0 root caps by design
 * (allocator authority, so the mem_server can re-issue). A root still
 * names a freed+reallocated frame — roots are authority, NOT ownership:
 * thread 0 must never be attacker-controlled, and no path may hand a
 * root cap to an untrusted thread (MINT clears root on every copy).
 * SHARED FRAMES: frame_release is system-wide and must ONLY be called
 * for frames with no other live references (fresh loader pages). For
 * frames that may be COW-shared, use frame_teardown_owned below, which
 * drops one thread's side and frees only when unshared. */
void frame_release(unsigned long frame)
{
    unsigned long u;
    int i;
    if (frame >= (unsigned long)V2_FRAME_TOTAL)
        return;
    if (frame == 0 || frame_bitmap[frame] != 0)
        return; /* kernel-reserved / already free: no state change */
    /* Clear every hardware PTE still naming this frame BEFORE the model
     * forgets the (thread, vpn) pairs. bound: threads x vpn slots. */
    for (u = 0; u < (unsigned long)NTHREADS; u++)
    {
        for (i = 0; i < V2_VPN_SLOTS; i++)
        {
            if (caps.vm[u][i].valid && caps.vm[u][i].frame == frame)
                v2_pte_clear(u, caps.vm[u][i].vpn);
        }
    }
    v2_revoke_frame(&caps, frame); /* drops non-root caps + all mappings */
    v2_sfence_all();
    frame_free((int)frame); /* bitmap was 0 (used): zeroes, no double-free warn */
}

#endif /* SYSCALL_MEM_RELEASE_H */
