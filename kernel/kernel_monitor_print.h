/*
 * kernel_monitor_print.h - monitoring summary printer.
 *
 * Verbatim split from kernel_monitor.c; included only by
 * kernel_monitor.c inside the KERNEL_MONITOR_ENABLED gate. Not
 * standalone: shares subsystem and global stats in this TU.
 */
#ifndef KERNEL_MONITOR_PRINT_H
#define KERNEL_MONITOR_PRINT_H

/* ============================================================================
 * Print Summary
 * ============================================================================ */
void kernel_monitor_print_summary(void) {
    kputs("\n=== Kernel Monitoring Summary ===\n");

    kputs("Uptime: ");
    kputdec(global_stats.uptime_ticks);
    kputs(" ticks\n");

    kputs("Total operations: ");
    kputdec(global_stats.total_operations);
    kputs("\n");

    kputs("Total errors: ");
    kputdec(global_stats.total_errors);
    kputs("\n");

    kputs("\n--- Subsystem Statistics ---\n");

    const char *subsys_names[] = {
        "Device", "IRQ", "Memory", "Caps", "Sched",
        "ELF", "Qube", "Console", "PCI", "Virtio"
    };
    /* K11: the report indexes this table by subsystem id, so the table and
     * the enum must not drift apart (stats are enum-bounded above). */
    _Static_assert(sizeof(subsys_names) / sizeof(subsys_names[0]) == KERNEL_SUBSYS_MAX,
                   "subsys_names must cover exactly KERNEL_SUBSYS_MAX entries");

    for (int i = 0; i < KERNEL_SUBSYS_MAX; i++) {
        if (subsys_stats[i].ops_total == 0) {
            continue;  /* Skip unused subsystems */
        }

        kputs("\n");
        kputs(subsys_names[i]);
        kputs(":\n");

        kputs("  Operations: ");
        kputdec(subsys_stats[i].ops_total);
        kputs(" (success: ");
        kputdec(subsys_stats[i].ops_success);
        kputs(", failed: ");
        kputdec(subsys_stats[i].ops_failed);
        kputs(")\n");

        if (subsys_stats[i].time_samples > 0) {
            kputs("  Avg time: ");
            kputdec(subsys_stats[i].time_total / subsys_stats[i].time_samples);
            kputs(" ticks\n");
        }

        if (subsys_stats[i].errors_invalid > 0 ||
            subsys_stats[i].errors_overflow > 0 ||
            subsys_stats[i].errors_permission > 0 ||
            subsys_stats[i].errors_timeout > 0) {
            kputs("  Errors:\n");
            if (subsys_stats[i].errors_invalid > 0) {
                kputs("    Invalid: ");
                kputdec(subsys_stats[i].errors_invalid);
                kputs("\n");
            }
            if (subsys_stats[i].errors_overflow > 0) {
                kputs("    Overflow: ");
                kputdec(subsys_stats[i].errors_overflow);
                kputs("\n");
            }
            if (subsys_stats[i].errors_permission > 0) {
                kputs("    Permission: ");
                kputdec(subsys_stats[i].errors_permission);
                kputs("\n");
            }
            if (subsys_stats[i].errors_timeout > 0) {
                kputs("    Timeout: ");
                kputdec(subsys_stats[i].errors_timeout);
                kputs("\n");
            }
        }

        /* Subsystem-specific metrics */
        if (i == KERNEL_SUBSYS_DEVICE) {
            kputs("  Devices discovered: ");
            kputdec(subsys_stats[i].device.devices_discovered);
            kputs("\n");
            kputs("  Devices initialized: ");
            kputdec(subsys_stats[i].device.devices_initialized);
            kputs("\n");
            kputs("  Devices failed: ");
            kputdec(subsys_stats[i].device.devices_failed);
            kputs("\n");
        }
    }

    kputs("\n=== End Monitoring Summary ===\n");
}

#endif /* KERNEL_MONITOR_PRINT_H */
