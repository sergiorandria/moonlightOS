/* host_x86_64.c - native x86_64 Linux backend for the Moonlight Linux ABI.
 *
 * MoonlightOS exposes a Linux-ABI personality whose numbers and layouts are
 * the rv64 asm-generic ones (userspace/abi/linux_abi.h).  Rather than fork
 * the libc for every architecture, this file keeps that frozen ABI and
 * translates each call to the x86_64 Linux syscall ABI.  The result is the
 * same freestanding libc and application running directly on an x86_64
 * Linux host, without QEMU or a RISC-V kernel.
 */
#if defined(__x86_64__) && defined(MOONLIGHT_HOST_X86_64)

#include <stdint.h>
#include "linux_abi.h"

#include "host_x86_64_stat.h"

#include "host_x86_64_syscall.h"

#include "host_x86_64_numbers.h"

#include "host_x86_64_dispatch.h"

#endif /* __x86_64__ && MOONLIGHT_HOST_X86_64 */
