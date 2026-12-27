/* vm_frames.c - the physical frame pool: bitmap, first-fit alloc, wipe.
 *
 * Split out of vm.c (SOLID: one file per concern, and the 500-line
 * kernel-TU budget). This TU owns exactly one thing: which physical pages
 * behind V2_FRAME_PHYS_BASE are free. Paging - Sv39 tables, PTE install and
 * clear, COW, satp - stays in vm.c and calls these functions through
 * kinternal.h; the readers of the pool's state (kbench, syscall_info,
 * syscall_mem) consume the extern declaration there, so the pool has one
 * definition and many observers, never two copies of the bitmap.
 *
 * The security property lives here too: a frame is zeroed before it returns
 * to the pool, so a recycled frame can never show the previous owner's data.
 */
#include <stdint.h>

#include "kinternal.h"

/* ---- Frame pool (bitmap, 1=free, 0=in-use) ----
 * Frame 0 stays kernel-reserved (its page tables live in kernel RAM, not
 * in the v2 frame region). Frames 1..V2_FRAME_TOTAL-1 map to real physical
 * pages at V2_FRAME_PHYS_BASE + f*4096. */
/* V2_FRAME_TOTAL lives in kinternal.h (shared with syscall.c). */
uint8_t frame_bitmap[V2_FRAME_TOTAL]; /* 1=free, 0=used */

/* Allocation policy: first-fit from frame 1 — THE SAME policy as the
 * pure model in kernel/frames.h (v2_frames_alloc), over this file's
 * inverted-polarity bitmap (1 = free). The two implementations are
 * differentially tested for exact allocation identity
 * (tests/test_frame_bridge.c), so the model the host tests exercise
 * is the allocator the kernel runs; ownership tracking stays in
 * frames.h/caps (authority), not duplicated here.
 *
 * A cursor hint once made allocation near-constant-time, but at
 * V2_FRAME_TOTAL = 256 the first-fit scan is <= 256 byte loads against
 * a 100 ms scheduler tick — the complexity bought nothing measurable
 * and cost a second allocation semantics to reason about. Deleted. */
/* Weak default for host tests that link this TU without timebase.c;
 * the kernel build's strong definition (timebase.c) wins at link. */
__attribute__((weak)) uint64_t v2_mem_top(void) { return 0; }

void frame_pool_init(void)
{
    /* Usable count: model cap, bounded by physical RAM/surface layout.
     * The RAM floor (timebase.c) already guarantees top >= 0x82000000
     * when the DTB is known, so this is defensive sizing, not a
     * second policy: frames past the limit stay marked used forever. */
    unsigned long usable = V2_FRAME_TOTAL;
    uint64_t top = v2_mem_top();
    if (top != 0)
    {
        uint64_t lim = top < (uint64_t)GUI_SURF_PHYS ? top : (uint64_t)GUI_SURF_PHYS;
        if (lim > (uint64_t)V2_FRAME_PHYS_BASE)
        {
            unsigned long n = (unsigned long)((lim - (uint64_t)V2_FRAME_PHYS_BASE) / 4096UL);
            if (n < usable)
                usable = n;
        }
        else
            usable = 1;
    }
    for (int i = 0; i < V2_FRAME_TOTAL; i++) /* bound: V2_FRAME_TOTAL */
        frame_bitmap[i] = (unsigned long)i < usable ? 1 : 0;
    frame_bitmap[0] = 0; /* frame 0: kernel-reserved (page tables in kernel RAM) */
    kputs("FRAMES: usable=");
    kputdec(usable - 1);
    kputs("\n");
}

int frame_alloc(void)
{
    int i;
    for (i = 1; i < V2_FRAME_TOTAL; i++) /* bound: V2_FRAME_TOTAL */
    {
        if (frame_bitmap[i])
        {
            frame_bitmap[i] = 0;
            return i;
        }
    }
    /* Frame pool exhausted: diagnostic message for debugging */
    kputs("[frame_alloc] EXHAUSTED: all ");
    kputdec((unsigned long)(V2_FRAME_TOTAL - 1));
    kputs(" usable frames in use\n");
    return -1;
}

void frame_free(int f)
{
    /* Frame 0 is kernel-reserved (frames.h model): never freed, even
     * though its bitmap bit reads "used" like a live frame. */
    if (f > 0 && f < V2_FRAME_TOTAL)
    {
        /* Double-free protection: fail-closed if already free */
        if (frame_bitmap[f] != 0)
        {
            kputs("[frame_free] WARNING: double-free detected for frame ");
            kputdec((unsigned long)f);
            kputs(" (ignoring)\n");
            return;
        }
        frame_zero(f); /* Security: zero frame data before returning to pool */
        frame_bitmap[f] = 1;
    }
}

/* Zero the 4096-byte real physical page backing frame f. Runs in S-mode
 * with Sv39 on: the write hits VA == PA 0x81600000.. via the S-only
 * l0_frames identity map (l1_t[t][11]); volatile so the memset is never
 * optimized away. */
#ifndef V2_FRAME_ZERO_IMPL /* host tests provide their own frame_zero */
void frame_zero(int f)
{
    volatile uint64_t *p = (volatile uint64_t *)(V2_FRAME_PHYS_BASE + (uintptr_t)f * 4096);
    /* 64 bytes per turn. The 512 stores ARE the wipe; what the loop added on
     * top was bookkeeping - one addi + one branch per 8 bytes, a third of the
     * work. Unrolled eight ways the same 512 stores cost ~600 cycles instead
     * of ~1570 (measured), and no store is dropped: `volatile` is what stops
     * the compiler from reasoning that a page it cannot see read is already
     * zero, so the confidentiality guarantee is unchanged. */
    for (int i = 0; i < 512; i += 8) /* bound: 4096/8 */
    {
        p[i + 0] = 0;
        p[i + 1] = 0;
        p[i + 2] = 0;
        p[i + 3] = 0;
        p[i + 4] = 0;
        p[i + 5] = 0;
        p[i + 6] = 0;
        p[i + 7] = 0;
    }
}
#endif /* V2_FRAME_ZERO_IMPL */
