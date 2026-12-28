/*
 * kbench_frames.h - frame search, allocation and zeroing-free probes.
 *
 * Verbatim split from kbench.c; included only by kbench.c inside
 * the V2_KERNEL_BENCH gate. Not standalone: shares bench sink,
 * cycle reader and probe helpers in this TU.
 */
#ifndef KBENCH_FRAMES_H
#define KBENCH_FRAMES_H

/* First-fit scan cost over the live pool (read-only: stops at the first
 * free frame without taking it, so the probe repeats without perturbing
 * occupancy). This is the only allocation policy (vm_frames.c). */
static unsigned long bench_frame_search(void)
{
    unsigned long total = 0;
    for (int r = 0; r < BENCH_ITERS; r++) /* bound: BENCH_ITERS */
    {
        uint64_t c0 = bench_cycles();
        int found = -1;
        for (int i = 1; i < V2_FRAME_TOTAL; i++) /* bound: V2_FRAME_TOTAL */
            if (frame_bitmap[i]) { found = i; break; }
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

#endif /* KBENCH_FRAMES_H */
