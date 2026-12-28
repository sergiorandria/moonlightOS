/*
 * ipc_monitor_init.h - statistics initialization.
 *
 * Verbatim split from ipc_monitor.c; included only by ipc_monitor.c
 * inside the IPC_MONITOR_ENABLED gate. Not standalone: shares
 * endpoint and global statistics in this TU.
 */
#ifndef IPC_MONITOR_INIT_H
#define IPC_MONITOR_INIT_H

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

#endif /* IPC_MONITOR_INIT_H */
