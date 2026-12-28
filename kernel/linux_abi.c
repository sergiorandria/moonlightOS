/* kernel/linux_abi.c - stage-1 Linux ABI personality (the translator).
 *
 * The mechanism is one hook in the ecall `default` arm (kernel/syscall.c):
 * a thread tagged LINUX_PERSONALITY hands its foreign a7 here instead of
 * having it silently skipped. Nothing else in the kernel knows Linux exists,
 * which is the property that keeps this a *personality* rather than a second
 * ABI woven through the syscall plane.
 *
 * Two groups of numbers are translated, and the split is the interesting
 * part. The first is what a program calls itself: console write, exit, brk,
 * and the identity calls. The second is the *startup shim* - set_tid_address,
 * set_robust_list, rt_sigaction, rt_sigprocmask, uname, mprotect - which is
 * what libc issues before main() runs. Without those a statically linked
 * binary dies silently before printing a byte, which is why every compat
 * layer (Starnix included) answers them first: they are not features, they
 * are the price of admission. A third, small group is the descriptor table
 * (openat/read/write/close/getcwd): its namespace is two character devices,
 * because a Linux thread holds no channel to the VFS server yet. Everything
 * else returns -ENOSYS.
 * A microkernel's answer to "run Linux programs" is not to reimplement Linux
 * in the kernel; it is to keep the boundary thin and move the rest out.
 * stage 2 (documented in docs/ARCHITECTURE.md) is the Starnix shape: this
 * table moves behind a userspace server and the kernel keeps only the trap
 * delivery - which is why dispatch, argument validation and the error
 * convention already live in kernel/linux_abi.h, where a server can reuse
 * them unchanged.
 *
 * Fail-closed rules, all pinned by tests/test_linux_abi.c:
 *   - only fd 1/2 write; any other fd is -EBADF (no VFS is reachable here)
 *   - a write is capped at LINUX_WRITE_MAX bytes and reports a short count
 *     (legal on Linux) rather than an unbounded kernel copy
 *   - a user buffer must pass v2_send_range_ok before a byte is read
 *   - brk can never hand back an address that has no mapping behind it
 */
#include <stdint.h>

#include "elf.h" /* v2_elf_phdr_va: AT_PHDR needs the phdrs' VA */
#include "ipc.h"
#include "ipc_deadlock.h" /* ipc_deadlock_wait_end (getrandom wake) */
#include "kinternal.h"
#include "klog.h"
#include "linux_abi.h"
#include "uentry.h" /* linux_rt_sigreturn_trampoline */
#include "stack_layout.h" /* vm_ustack_lo/hi: where the child's stack window is */

#include "linux_abi_core.h"
#include "linux_abi_fd.h"
#include "linux_abi_shims.h"
#include "linux_abi_diag.h"
#include "linux_abi_mem.h"
#include "linux_abi_startup.h"
#include "linux_abi_dispatch.h"
