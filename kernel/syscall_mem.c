/* syscall_mem.c - frame content lifecycle (release/teardown) + word-model INVOKE ops: WRITE/READ/FRAME_PA.
 *
 * Split out of syscall.c (SOLID Sprint 1b, production-ready): one file per
 * INVOKE operation class, mirroring seL4's src/object organization.
 * Operation classes are disjoint; syscall.c dispatches via handles(). */
#include <stdint.h>

#include "caps.h"
#include "kinternal.h"

#include "syscall_mem_release.h"

#include "syscall_mem_teardown.h"
int syscall_mem_handles(uint64_t op)
{
    switch (op)
    {
    case V2_INV_WRITE:
        return 1;
    case V2_INV_READ:
        return 1;
    case V2_INV_FRAME_PA:
        return 1;
    default:
        return 0;
    }
}

long syscall_mem_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3)
{
    long rc = V2_ERR_INVALID;
    (void)a1;
    (void)a2;
    (void)a3;
    switch (op)
    {
#include "syscall_mem_write.h"
#include "syscall_mem_read.h"
#include "syscall_mem_frame_pa.h"
    default:
        rc = V2_ERR_INVALID;
        break;
    }
    return rc;
}
