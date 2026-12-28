/*
 * kbench_monitor.h - monitor bookkeeping and scheduler-pick probes.
 *
 * Verbatim split from kbench.c; included only by kbench.c inside
 * the V2_KERNEL_BENCH gate. Not standalone: shares bench sink,
 * cycle reader and probe helpers in this TU.
 */
#ifndef KBENCH_MONITOR_H
#define KBENCH_MONITOR_H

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

#endif /* KBENCH_MONITOR_H */
