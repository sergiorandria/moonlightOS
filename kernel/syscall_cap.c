/* syscall_cap.c - capability rights/topology INVOKE ops: MINT/GRANT/MAP/UNMAP/REVOKE/PT_ALLOC.
 *
 * Split out of syscall.c (SOLID Sprint 1b, production-ready): one file per
 * INVOKE operation class, mirroring seL4's src/object organization.
 * Operation classes are disjoint; syscall.c dispatches via handles(). */
#include <stdint.h>

#include "caps.h"
#include "kinternal.h"
int syscall_cap_handles(uint64_t op)
{
    switch (op)
    {
    case V2_INV_MINT:
        return 1;
    case V2_INV_GRANT:
        return 1;
    case V2_INV_MAP:
        return 1;
    case V2_INV_UNMAP:
        return 1;
    case V2_INV_REVOKE:
        return 1;
    case V2_INV_PT_ALLOC:
        return 1;
    case V2_INV_PT_FREE:
        return 1;
    default:
        return 0;
    }
}

long syscall_cap_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3)
{
    long rc = V2_ERR_INVALID;
    (void)a1;
    (void)a2;
    (void)a3;
    switch (op)
    {
#include "syscall_cap_mint.h"
#include "syscall_cap_map.h"
#include "syscall_cap_unmap.h"
#include "syscall_cap_revoke.h"
#include "syscall_cap_pt.h"
    default:
        rc = V2_ERR_INVALID;
        break;
    }
    return rc;
}
