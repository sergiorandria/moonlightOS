/*
 * kbench_state.h - sample sizes, retained sink and cycle reader.
 *
 * Verbatim split from kbench.c; included only by kbench.c inside
 * the V2_KERNEL_BENCH gate. Not standalone: shares bench sink,
 * cycle reader and probe helpers in this TU.
 */
#ifndef KBENCH_STATE_H
#define KBENCH_STATE_H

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

#endif /* KBENCH_STATE_H */
