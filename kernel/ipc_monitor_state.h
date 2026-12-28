/*
 * ipc_monitor_state.h - per-endpoint and global statistics storage.
 *
 * Verbatim split from ipc_monitor.c; included only by ipc_monitor.c
 * inside the IPC_MONITOR_ENABLED gate. Not standalone: shares
 * endpoint and global statistics in this TU.
 */
#ifndef IPC_MONITOR_STATE_H
#define IPC_MONITOR_STATE_H

/* Per-endpoint statistics array */
ipc_ep_stats_t ipc_mon_stats[IPC_MONITOR_MAX_EPS];

/* Global statistics */
ipc_global_stats_t ipc_mon_global;

#endif /* IPC_MONITOR_STATE_H */
