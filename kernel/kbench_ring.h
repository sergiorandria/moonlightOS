/*
 * kbench_ring.h - queued message ring round-trip probe.
 *
 * Verbatim split from kbench.c; included only by kbench.c inside
 * the V2_KERNEL_BENCH gate. Not standalone: shares bench sink,
 * cycle reader and probe helpers in this TU.
 */
#ifndef KBENCH_RING_H
#define KBENCH_RING_H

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

#endif /* KBENCH_RING_H */
