/* syscall_qube.c - qube lifecycle INVOKE ops: QCREATE/QDESTROY.
 *
 * Split out of syscall.c (SOLID Sprint 1b, production-ready): one file per
 * INVOKE operation class, mirroring seL4's src/object organization.
 * Operation classes are disjoint; syscall.c dispatches via handles(). */
#include <stdint.h>

#include "caps.h"
#include "elf.h"
#include "frames.h"
#include "initrd.h"
#include "ipc_deadlock.h"
#include "irq.h"
#include "kinternal.h"
#include "qube.h"
#include "services.h" /* v2_qube_label_next: fresh labels skip boot-placed qubes */

#include "syscall_qube_reclaim.h"

int syscall_qube_handles(uint64_t op)
{
    switch (op)
    {
    case V2_INV_QCREATE:
        return 1;
    case V2_INV_QDESTROY:
        return 1;
    default:
        return 0;
    }
}

long syscall_qube_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3)
{
    long rc = V2_ERR_INVALID;
    (void)a1;
    (void)a2;
    (void)a3;
    switch (op)
    {
#include "syscall_qube_qcreate.h"
#include "syscall_qube_qdestroy.h"
    default:
        rc = V2_ERR_INVALID;
        break;
    }
    return rc;
}
