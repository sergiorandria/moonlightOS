/* ipc_monitor.c - IPC monitoring implementation
 *
 * Low-overhead monitoring hooks for production observability.
 * Statistics are kept in kernel memory and can be queried via
 * a monitoring syscall or debug interface.
 */
#include "ipc_monitor.h"
#include "ipc.h"
#include "klog.h" /* kputs/kputdec/kputhex: one home for the console API */
#include <stddef.h>
#include <stdint.h>

#if IPC_MONITOR_ENABLED

/* Per-endpoint statistics array */
ipc_ep_stats_t ipc_mon_stats[IPC_MONITOR_MAX_EPS];

/* Global statistics */
ipc_global_stats_t ipc_mon_global;

/* ============================================================================
 * Initialization
 * ============================================================================ */
void ipc_monitor_init(void) {
    for (int i = 0; i < IPC_MONITOR_MAX_EPS; i++) {
        ipc_mon_stats[i].current_depth = 0;
        ipc_mon_stats[i].max_depth = 0;
        ipc_mon_stats[i].depth_samples = 0;
        ipc_mon_stats[i].messages_sent = 0;
        ipc_mon_stats[i].messages_received = 0;
        ipc_mon_stats[i].messages_dropped = 0;
        ipc_mon_stats[i].errors_invalid_ep = 0;
        ipc_mon_stats[i].errors_invalid_range = 0;
        ipc_mon_stats[i].errors_overflow = 0;
        ipc_mon_stats[i].errors_truncation = 0;
        ipc_mon_stats[i].errors_qube_denied = 0;
        ipc_mon_stats[i].flow_control_trigger = 0;
        ipc_mon_stats[i].flow_control_clear = 0;
        ipc_mon_stats[i].latency_sum = 0;
        ipc_mon_stats[i].latency_count = 0;
        ipc_mon_stats[i].latency_min = ~0ULL;  /* Max uint64 */
        ipc_mon_stats[i].latency_max = 0;
        ipc_mon_stats[i].waiters_queued = 0;
        ipc_mon_stats[i].max_waiters = 0;
    }

    ipc_mon_global.total_syscalls = 0;
    ipc_mon_global.syscalls_send = 0;
    ipc_mon_global.syscalls_recv = 0;
    ipc_mon_global.syscalls_notify = 0;
    ipc_mon_global.syscalls_wait = 0;
    ipc_mon_global.direct_deliveries = 0;
    ipc_mon_global.queued_deliveries = 0;
    ipc_mon_global.blocking_waits = 0;
    ipc_mon_global.nonblocking_waits = 0;
}

/* ============================================================================
 * Queue Depth Tracking
 * ============================================================================ */
/* ============================================================================
 * Message Counters
 * ============================================================================ */
/* ============================================================================
 * Error Tracking
 * ============================================================================ */
void ipc_monitor_error(int ep, int error_type) {
    if (ep < 0 || ep >= IPC_MONITOR_MAX_EPS)
        return;

    switch (error_type) {
        case IPC_ERROR_INVALID_EP:
            ipc_mon_stats[ep].errors_invalid_ep++;
            break;
        case IPC_ERROR_INVALID_RANGE:
            ipc_mon_stats[ep].errors_invalid_range++;
            break;
        case IPC_ERROR_OVERFLOW:
            ipc_mon_stats[ep].errors_overflow++;
            break;
        case IPC_ERROR_TRUNCATION:
            ipc_mon_stats[ep].errors_truncation++;
            break;
        case IPC_ERROR_QUBE_DENIED:
            ipc_mon_stats[ep].errors_qube_denied++;
            break;
    }
}

/* ============================================================================
 * Flow Control Tracking
 * ============================================================================ */
/* ============================================================================
 * Latency Tracking
 * ============================================================================ */
void ipc_monitor_latency_sample(int ep, uint64_t latency_us) {
    if (ep < 0 || ep >= IPC_MONITOR_MAX_EPS)
        return;

    ipc_mon_stats[ep].latency_sum += latency_us;
    ipc_mon_stats[ep].latency_count++;

    if (latency_us < ipc_mon_stats[ep].latency_min) {
        ipc_mon_stats[ep].latency_min = latency_us;
    }

    if (latency_us > ipc_mon_stats[ep].latency_max) {
        ipc_mon_stats[ep].latency_max = latency_us;
    }
}

/* ============================================================================
 * Waiter Tracking
 * ============================================================================ */
/* ============================================================================
 * Delivery Type Tracking
 * ============================================================================ */
/* ============================================================================
 * Syscall Tracking
 * ============================================================================ */
/* ============================================================================
 * Statistics Access
 * ============================================================================ */
const ipc_ep_stats_t *ipc_monitor_get_ep_stats(int ep) {
    if (ep < 0 || ep >= IPC_MONITOR_MAX_EPS)
        return NULL;

    return &ipc_mon_stats[ep];
}

const ipc_global_stats_t *ipc_monitor_get_global_stats(void) {
    return &ipc_mon_global;
}

/* ============================================================================
 * Statistics Summary
 * ============================================================================ */
void ipc_monitor_print_summary(void) {
    kputs("\n=== IPC Monitoring Summary ===\n");

    /* Global statistics */
    kputs("Total syscalls: ");
    kputdec(ipc_mon_global.total_syscalls);
    kputs("\n");

    kputs("  SEND: ");
    kputdec(ipc_mon_global.syscalls_send);
    kputs("\n");

    kputs("  RECV: ");
    kputdec(ipc_mon_global.syscalls_recv);
    kputs("\n");

    kputs("  NOTIFY: ");
    kputdec(ipc_mon_global.syscalls_notify);
    kputs("\n");

    kputs("  WAIT: ");
    kputdec(ipc_mon_global.syscalls_wait);
    kputs("\n");

    kputs("Direct deliveries: ");
    kputdec(ipc_mon_global.direct_deliveries);
    kputs("\n");

    kputs("Queued deliveries: ");
    kputdec(ipc_mon_global.queued_deliveries);
    kputs("\n");

    /* Per-endpoint statistics */
    for (int i = 0; i < IPC_MONITOR_MAX_EPS; i++) {
        if (ipc_mon_stats[i].messages_sent == 0 && ipc_mon_stats[i].messages_received == 0)
            continue;  /* Skip unused endpoints */

        kputs("\n--- EP ");
        kputdec((unsigned long)i);
        kputs(" ---\n");

        kputs("  Messages sent: ");
        kputdec(ipc_mon_stats[i].messages_sent);
        kputs("\n");

        kputs("  Messages received: ");
        kputdec(ipc_mon_stats[i].messages_received);
        kputs("\n");

        kputs("  Messages dropped: ");
        kputdec(ipc_mon_stats[i].messages_dropped);
        kputs("\n");

        kputs("  Max queue depth: ");
        kputdec(ipc_mon_stats[i].max_depth);
        kputs("\n");

        kputs("  Max waiters: ");
        kputdec(ipc_mon_stats[i].max_waiters);
        kputs("\n");

        if (ipc_mon_stats[i].errors_invalid_ep > 0 ||
            ipc_mon_stats[i].errors_invalid_range > 0 ||
            ipc_mon_stats[i].errors_overflow > 0 ||
            ipc_mon_stats[i].errors_truncation > 0) {
            kputs("  Errors:\n");
            if (ipc_mon_stats[i].errors_invalid_ep > 0) {
                kputs("    Invalid EP: ");
                kputdec(ipc_mon_stats[i].errors_invalid_ep);
                kputs("\n");
            }
            if (ipc_mon_stats[i].errors_invalid_range > 0) {
                kputs("    Invalid range: ");
                kputdec(ipc_mon_stats[i].errors_invalid_range);
                kputs("\n");
            }
            if (ipc_mon_stats[i].errors_overflow > 0) {
                kputs("    Overflow: ");
                kputdec(ipc_mon_stats[i].errors_overflow);
                kputs("\n");
            }
            if (ipc_mon_stats[i].errors_truncation > 0) {
                kputs("    Truncation: ");
                kputdec(ipc_mon_stats[i].errors_truncation);
                kputs("\n");
            }
        }

        if (ipc_mon_stats[i].latency_count > 0) {
            kputs("  Latency (us):\n");
            kputs("    Avg: ");
            kputdec(ipc_mon_stats[i].latency_sum / ipc_mon_stats[i].latency_count);
            kputs("\n");
            kputs("    Min: ");
            kputdec(ipc_mon_stats[i].latency_min);
            kputs("\n");
            kputs("    Max: ");
            kputdec(ipc_mon_stats[i].latency_max);
            kputs("\n");
        }
    }

    kputs("\n=== End IPC Summary ===\n");
}

/* ============================================================================
 * Reset Statistics
 * ============================================================================ */
void ipc_monitor_reset(void) {
    ipc_monitor_init();
}

#endif /* IPC_MONITOR_ENABLED */
