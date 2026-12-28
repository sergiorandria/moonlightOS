/*
 * kernel_monitor_init.h - monitoring initialization.
 *
 * Verbatim split from kernel_monitor.c; included only by
 * kernel_monitor.c inside the KERNEL_MONITOR_ENABLED gate. Not
 * standalone: shares subsystem and global stats in this TU.
 */
#ifndef KERNEL_MONITOR_INIT_H
#define KERNEL_MONITOR_INIT_H

/* ============================================================================
 * Initialization
 * ============================================================================ */
void kernel_monitor_init(void) {
    /* Verification marker: confirms monitoring subsystem initialized */
    kputs("[monitor] init\n");
    for (int i = 0; i < KERNEL_MONITOR_MAX_SUBSYSTEMS; i++) {
        subsys_stats[i].ops_total = 0;
        subsys_stats[i].ops_success = 0;
        subsys_stats[i].ops_failed = 0;
        subsys_stats[i].ops_timeout = 0;
        subsys_stats[i].time_total = 0;
        subsys_stats[i].time_min = ~0ULL;
        subsys_stats[i].time_max = 0;
        subsys_stats[i].time_samples = 0;
        subsys_stats[i].bytes_processed = 0;
        subsys_stats[i].bytes_allocated = 0;
        subsys_stats[i].bytes_freed = 0;
        subsys_stats[i].errors_invalid = 0;
        subsys_stats[i].errors_overflow = 0;
        subsys_stats[i].errors_permission = 0;
        subsys_stats[i].errors_timeout = 0;
        subsys_stats[i].errors_other = 0;

        /* Initialize subsystem-specific stats */
        subsys_stats[i].device.devices_discovered = 0;
        subsys_stats[i].device.devices_initialized = 0;
        subsys_stats[i].device.devices_failed = 0;

        subsys_stats[i].irq.irq_total = 0;
        subsys_stats[i].irq.irq_handled = 0;
        subsys_stats[i].irq.irq_spurious = 0;
        subsys_stats[i].irq.irq_nested = 0;

        subsys_stats[i].memory.frames_allocated = 0;
        subsys_stats[i].memory.frames_freed = 0;
        subsys_stats[i].memory.frames_leaked = 0;
        subsys_stats[i].memory.allocation_failures = 0;

        subsys_stats[i].caps.caps_created = 0;
        subsys_stats[i].caps.caps_deleted = 0;
        subsys_stats[i].caps.caps_revoked = 0;
        subsys_stats[i].caps.cap_derivation_failures = 0;

        subsys_stats[i].sched.switches_total = 0;
        subsys_stats[i].sched.switches_preemptive = 0;
        subsys_stats[i].sched.switches_voluntary = 0;
        subsys_stats[i].sched.threads_blocked = 0;

        subsys_stats[i].elf.elfs_loaded = 0;
        subsys_stats[i].elf.elfs_failed = 0;
        subsys_stats[i].elf.spawns_total = 0;
        subsys_stats[i].elf.spawns_failed = 0;

        subsys_stats[i].qube.qube_creates = 0;
        subsys_stats[i].qube.qube_destroys = 0;
        subsys_stats[i].qube.xcross_allowed = 0;
        subsys_stats[i].qube.xcross_denied = 0;
    }

    global_stats.uptime_ticks = 0;
    global_stats.uptime_ms = 0;
    global_stats.total_operations = 0;
    global_stats.total_errors = 0;
    global_stats.boot_time = tick_counter;
}

#endif /* KERNEL_MONITOR_INIT_H */
