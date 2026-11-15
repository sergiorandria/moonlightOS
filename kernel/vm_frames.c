/* vm_frames.c - the physical frame pool: bitmap, allocation cursor, wipe.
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

/* Allocation cursor: where the next search starts.
 *
 * The pool used to rescan from frame 1 on every allocation, so the cost of
 * handing out a frame grew with everything already handed out - at the shell
 * prompt (~110 live frames) one frame_alloc walked ~110 slots plus the zeroed
 * page that follows it, and a COW break allocates one. Allocation is
 * overwhelmingly sequential (an ELF load, a fault, a spawn take the next free
 * frame) and free-then-alloc is the other common shape, so remembering where
 * the last search landed makes both nearly constant time.
 *
 * The cursor is a HINT, never authority: the search wraps once, so a stale
 * value (a free behind the cursor lowered it, a teardown cleared frames, a
 * fresh pool) costs one extra pass and can never skip a free frame or hand out
 * a live one. frame_free pulls the cursor back so a just-returned frame is the
 * next one handed out (it is already zeroed, so that is the cheapest page in
 * the pool). */
static int frame_hint = 1;

static inline void frame_hint_at(int i)
{
    frame_hint = (i + 1 < V2_FRAME_TOTAL) ? i + 1 : 1;
}

/* Read-only view of the cursor, for the benchmark probes: the state stays
 * owned here (nothing outside may set it), but a measurement of "where the
 * search starts now" needs to see it. */
int frame_cursor(void) { return frame_hint; }

void frame_pool_init(void)
{
    /* Initialize all frames as free, then reserve frame 0 for kernel */
    for (int i = 0; i < V2_FRAME_TOTAL; i++) /* bound: V2_FRAME_TOTAL */
        frame_bitmap[i] = 1;
    frame_bitmap[0] = 0; /* frame 0: kernel-reserved (page tables in kernel RAM) */
    frame_hint = 1;
}

int frame_alloc(void)
{
    int i, start = frame_hint;
    if (start < 1 || start >= V2_FRAME_TOTAL)
        start = 1; /* a hint outside the pool (impossible today) still works */
    /* Forward from the cursor, then the wrapped prefix: every frame is
     * examined exactly once, so a stale hint costs a pass, never a miss. */
    for (i = start; i < V2_FRAME_TOTAL; i++) /* bound: V2_FRAME_TOTAL */
    {
        if (frame_bitmap[i])
            goto found;
    }
    for (i = 1; i < start; i++) /* bound: V2_FRAME_TOTAL */
    {
        if (frame_bitmap[i])
            goto found;
    }
    /* Frame pool exhausted: diagnostic message for debugging */
    kputs("[frame_alloc] EXHAUSTED: all ");
    kputdec((unsigned long)(V2_FRAME_TOTAL - 1));
    kputs(" usable frames in use\n");
    return -1;
found:
    frame_bitmap[i] = 0;
    frame_hint_at(i);
    return i;
}

void frame_free(int f)
{
    if (f >= 0 && f < V2_FRAME_TOTAL)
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
        /* Reuse before search: the returned frame is already zeroed. */
        if (f > 0 && f < frame_hint)
            frame_hint = f;
    }
}

/* Zero the 4096-byte real physical page backing frame f. Runs in S-mode
 * with Sv39 on: the write hits VA == PA 0x81600000.. via the S-only
 * l0_frames identity map (l1_t[t][11]); volatile so the memset is never
 * optimized away. */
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
