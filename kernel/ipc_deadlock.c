/* ipc_deadlock.c - Deadlock detection implementation
 *
 * Implements wait-for graph tracking and cycle detection.
 * Uses DFS-based cycle detection with timeout-based recovery.
 */
#include "ipc_deadlock.h"
#include "klog.h" /* kputs/kputdec: one home for the console API */
#include <stdint.h>

#if IPC_DEADLOCK_ENABLED

#include "ipc_deadlock_state.h"

#include "ipc_deadlock_init.h"

#include "ipc_deadlock_wait.h"

#include "ipc_deadlock_dfs.h"

#include "ipc_deadlock_check.h"

#include "ipc_deadlock_break.h"

#include "ipc_deadlock_print.h"

#endif /* IPC_DEADLOCK_ENABLED */
