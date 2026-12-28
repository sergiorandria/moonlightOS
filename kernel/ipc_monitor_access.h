/*
 * ipc_monitor_access.h - typed statistics accessors.
 *
 * Verbatim split from ipc_monitor.c; included only by ipc_monitor.c
 * inside the IPC_MONITOR_ENABLED gate. Not standalone: shares
 * endpoint and global statistics in this TU.
 */
#ifndef IPC_MONITOR_ACCESS_H
#define IPC_MONITOR_ACCESS_H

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

#endif /* IPC_MONITOR_ACCESS_H */
