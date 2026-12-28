/* syscall_proc.c - loader + process lifecycle INVOKE ops: ELF_CHECK/ELF_MAP/SPAWN/FORK/EXEC.
 *
 * Split out of syscall.c (SOLID Sprint 1b, production-ready): one file per
 * INVOKE operation class, mirroring seL4's src/object organization.
 * Operation classes are disjoint; syscall.c dispatches via handles(). */
#include <stdint.h>

#include "caps.h"
#include "kinternal.h"
#include "elf.h"
#include "frames.h"
#include "initrd.h"
#include "linux_abi.h" /* the personality tag LINUX_SPAWN installs */

int syscall_proc_handles(uint64_t op)
{
    switch (op)
    {
    case V2_INV_ELF_CHECK:
        return 1;
    case V2_INV_ELF_MAP:
        return 1;
    case V2_INV_SPAWN:
    case V2_INV_LINUX_SPAWN: /* SPAWN + a personality tag on the child */
        return 1;
    case V2_INV_FORK:
        return 1;
    case V2_INV_EXEC:
        return 1;
    default:
        return 0;
    }
}

long syscall_proc_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3)
{
    long rc = V2_ERR_INVALID;
    (void)a1;
    (void)a2;
    (void)a3;
    switch (op)
    {
#include "syscall_proc_elf_check.h"
#include "syscall_proc_elf_map.h"
#include "syscall_proc_spawn.h"
#include "syscall_proc_fork.h"
#include "syscall_proc_exec.h"
    default:
        rc = V2_ERR_INVALID;
        break;
    }
    /* LINUX_SPAWN is SPAWN plus the tag, applied only AFTER the load
     * succeeded: a failed spawn leaves no stale personality on a reused
     * slot (the slot's own reset clears personality, but this keeps the
     * "tag exists only if the child loaded" invariant local).
     *
     * The tag is a plain field write, not a call into the translator: the
     * personality is a property of the thread, so nothing outside this
     * struct has to know a Linux program was ever started. That is also why
     * several tagged threads are fine - there is no "the Linux tid". */
    if (op == V2_INV_LINUX_SPAWN && rc >= 0)
    {
        threads[rc].personality = LINUX_PERSONALITY;
        kputs("LINUX: personality on tid ");
        kputdec((unsigned long)rc);
        kputs("\n");
    }
    return rc;
}
