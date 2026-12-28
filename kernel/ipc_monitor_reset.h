/*
 * ipc_monitor_reset.h - statistics reset through initialization.
 *
 * Verbatim split from ipc_monitor.c; included only by ipc_monitor.c
 * inside the IPC_MONITOR_ENABLED gate. Not standalone: shares
 * endpoint and global statistics in this TU.
 */
#ifndef IPC_MONITOR_RESET_H
#define IPC_MONITOR_RESET_H

/* ============================================================================
 * Reset Statistics
 * ============================================================================ */
void ipc_monitor_reset(void) {
    ipc_monitor_init();
}

#endif /* IPC_MONITOR_RESET_H */
