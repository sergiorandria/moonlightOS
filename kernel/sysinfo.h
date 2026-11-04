/* sysinfo.h - read-only kernel state snapshot (V2_INV_SYSINFO).
 *
 * The shipped shell's ps/mem/ipc commands used to print fabricated tables
 * when no hook was installed (production-readiness finding S4 / R4.2).
 * This is the kernel side of the real thing: one fixed, versioned struct
 * copied into the caller's VSpace.
 *
 * Userspace mirrors this layout in userspace/include/services/sysinfo.h;
 * tests/test_abi_sync.c pins size, offsets and the state constants so the
 * two copies cannot drift silently.
 *
 * ABI: V2_INVOKE(V2_INV_SYSINFO, a1 = user buffer, a2 = sizeof(v2_sysinfo_t)).
 * a3 is reserved and ignored. The buffer must lie in the caller's live
 * frame window and be 8-byte aligned (v2_range_ok). Only V2_T_INIT (the
 * shell) may call it: thread PCs and qube labels are not public to every
 * compartment.
 */
#ifndef V2_SYSINFO_H
#define V2_SYSINFO_H

#include <stdint.h>

#define V2_SYSINFO_MAGIC 0x4d53494e464f31ULL /* "MSINFO1" */
#define V2_SYSINFO_VERSION 1

/* Capacity bounds, not live counts: the kernel zero-fills the tail. Both
 * are >= the real maxima (V2_CAP_THREADS = 11, V2_NEP = 11) so a thread or
 * endpoint added without touching this ABI still fits. */
#define V2_SYSINFO_TASKS 16
#define V2_SYSINFO_EPS 16

/* Per-thread snapshot. state uses T_* from kinternal.h, wait_kind uses
 * V2_WK_* from ipc.h; both are mirrored as ML_TASK_ / ML_WAIT_ constants
 * for userspace. sepc is the thread's saved user PC (0 before it first
 * runs). */
typedef struct
{
    uint64_t state;
    uint64_t wait_kind;
    uint64_t sepc;
    uint64_t qube;
    uint64_t caps_used;   /* valid capability slots */
    uint64_t frames_used; /* valid VSpace mappings */
    uint64_t notify;      /* pending signal bits */
    uint64_t reserved;
} v2_sysinfo_task_t;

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
    uint64_t ipc_send_queued;  /* sum of endpoint send-queue depths */
    uint64_t ipc_recv_waiting; /* threads blocked in RECV */
    uint64_t reserved[6];
    v2_sysinfo_task_t task[V2_SYSINFO_TASKS];
} v2_sysinfo_t;

#endif /* V2_SYSINFO_H */
