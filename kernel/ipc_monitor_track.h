/*
 * ipc_monitor_track.h - error classification and latency sampling.
 *
 * Verbatim split from ipc_monitor.c; included only by ipc_monitor.c
 * inside the IPC_MONITOR_ENABLED gate. Not standalone: shares
 * endpoint and global statistics in this TU.
 */
#ifndef IPC_MONITOR_TRACK_H
#define IPC_MONITOR_TRACK_H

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

#endif /* IPC_MONITOR_TRACK_H */
