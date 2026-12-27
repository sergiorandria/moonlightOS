/* syscall.c - trap prologue + ecall/INVOKE dispatch (SRP: syscall core).
 *
 * Split out of kboot.c (SOLID Sprint 1), operation classes factored to
 * syscall_ipc/cap/mem/proc/qube.c (Sprint 1b, production-ready). */
#include <stdint.h>

#include "caps.h"
#include "ipc.h"
#include "kinternal.h"
#include "linux_abi.h" /* logger personality: translation hook + its policy */
#include "spinlock.h"  /* BKL acquire at handler entry (sched.c owns it) */

extern spinlock_t v2_bkl;

#include "syscall_copy.h"
#include "syscall_vspace.h"
#include "syscall_qube.h"
#include "syscall_trap.h"
