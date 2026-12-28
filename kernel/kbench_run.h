/*
 * kbench_run.h - benchmark report entry point.
 *
 * Verbatim split from kbench.c; included only by kbench.c inside
 * the V2_KERNEL_BENCH gate. Not standalone: shares bench sink,
 * cycle reader and probe helpers in this TU.
 */
#ifndef KBENCH_RUN_H
#define KBENCH_RUN_H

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
    kputs(" frame_search=");
    kputdec(bench_frame_search());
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

#endif /* KBENCH_RUN_H */
