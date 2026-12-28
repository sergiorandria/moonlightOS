/*
 * kernel_monitor_state.h - subsystem and global statistics state.
 *
 * Verbatim split from kernel_monitor.c; included only by
 * kernel_monitor.c inside the KERNEL_MONITOR_ENABLED gate. Not
 * standalone: shares subsystem and global stats in this TU.
 */
#ifndef KERNEL_MONITOR_STATE_H
#define KERNEL_MONITOR_STATE_H

static kernel_subsys_stats_t subsys_stats[KERNEL_MONITOR_MAX_SUBSYSTEMS];
static kernel_global_stats_t global_stats;
static uint64_t tick_counter = 0;

#endif /* KERNEL_MONITOR_STATE_H */
