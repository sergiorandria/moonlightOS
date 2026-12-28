/*
 * ipc_monitor_print.h - summary printing.
 *
 * Verbatim split from ipc_monitor.c; included only by ipc_monitor.c
 * inside the IPC_MONITOR_ENABLED gate. Not standalone: shares
 * endpoint and global statistics in this TU.
 */
#ifndef IPC_MONITOR_PRINT_H
#define IPC_MONITOR_PRINT_H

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

#endif /* IPC_MONITOR_PRINT_H */
