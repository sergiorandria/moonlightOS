/* sysinfo.h - userspace mirror of the kernel SYSINFO snapshot.
 *
 * Kernel source of truth: kernel/sysinfo.h (V2_INV_SYSINFO). tests/test_abi_sync.c
 * static-asserts sizeof, field offsets, the magic/version and the state
 * constants, so this copy cannot drift silently.
 *
 * The shell uses it for ps/mem/ipc: those commands used to print fabricated
 * tables when no hook was installed (production-readiness S4 / R4.2).
 */
#ifndef ML_SYSINFO_H
#define ML_SYSINFO_H

#include <stdint.h>

#define ML_SYSINFO_MAGIC 0x4d53494e464f31ULL /* "MSINFO1" */
#define ML_SYSINFO_VERSION 1
#define ML_SYSINFO_TASKS 16
#define ML_SYSINFO_EPS 16

/* Thread states, mirroring T_* in kernel/kinternal.h. */
#define ML_TASK_RUNNABLE 0
#define ML_TASK_PARKED 1
#define ML_TASK_BLOCKED 2
#define ML_TASK_DEAD 3

/* Blocking reason, mirroring V2_WK_* in kernel/ipc.h. */
#define ML_WAIT_NONE 0
#define ML_WAIT_SEND 1
#define ML_WAIT_RECV 2
#define ML_WAIT_IRQ 3

typedef struct
{
    uint64_t state;
    uint64_t wait_kind;
    uint64_t sepc;
    uint64_t qube;
    uint64_t caps_used;
    uint64_t frames_used;
    uint64_t notify;
    uint64_t reserved;
} ml_sysinfo_task_t;

typedef struct
{
    uint64_t magic;
    uint64_t version;
    uint64_t uptime_ticks;
    uint64_t uptime_ms;
    uint64_t frames_total;
    uint64_t frames_free;
    uint64_t threads_total;
    uint64_t endpoints_total;
    uint64_t ipc_send_queued;
    uint64_t ipc_recv_waiting;
    uint64_t reserved[6];
    ml_sysinfo_task_t task[ML_SYSINFO_TASKS];
} ml_sysinfo_t;

#endif /* ML_SYSINFO_H */
