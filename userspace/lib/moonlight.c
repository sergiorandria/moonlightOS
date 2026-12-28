/* moonlight.c - userspace syscall stubs. Freestanding, no libc.
 *
 * RISC-V: real ecall with the kernel convention (a7=sysno, a0=cap/arg,
 * a1/a2=args, result in a0). Host-sim (unit tests): harmless stubs so
 * userspace logic links and runs on the build machine.
 */
#include "moonlight.h"

#ifdef __riscv

#include "moonlight_ecall.h"

#include "moonlight_ipc.h"

#include "moonlight_caps.h"

#include "moonlight_console.h"

#else /* host-sim: linkable no-ops for unit tests */
#include <stdio.h>

#include "moonlight_host_ipc.h"

#include "moonlight_host_caps.h"

#include "moonlight_host_console.h"

#endif
