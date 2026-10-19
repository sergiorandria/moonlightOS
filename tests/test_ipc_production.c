/* tests/test_ipc_production.c — host unit test for the IPC production
 * policy modules and the unified kernel monitor.
 *
 * These translation units are compiled into the S-mode kernel image
 * (kernel/ipc_flow_control.c, ipc_priority.c, ipc_deadlock.c,
 * kernel_monitor.c). This test pins their policy logic on the host — no
 * hardware, no SBI, no QEMU — so tools/verify.sh catches regressions
 * before the boot smoke. Mirrors seL4 src/object test discipline:
 * drive the state machine and assert the invariants directly.
 *
 * Build (verify.sh does this):
 *   gcc -Wall -Wextra -Werror -o /tmp/test_ipc_production \
 *       tests/test_ipc_production.c kernel/ipc_flow_control.c \
 *       kernel/ipc_priority.c kernel/ipc_deadlock.c kernel/kernel_monitor.c
 */
#include <stdio.h>

#include "../kernel/ipc_flow_control.h"
#include "../kernel/ipc_deadlock.h"
#include "../kernel/ipc_priority.h"
#include "../kernel/kernel_monitor.h"

/* Console sinks the report paths reference. Stubbed so the module objects
 * link on the host without the kernel console (console.c). */
void kputs(const char *s) { (void)s; }
void kputdec(unsigned long v) { (void)v; }
void kputhex(uint64_t v) { (void)v; }

#define CHECK(c) \
    do { \
        if (!(c)) { \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            return 1; \
        } \
    } while (0)

static int test_flow_control(void)
{
    ipc_fc_stats_t stats;

    ipc_flow_control_init(0); /* default policy */
    CHECK(ipc_flow_control_get_threshold(0) == V2_FLOW_CONTROL_THRESHOLD);

    /* Trigger/clear hysteresis around the threshold. */
    CHECK(ipc_flow_control_should_trigger(0, V2_FLOW_CONTROL_THRESHOLD) == 1);
    CHECK(ipc_flow_control_should_trigger(0, V2_FLOW_CONTROL_THRESHOLD - 1) == 0);
    CHECK(ipc_flow_control_should_clear(0, (V2_FLOW_CONTROL_THRESHOLD * 3) / 4 - 1) == 1);
    CHECK(ipc_flow_control_should_clear(0, (V2_FLOW_CONTROL_THRESHOLD * 3) / 4) == 0);

    /* Out-of-range endpoints fail closed (never index the table). */
    CHECK(ipc_flow_control_should_trigger(-1, 99) == 0);
    CHECK(ipc_flow_control_should_trigger(V2_NEP, 99) == 0);
    CHECK(ipc_flow_control_get_threshold(-1) == V2_FLOW_CONTROL_THRESHOLD);

    /* Adaptive increase: sustained send pressure, no overflow -> +10%. */
    ipc_flow_control_record_send(0);
    ipc_flow_control_adapt(0);
    CHECK(ipc_flow_control_get_threshold(0) == 17); /* 16 * 1100/1000 */

    /* Adaptive decrease: an overflow pulls the threshold back down. */
    ipc_flow_control_record_overflow(0);
    ipc_flow_control_adapt(0);
    CHECK(ipc_flow_control_get_threshold(0) == 15); /* 17 * 900/1000 */

    /* Threshold stays inside [min,max] = [25%,75%] of V2_IPC_Q. */
    for (int i = 0; i < 100; i++) { /* bound: 100 */
        ipc_flow_control_record_send(0);
        ipc_flow_control_adapt(0);
    }
    CHECK(ipc_flow_control_get_threshold(0) <= (V2_IPC_Q * 3) / 4);
    for (int i = 0; i < 100; i++) { /* bound: 100 */
        ipc_flow_control_record_overflow(0);
        ipc_flow_control_adapt(0);
    }
    CHECK(ipc_flow_control_get_threshold(0) >= V2_IPC_Q / 4);

    /* Backpressure set/clear is idempotent and observable. */
    CHECK(ipc_flow_control_backpressure_active(0) == 0);
    ipc_flow_control_set_backpressure(0, 1);
    CHECK(ipc_flow_control_backpressure_active(0) == 1);
    ipc_flow_control_set_backpressure(0, 1); /* idempotent */
    CHECK(ipc_flow_control_backpressure_active(0) == 1);
    ipc_flow_control_set_backpressure(0, 0);
    CHECK(ipc_flow_control_backpressure_active(0) == 0);

    /* Backpressure times out on the tick clock. */
    ipc_flow_control_set_backpressure(0, 1);
    for (int i = 0; i < 101; i++) /* bound: 101 */
        ipc_flow_control_tick();
    CHECK(ipc_flow_control_backpressure_active(0) == 0);

    /* Stats snapshot mirrors state; NULL is tolerated. */
    ipc_flow_control_get_stats(0, &stats);
    CHECK(stats.current_threshold == ipc_flow_control_get_threshold(0));
    ipc_flow_control_get_stats(0, 0); /* must not fault */
    ipc_flow_control_get_stats(-1, &stats); /* invalid ep: no write */

    return 0;
}

static int test_priority(void)
{
    v2_ep_t ep;
    v2_slot_t out;
    uint64_t w[V2_MSG_MAX];
    ipc_priority_stats_t stats;

    ipc_priority_init(0); /* default policy */

    /* Priority metadata round-trips through the high bits of word[0]. */
    w[0] = 0;
    ipc_priority_set_meta(w, IPC_PRIORITY_CRITICAL);
    CHECK(ipc_priority_get_meta(w) == IPC_PRIORITY_CRITICAL);
    ipc_priority_set_meta(w, IPC_PRIORITY_LOW);
    CHECK(ipc_priority_get_meta(w) == IPC_PRIORITY_LOW);
    CHECK(ipc_priority_get_meta(0) == IPC_PRIORITY_NORMAL); /* NULL-safe */

    /* Empty queue selects nothing. */
    v2_ep_init(&ep);
    CHECK(ipc_priority_select_next(&ep, &out) == -1);
    CHECK(ipc_priority_select_next(0, &out) == -1);

    /* Critical is chosen ahead of low regardless of arrival order. */
    w[0] = 0;
    ipc_priority_set_meta(w, IPC_PRIORITY_LOW);
    CHECK(v2_q_send(&ep, 0, w, 1) == V2_OK);
    w[0] = 0;
    ipc_priority_set_meta(w, IPC_PRIORITY_CRITICAL);
    CHECK(v2_q_send(&ep, 1, w, 1) == V2_OK);
    CHECK(ipc_priority_select_next(&ep, &out) == 0);
    CHECK(out.sender == 1);
    CHECK(ipc_priority_get_meta(out.words) == IPC_PRIORITY_CRITICAL);

    /* Per-priority cap (default CRITICAL = 2) is enforced. */
    v2_ep_init(&ep);
    for (int i = 0; i < 2; i++) { /* bound: 2 (critical cap) */
        w[0] = 0;
        ipc_priority_set_meta(w, IPC_PRIORITY_CRITICAL);
        CHECK(v2_q_send(&ep, 0, w, 1) == V2_OK);
    }
    CHECK(ipc_priority_queue_full(&ep, IPC_PRIORITY_CRITICAL) == 1);
    CHECK(ipc_priority_queue_full(&ep, IPC_PRIORITY_NORMAL) == 0);
    CHECK(ipc_priority_queue_full(0, IPC_PRIORITY_CRITICAL) == 1); /* NULL-safe */

    /* Selection is counted in the stats snapshot. */
    ipc_priority_get_stats(&stats);
    CHECK(stats.delivered[IPC_PRIORITY_CRITICAL] >= 1);
    ipc_priority_get_stats(0); /* NULL-safe */

    return 0;
}
static int test_deadlock(void)
{
    int cycle[IPC_DEADLOCK_MAX_THREADS];
    int length;

    ipc_deadlock_init();
    CHECK(ipc_deadlock_check() == 0);
    CHECK(ipc_deadlock_get_cycle(cycle, &length) == 0);

    /* Circular wait A<->B is a cycle. */
    ipc_deadlock_wait_begin(0, 1);
    ipc_deadlock_wait_begin(1, 0);
    CHECK(ipc_deadlock_check() == 1);
    CHECK(ipc_deadlock_get_cycle(cycle, &length) == 1);
    CHECK(length == 2);
    CHECK(cycle[0] == 0 && cycle[1] == 1);

    /* Clearing resets the reported cycle. */
    ipc_deadlock_clear();
    CHECK(ipc_deadlock_get_cycle(cycle, &length) == 0);

    /* A broken chain (wait ended) is not a cycle. */
    ipc_deadlock_init();
    ipc_deadlock_wait_begin(3, 4);
    ipc_deadlock_wait_end(3);
    CHECK(ipc_deadlock_check() == 0);

    /* A long wait trips the timeout path even without a cycle. */
    ipc_deadlock_init();
    ipc_deadlock_wait_begin(5, 6);
    for (int i = 0; i < IPC_DEADLOCK_TIMEOUT_TICKS + 1; i++)
        ipc_deadlock_tick();
    CHECK(ipc_deadlock_check() == 1);

    /* Out-of-range threads are ignored (no OOB edge). */
    ipc_deadlock_init();
    ipc_deadlock_wait_begin(-1, 99);
    ipc_deadlock_wait_begin(IPC_DEADLOCK_MAX_THREADS, 0);
    CHECK(ipc_deadlock_check() == 0);

    return 0;
}

static int test_kernel_monitor(void)
{
    const kernel_subsys_stats_t *s;
    const kernel_global_stats_t *g;
    uint64_t t0, t1;

    kernel_monitor_init();

    /* Success path counts an op and a success. */
    t0 = kernel_monitor_op_start(KERNEL_SUBSYS_DEVICE);
    kernel_monitor_op_end(KERNEL_SUBSYS_DEVICE, t0, 1);
    s = kernel_monitor_get_subsys_stats(KERNEL_SUBSYS_DEVICE);
    CHECK(s != 0);
    CHECK(s->ops_total == 1);
    CHECK(s->ops_success == 1);
    CHECK(s->ops_failed == 0);

    /* Failure path breaks the error down by type. */
    kernel_monitor_op_failure(KERNEL_SUBSYS_CAPS, KERNEL_ERROR_PERMISSION);
    s = kernel_monitor_get_subsys_stats(KERNEL_SUBSYS_CAPS);
    CHECK(s->ops_failed == 1);
    CHECK(s->errors_permission == 1);

    /* Byte accounting. */
    kernel_monitor_bytes(KERNEL_SUBSYS_MEMORY, 4096);
    kernel_monitor_bytes(KERNEL_SUBSYS_MEMORY, 4096);
    s = kernel_monitor_get_subsys_stats(KERNEL_SUBSYS_MEMORY);
    CHECK(s->bytes_processed == 8192);

    /* Out-of-range subsystem is rejected, never indexed. */
    CHECK(kernel_monitor_get_subsys_stats((kernel_subsys_t)99) == 0);
    CHECK(kernel_monitor_get_subsys_stats((kernel_subsys_t)-1) == 0);

    /* Global counters advance with the tick. */
    g = kernel_monitor_get_global_stats();
    t0 = g->uptime_ticks;
    kernel_monitor_tick();
    kernel_monitor_tick();
    t1 = g->uptime_ticks;
    CHECK(t1 == t0 + 2);
    /* op_start (once) is the only thing that advances total_operations;
     * op_failure counts separately in total_errors. */
    CHECK(g->total_operations == 1);
    CHECK(g->total_errors == 1);

    /* Reset clears everything. */
    kernel_monitor_reset();
    s = kernel_monitor_get_subsys_stats(KERNEL_SUBSYS_DEVICE);
    CHECK(s->ops_total == 0);
    CHECK(kernel_monitor_get_global_stats()->total_errors == 0);

    return 0;
}

int main(void)
{
    CHECK(test_flow_control() == 0);
    CHECK(test_priority() == 0);
    CHECK(test_deadlock() == 0);
    CHECK(test_kernel_monitor() == 0);
    printf("test_ipc_production: ALL PASS\n");
    return 0;
}