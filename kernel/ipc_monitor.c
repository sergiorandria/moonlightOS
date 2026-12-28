/* ipc_monitor.c - IPC monitoring implementation
 *
 * Low-overhead monitoring hooks for production observability.
 * Statistics are kept in kernel memory and can be queried via
 * a monitoring syscall or debug interface.
 */
#include "ipc_monitor.h"
#include "ipc.h"
#include "klog.h" /* kputs/kputdec/kputhex: one home for the console API */
#include <stddef.h>
#include <stdint.h>

#if IPC_MONITOR_ENABLED

#include "ipc_monitor_state.h"

#include "ipc_monitor_init.h"

#include "ipc_monitor_track.h"

#include "ipc_monitor_access.h"

#include "ipc_monitor_print.h"

#include "ipc_monitor_reset.h"

#endif /* IPC_MONITOR_ENABLED */
