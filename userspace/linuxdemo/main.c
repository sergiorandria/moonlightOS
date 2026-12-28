/* userspace/linuxdemo/main.c - a program written against Linux, not us.
 *
 * This is the point of the ABI personality demo: the code below knows only
 * the Linux rv64 syscall numbers (asm-generic table) and the Linux calling
 * convention - a7 = number, a0..a2 = args, negative a0 = errno. Its only
 * include is services/linux_uapi.h, which is the asm-generic rv64 number
 * table (what <asm/unistd.h> would give it), not the MoonlightOS ABI: it
 * calls no V2_*, uses no capability, and does not know the kernel has an IPC
 * plane at all. It is the same shape a statically linked rv64 Linux
 * binary has at the syscall boundary, which is the boundary a personality
 * has to meet.
 *
 * It runs because the shell spawned it with V2_INV_LINUX_SPAWN, which tags
 * the thread; the kernel then translates these numbers
 * (kernel/linux_abi.c) instead of skipping them.
 *
 * Markers are printed through write(2) so the whole path is proven: Linux
 * syscall number -> kernel translator -> user buffer read -> console. The
 * final `exit` marker is printed by the kernel, because a thread cannot
 * print after it has died.
 */
#include <stdint.h>

#include "services/linux_uapi.h"

#include "main_state.h"

#include "main_syscall.h"

int linux_main(void)
{
#include "main_basic.h"

#include "main_memory.h"

#include "main_shim.h"

#include "main_syscalls.h"

    return 0;
}
