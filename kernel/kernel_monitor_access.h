/*
 * kernel_monitor_access.h - typed statistics accessors.
 *
 * Verbatim split from kernel_monitor.c; included only by
 * kernel_monitor.c inside the KERNEL_MONITOR_ENABLED gate. Not
 * standalone: shares subsystem and global stats in this TU.
 */
#ifndef KERNEL_MONITOR_ACCESS_H
#define KERNEL_MONITOR_ACCESS_H

/* ============================================================================
 * Statistics Access
 * ============================================================================ */
const kernel_subsys_stats_t *kernel_monitor_get_subsys_stats(kernel_subsys_t subsys) {
    if (subsys < 0 || subsys >= KERNEL_SUBSYS_MAX) {
        return NULL;
    }
    return &subsys_stats[subsys];
}

const kernel_global_stats_t *kernel_monitor_get_global_stats(void) {
    return &global_stats;
}

#endif /* KERNEL_MONITOR_ACCESS_H */
