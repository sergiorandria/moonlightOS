/* UART driver - 16550A (QEMU riscv-virt 0x10000000), IOMMU-free MMIO+IRQ device.
 * Only gets: MMIO Frame cap (UART regs), IRQ cap (RDA). No kernel access,
 * crash -> micro-reboot (re-init with same caps, FIFOs cleared).
 *
 * Core is plain C (host-testable): TX/RX software FIFOs (256B), LSR-gated
 * transmit, IIR-decoded IRQ drain. All work bounded: putc/getc O(1),
 * IRQ drain at most 32 bytes per call.
 */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "../abi/cheri.h"
#include "../abi/cap.h"

#include "uart_state.h"

#include "uart_init.h"

#include "uart_tx.h"

#include "uart_rx.h"

#include "uart_irq.h"
