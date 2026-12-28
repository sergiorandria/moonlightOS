/*
 * kernel_monitor_ops.h - operation timing, errors, bytes and device metrics.
 *
 * Verbatim split from kernel_monitor.c; included only by
 * kernel_monitor.c inside the KERNEL_MONITOR_ENABLED gate. Not
 * standalone: shares subsystem and global stats in this TU.
 */
#ifndef KERNEL_MONITOR_OPS_H
#define KERNEL_MONITOR_OPS_H

/* ============================================================================
 * Operation Tracking
 * ============================================================================ */
uint64_t kernel_monitor_op_start(kernel_subsys_t subsys) {
    if (subsys < 0 || subsys >= KERNEL_SUBSYS_MAX) {
        return 0;
    }
    subsys_stats[subsys].ops_total++;
    global_stats.total_operations++;
    return tick_counter;  /* Simplified time source */
}

void kernel_monitor_op_end(kernel_subsys_t subsys, uint64_t start, int success) {
    if (subsys < 0 || subsys >= KERNEL_SUBSYS_MAX) {
        return;
    }

    uint64_t duration = tick_counter - start;
    subsys_stats[subsys].time_total += duration;
    subsys_stats[subsys].time_samples++;

    if (duration < subsys_stats[subsys].time_min) {
        subsys_stats[subsys].time_min = duration;
    }
    if (duration > subsys_stats[subsys].time_max) {
        subsys_stats[subsys].time_max = duration;
    }

    if (success) {
        subsys_stats[subsys].ops_success++;
    } else {
        subsys_stats[subsys].ops_failed++;
        global_stats.total_errors++;
    }
}

void kernel_monitor_op_success(kernel_subsys_t subsys) {
    if (subsys < 0 || subsys >= KERNEL_SUBSYS_MAX) {
        return;
    }
    subsys_stats[subsys].ops_success++;
}

void kernel_monitor_op_failure(kernel_subsys_t subsys, int error_type) {
    if (subsys < 0 || subsys >= KERNEL_SUBSYS_MAX) {
        return;
    }

    subsys_stats[subsys].ops_failed++;
    global_stats.total_errors++;

    switch (error_type) {
        case KERNEL_ERROR_INVALID:
            subsys_stats[subsys].errors_invalid++;
            break;
        case KERNEL_ERROR_OVERFLOW:
            subsys_stats[subsys].errors_overflow++;
            break;
        case KERNEL_ERROR_PERMISSION:
            subsys_stats[subsys].errors_permission++;
            break;
        case KERNEL_ERROR_TIMEOUT:
            subsys_stats[subsys].errors_timeout++;
            break;
        default:
            subsys_stats[subsys].errors_other++;
            break;
    }
}

void kernel_monitor_bytes(kernel_subsys_t subsys, uint64_t bytes) {
    if (subsys < 0 || subsys >= KERNEL_SUBSYS_MAX) {
        return;
    }
    subsys_stats[subsys].bytes_processed += bytes;
}

/* Device-specific metrics */
void kernel_monitor_device_discovered(kernel_subsys_t subsys) {
    if (subsys < 0 || subsys >= KERNEL_SUBSYS_MAX) {
        return;
    }
    subsys_stats[subsys].device.devices_discovered++;
}

void kernel_monitor_device_initialized(kernel_subsys_t subsys) {
    if (subsys < 0 || subsys >= KERNEL_SUBSYS_MAX) {
        return;
    }
    subsys_stats[subsys].device.devices_initialized++;
}

void kernel_monitor_device_failed(kernel_subsys_t subsys) {
    if (subsys < 0 || subsys >= KERNEL_SUBSYS_MAX) {
        return;
    }
    subsys_stats[subsys].device.devices_failed++;
}

#endif /* KERNEL_MONITOR_OPS_H */
