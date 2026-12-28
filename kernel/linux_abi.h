/* kernel/linux_abi.h - the Linux ABI personality: numbers and pure policy.
 *
 * WHY A PERSONALITY AT ALL. Every established microkernel answers the same
 * question differently, and the differences are instructive:
 *
 *   - seL4 runs Linux as a user-level *task* under a virtual machine
 *     (CamkES): the kernel stays 10 kloc and knows nothing about Linux; the
 *     price is a whole guest kernel per Linux workload.
 *   - L4/L4Linux makes the Linux kernel itself a user task ("Linux as a
 *     server"): drivers can run as separate tasks, and Linux syscalls become
 *     IPC into that server. Best fidelity, most machinery.
 *   - Zircon/Fuchsia (Starnix) keeps no Linux kernel at all: a userspace
 *     component implements the Linux ABI and a process's syscall traps are
 *     delivered to it. Cheapest steady-state cost, largest userspace surface.
 *
 * What they share is the only thing that really matters here: the *native*
 * syscall path is untouched for native code, and a thread's ABI is a
 * property of the thread, not of the machine. This file is the MoonlightOS
 * stage-1 answer in that spirit - a per-thread personality tag, translated
 * in the kernel today, with the table written so it can move behind a
 * userspace server (Starnix-style) without touching a single Linux program.
 *
 * WHY THE NATIVE PATH CANNOT GET SLOWER. The tag is consulted in exactly one
 * place: the `default` arm of the ecall dispatch, which native threads never
 * reach because V2 uses 0..9 and every one of them is handled above it. A
 * native syscall executes the same instructions it did before this file
 * existed; only a foreign a7 on a tagged thread pays the translator.
 *
 * The pure helpers below are static inline so tests/test_linux_abi.c drives
 * the SAME decision code the kernel runs, never a re-implementation.
 */
#ifndef V2_LINUX_ABI_H
#define V2_LINUX_ABI_H

#include <stdint.h>


#include "lin_abi_numbers.h"

#include "lin_abi_action.h"

#include "lin_abi_device.h"

#include "lin_abi_limit.h"

#include "lin_abi_stack.h"

#include "lin_abi_brk.h"

#endif /* V2_LINUX_ABI_H */
