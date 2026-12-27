/* block driver - userspace compartment, DMA-pool-bounded, CHERI bounded, purecap
 * Only gets: MMIO cap for virtio-blk regs, IRQ cap, a bounded DMA pool
 * No kernel access (the kernel never touches the disk), crash -> micro-reboot
 * via mem_server.
 *
 * DMA confinement (R1.4): there is no IOMMU. Each request is one
 * sector-aligned transfer whose buffer must lie inside this driver's DMA pool
 * (checked on enqueue AND on IRQ completion); the kernel additionally
 * re-validates the (vpn,off) submitted through V2_INV_DMA_SUBMIT. Reads need
 * STORE (device writes the buffer), writes need LOAD (device reads the
 * buffer). Bounded work: enqueue O(1), IRQ drain completes at most 32
 * requests per call.
 *
 * Discovery: the compartment never scans physical MMIO itself (no ambient
 * authority). Boot / mem_server mints one bounded MMIO Frame cap per
 * virtio-mmio transport candidate and hands them to the driver; the driver
 * picks the virtio-blk one with block_probe_slot() (or scans a minted
 * table with block_probe_table()), which validates magic/version/device-ID
 * through the granted cap only (read-only vmm_probe, no STATUS writes).
 * block_probe() reports the already-bound window. The kernel maps nothing.
 *
 * Host-sim runs a real in-compartment virtual device (avail/used rings,
 * triple/owner discipline identical to the target) so host tests exercise
 * the same enqueue -> emulate -> IRQ-drain path as hardware.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "../abi/cap.h"
#include "../abi/cheri.h"
#include "virtio_mmio.h"

#ifndef PAGE_SIZE
#define PAGE_SIZE 4096
#endif

#include "block_defs.h"
#include "block_state.h"
#include "block_host.h"
#include "block_probe.h"
#include "block_transport.h"
#include "block_io.h"
#include "block_request.h"
#include "block_irq.h"
