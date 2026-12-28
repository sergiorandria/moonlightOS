/* RTC driver - Goldfish RTC (QEMU riscv-virt 0x101000), IOMMU-free MMIO+IRQ.
 * Only gets: MMIO Frame cap (RTC regs), IRQ cap (alarm). No kernel access,
 * crash -> micro-reboot (alarm re-armed from preserved deadline, the
 * device-owned wall clock itself never stops).
 *
 * Registers: TIME_LOW 0x00, TIME_HIGH 0x04, ALARM_LOW 0x08, ALARM_HIGH 0x0C,
 * IRQ_ENABLED 0x10, CLEAR_ALARM 0x14, ALARM_STATUS 0x18, CLEAR_INT 0x1C.
 * Time base: nanoseconds since the Unix epoch. 64-bit reads use hi-lo-hi
 * sampling so a rollover mid-read retries instead of tearing.
 * Core is plain C (host-testable); MMIO is __riscv-only. All calls O(1).
 */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "../abi/cheri.h"
#include "../abi/cap.h"

#include "rtc_state.h"

#include "rtc_init.h"

#include "rtc_time.h"

#include "rtc_alarm.h"

#include "rtc_reboot.h"
