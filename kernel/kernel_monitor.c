/* kernel_monitor.c - Unified kernel monitoring implementation
 *
 * Provides production-grade monitoring for all kernel subsystems.
 * This is the foundation for observability across the kernel.
 */
#include "kernel_monitor.h"
#include "kinternal.h"
#include <stddef.h> /* NULL (freestanding header; no libc dependency) */
#include <stdint.h>

#if KERNEL_MONITOR_ENABLED

#include "kernel_monitor_state.h"

#include "kernel_monitor_init.h"

#include "kernel_monitor_ops.h"

#include "kernel_monitor_access.h"

#include "kernel_monitor_print.h"

#include "kernel_monitor_tick.h"

#endif /* KERNEL_MONITOR_ENABLED */
