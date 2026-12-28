/*
 * kbench_gate.h - eager and lazy IPC gate probes.
 *
 * Verbatim split from kbench.c; included only by kbench.c inside
 * the V2_KERNEL_BENCH gate. Not standalone: shares bench sink,
 * cycle reader and probe helpers in this TU.
 */
#ifndef KBENCH_GATE_H
#define KBENCH_GATE_H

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

#endif /* KBENCH_GATE_H */
