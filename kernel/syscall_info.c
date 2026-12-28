/* syscall_info.c - V2_INV_SYSINFO: one read-only kernel state snapshot.
 *
 * Split out of syscall.c (one file per INVOKE operation class, like
 * syscall_cap/mem/proc/qube). The snapshot is the honest replacement for
 * the shell's fabricated ps/mem/ipc tables (production-readiness S4/R4.2).
 *
 * Access policy: V2_T_INIT only. The snapshot exposes thread PCs, qube
 * labels and per-thread resource counts, which are not public information;
 * the shell is the machine's init and the only consumer. Everyone else
 * gets V2_ERR_INVALID, exactly like an unknown op.
 */
#include <stdint.h>

#include "ipc.h"
#include "kinternal.h"
#include "supervise.h"
#include "kernel_monitor.h"
#include "sysinfo.h"

#include "syscall_info_snapshot.h"

#include "syscall_info_fill.h"

#include "syscall_info_klog_buffer.h"

int syscall_info_handles(uint64_t op)
{
    return op == V2_INV_SYSINFO || op == V2_INV_SELF || op == V2_INV_TIMEBASE || op == V2_INV_KLOG ||
           op == V2_INV_RESPAWN;
}

long syscall_info_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3)
{
    (void)a3; /* reserved */
#include "syscall_info_self.h"
#include "syscall_info_respawn.h"
#include "syscall_info_klog.h"
#include "syscall_info_sysinfo.h"
}
