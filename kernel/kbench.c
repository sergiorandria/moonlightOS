/* kernel/kbench.c - cycle-counted probes for the syscall inner loops.
 *
 * Built only with -DV2_KERNEL_BENCH=1 (make -C kernel BENCH=1, or
 * tools/bench_kernel.sh). The default image links an empty kbench(), so a
 * normal boot pays nothing and prints nothing: the gates keep parsing the
 * same log they always did.
 *
 * Why this exists: the kernel's hot paths (the IPC gate, the frame pool, the
 * message ring) are cheap in absolute terms, which makes it easy to "optimize"
 * by intuition and impossible to tell a win from noise afterwards. Each probe
 * below measures ONE expression the real syscall path evaluates, so the delta
 * between two probes in the same boot is the cost of the work being removed -
 * same data, same clock, no build-to-build drift.
 *
 * rdcycle is delegated to S-mode by OpenSBI (mcounteren); QEMU counts
 * instructions, so the figures are a deterministic cost model, not wall time.
 * They are useful as ratios (before vs after), not as absolute nanoseconds.
 */
#include <stdint.h>

#include "ipc_monitor.h"
#include "kinternal.h"

#if V2_KERNEL_BENCH

/* Sample sizes: large enough that a timer interrupt cannot move the mean,
 * small enough that one icount run stays under a couple of minutes (QEMU's
 * deterministic clock costs ~50x wall time). */
#define BENCH_ITERS 2000
#define BENCH_ROUNDS 4
#define BENCH_FRAMES 64

/* Not optimized away: every probe folds its result into this. */
static volatile unsigned long bench_sink;

static inline uint64_t bench_cycles(void)
{
    uint64_t c;
    asm volatile("rdcycle %0" : "=r"(c));
    return c;
}

/* The gate expression sys_send/sys_asend evaluated per message before the
 * lazy rewrite: the QX scan runs as an argument even when both tids sit in
 * the same qube (where qube_raw_ok ignores it). */
static int bench_gate_eager(unsigned long src, unsigned long dst)
{
    return qube_raw_ok(qube_of, (unsigned long)NTHREADS, src, dst,
                       qube_has_qx(src));
}

/* Mean cycles for one call of `gate(src,dst)` over BENCH_ITERS calls. */
static unsigned long bench_gate(int (*gate)(unsigned long, unsigned long),
                                unsigned long src, unsigned long dst)
{
    uint64_t c0 = bench_cycles();
    for (int i = 0; i < BENCH_ITERS; i++) /* bound: BENCH_ITERS */
        bench_sink += (unsigned long)gate(src, dst);
    return (unsigned long)((bench_cycles() - c0) / BENCH_ITERS);
}

/* One 4-word message out of a 32-slot ring and back in, which is what a
 * queued SEND costs after the copy IN. */
static unsigned long bench_ring(void)
{
    static v2_ep_t ep;
    v2_slot_t out;
    uint64_t w[V2_MSG_MAX] = {0x1111, 0x2222, 0x3333, 0x4444};
    uint64_t c0;
    v2_ep_init(&ep);
    c0 = bench_cycles();
    for (int i = 0; i < BENCH_ITERS; i++) /* bound: BENCH_ITERS */
    {
        v2_q_send(&ep, 1, w, V2_MSG_MAX);
        v2_q_take_send(&ep, &out);
        bench_sink += (unsigned long)out.words[0];
    }
    return (unsigned long)((bench_cycles() - c0) / BENCH_ITERS);
}

/* The two frame searches, side by side, over the SAME live pool. Both are
 * read-only (they stop at the first free frame without taking it) so the
 * probe can repeat them without perturbing occupancy; handing the frame out
 * adds the bitmap store and cursor update that the real path pays on top. */
static unsigned long bench_frame_search(int from_one)
{
    unsigned long total = 0;
    for (int r = 0; r < BENCH_ITERS; r++) /* bound: BENCH_ITERS */
    {
        uint64_t c0 = bench_cycles();
        int found = -1;
        if (from_one)
        {
            /* Pre-cursor policy: every allocation rescans from frame 1. */
            for (int i = 1; i < V2_FRAME_TOTAL; i++) /* bound: V2_FRAME_TOTAL */
                if (frame_bitmap[i]) { found = i; break; }
        }
        else
        {
            /* Cursor policy: start where the last search landed. */
            for (int i = frame_cursor(); i < V2_FRAME_TOTAL; i++) /* bound: V2_FRAME_TOTAL */
                if (frame_bitmap[i]) { found = i; break; }
        }
        total += (unsigned long)(bench_cycles() - c0);
        bench_sink += (unsigned long)found;
    }
    return total / BENCH_ITERS;
}

/* Frame allocation with the pool already carrying the boot footprint: the
 * scan has to walk past every live frame before it finds a free one. Frees
 * are outside the timed window so this measures the search, not the zeroing
 * frame_free does. */
static unsigned long bench_frames(void)
{
    int f[BENCH_FRAMES];
    unsigned long total = 0;
    for (int r = 0; r < BENCH_ROUNDS; r++) /* bound: BENCH_ROUNDS */
    {
        uint64_t c0 = bench_cycles();
        for (int i = 0; i < BENCH_FRAMES; i++) /* bound: BENCH_FRAMES */
            f[i] = frame_alloc();
        total += (unsigned long)(bench_cycles() - c0);
        for (int i = 0; i < BENCH_FRAMES; i++) /* bound: BENCH_FRAMES */
            if (f[i] > 0)
                frame_free(f[i]);
    }
    return total / (unsigned long)(BENCH_ROUNDS * BENCH_FRAMES);
}

/* Freeing a frame zeroes its 4 KB page (security: no data outlives its
 * owner), which is the largest single item in any teardown - measured so it
 * is visible next to the searches instead of assumed. */
static unsigned long bench_frame_free(void)
{
    unsigned long total = 0;
    int n = 0;
    for (int r = 0; r < BENCH_ROUNDS; r++) /* bound: BENCH_ROUNDS */
    {
        int f = frame_alloc();
        uint64_t c0 = bench_cycles();
        frame_free(f);
        total += (unsigned long)(bench_cycles() - c0);
        n++;
    }
    return total / (unsigned long)(n ? n : 1);
}

/* The per-message monitoring bookkeeping a SEND performs: six counter calls.
 * Not the delivery itself - this is what the instrumentation adds to it. */
static unsigned long bench_monitor_batch(void)
{
    uint64_t c0 = bench_cycles();
    for (int i = 0; i < BENCH_ITERS; i++) /* bound: BENCH_ITERS */
    {
        ipc_monitor_syscall(IPC_SYSCALL_SEND);
        ipc_monitor_queue_depth(4, 1);
        ipc_monitor_message_sent(4);
        ipc_monitor_message_received(4);
        ipc_monitor_waiter_dequeued(4);
        ipc_monitor_direct_delivery();
    }
    return (unsigned long)((bench_cycles() - c0) / BENCH_ITERS);
}

/* Scheduler pick over the live thread table (11 slots, most blocked). */
static unsigned long bench_pick(void)
{
    uint64_t c0 = bench_cycles();
    for (int i = 0; i < BENCH_ITERS; i++) /* bound: BENCH_ITERS */
        bench_sink += (unsigned long)pick_next();
    return (unsigned long)((bench_cycles() - c0) / BENCH_ITERS);
}

void kbench(void)
{
    unsigned long live = 0;
    int i;
    for (i = 0; i < V2_FRAME_TOTAL; i++) /* bound: V2_FRAME_TOTAL */
        if (!frame_bitmap[i])
            live++;
    kputs("BENCH: live_frames=");
    kputdec(live);
    kputs("\n");

    /* Same-qube pair (shell -> tty): the pair every boot service uses. */
    kputs("BENCH: gate_eager_same=");
    kputdec(bench_gate(bench_gate_eager, 1, 4));
    kputs(" gate_lazy_same=");
    kputdec(bench_gate(qube_gate, 1, 4));
    kputs("\n");

    /* Cross-qube pair (shell -> vault): the scan is genuinely needed here. */
    kputs("BENCH: gate_eager_cross=");
    kputdec(bench_gate(bench_gate_eager, 1, 8));
    kputs(" gate_lazy_cross=");
    kputdec(bench_gate(qube_gate, 1, 8));
    kputs("\n");

    /* Cross-qube with no QX held (gui -> vault): the full 64-slot scan, the
     * case the lazy rewrite cannot avoid - it bounds how much is left. */
    kputs("BENCH: gate_eager_denied=");
    kputdec(bench_gate(bench_gate_eager, 10, 8));
    kputs(" gate_lazy_denied=");
    kputdec(bench_gate(qube_gate, 10, 8));
    kputs("\n");

    kputs("BENCH: ring_roundtrip=");
    kputdec(bench_ring());
    kputs(" frame_search_from1=");
    kputdec(bench_frame_search(1));
    kputs(" frame_search_cursor=");
    kputdec(bench_frame_search(0));
    kputs(" frame_alloc=");
    kputdec(bench_frames());
    kputs("\n");

    kputs("BENCH: frame_free=");
    kputdec(bench_frame_free());
    kputs(" monitor_send6=");
    kputdec(bench_monitor_batch());
    kputs(" pick_next=");
    kputdec(bench_pick());
    kputs("\n");
}

#else /* !V2_KERNEL_BENCH */

void kbench(void) {}

#endif
