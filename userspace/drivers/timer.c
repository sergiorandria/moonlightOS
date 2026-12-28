/* Timer driver - RISC-V CLINT (0x02000000, hart 0), M-mode machine timer.
 * Only gets: MMIO Frame cap (CLINT regs). No DMA, no kernel access,
 * crash -> micro-reboot (compare re-armed, tick count preserved or reset
 * by policy below: preserved, so the scheduler never sees time go back).
 *
 * Layout: MSIP 0x0000 | MTIMECMP(hart0) 0x4000 | MTIME 0xBFF8.
 * Core is plain C (host-testable via a software tick model); MMIO is
 * __riscv-only. All calls O(1). Slice default matches the kernel's
 * TIMER_SLICE_TICKS (100k) so scheduler behavior is unchanged.
 */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "../abi/cheri.h"
#include "../abi/cap.h"

#include "timer_state.h"

#include "timer_init.h"

#include "timer_now.h"

#include "timer_arm.h"

#include "timer_irq.h"
