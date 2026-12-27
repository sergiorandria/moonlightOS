/* kernel/irq.c - PLIC enable/disable + IRQ route table. No device logic.
 *
 * Teardown revocation (R1.3): a destroyed tid must keep no IRQ authority, so
 * this TU owns both the route table (irq_bind/irq_unbind/irq_lookup/
 * irq_release_tid) and the PLIC enable bits (irq_plic_enable/
 * irq_plic_disable). QDESTROY calls irq_release_tid(t) per dying tid; the
 * enable bits are also mirrored in a host-visible shadow so the host tests
 * drive the real bit math (there is ONE enable model, see irq_enable_shadow).
 *
 * Upstream refs:
 * - RISC-V Privileged Spec Ch.4 (sie: SSIE=bit1, STIE=bit5, SEIE=bit9).
 * - SiFive FU540-C000 PLIC + QEMU `virt` PLIC: priority array at
 *   PLIC_BASE+4*irq, enable array of 32-bit words (word=irq/32,
 *   bit=irq%32), threshold/claim-complete per hart context; source 0
 *   is reserved (claim 0 = "no IRQ").
 * - CHERI RISC-V ISA (purecap): MMIO must go through tagged capabilities
 *   with bounds/perms. Stock builds use integer-derived pointers via the
 *   helpers below; purecap must plumb platform-provided MMIO caps through
 *   those same helpers (single swap point, see irq_plic_reg).
 */
#include <stdint.h>

#include "irq.h"
#include "kinternal.h"
#include "platform.h"
#include "services.h"

#include "irq_state.h"
#include "irq_route.h"
#include "irq_plic.h"
#include "irq_trap.h"
