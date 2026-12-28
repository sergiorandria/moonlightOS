/* dma_window.c - R1.4 kernel-owned virtio queue: the target-side submit path.
 *
 * R1.4 (docs/PRODUCTION_READINESS.md, finding K3): with no IOMMU, the only
 * software-enforced boundary is that the device sees addresses the KERNEL
 * chose. V2_INV_FRAME_PA handed a driver the raw PA of its frame and the
 * driver programmed descriptor `addr` fields and the queue registers itself
 * (userspace/cryptblk/v2_main.c). This TU closes that: the kernel is the ONLY
 * writer of the device queue registers (QDESC/QDRV/QDEV/QNUM/QREADY/QNOTIFY),
 * and it translates every device-visible address from a caller-owned
 * (vpn, off, len, dir) tuple after validating the tuple against the caller's
 * OWN VSpace (kernel/dma_window.h). No caller-supplied address reaches a
 * device.
 *
 * Submit handoff (R-C): a3 packs the caller-owned ring frame's vpn (low 16
 * bits) and, for a two-transport owner (gui), the chosen transport's l1 index
 * above bit 16 (0 = infer the single transport), plus, for an owner with two
 * queues on one transport (net: RX queue 0, TX queue 1), the queue index above
 * bit 25. The rings stay in the CALLER's own frames - the driver keeps polling
 * its own used ring - so no new VA region and no linker.ld change are needed.
 * The kernel writes the
 * descriptor chain and the available entry into that frame (S-mode identity
 * map of the frame pool), programs the queue registers from its own records,
 * and kicks. Ring layout: kernel/dma_window.h (desc[16] @0, avail @256, used
 * @512; driver headers/buffers from 1024).
 *
 * One outstanding request per queue: the kernel records the avail index it
 * last published and reads the frame's used index; a submit while the previous
 * chain is still outstanding is denied (fail closed).
 *
 * Device bring-up is the kernel's, too (Task 1.5): an owner whose driver no
 * longer programs its own queue maps its transport page READ-ONLY
 * (dev_leaf_readonly_owner, applied in dev_wire.c), so it cannot write STATUS,
 * the feature selectors, or the queue registers. The kernel performs the
 * one-time modern-transport negotiation (STATUS ACK|DRIVER, features,
 * FEATURES_OK) ONCE PER TRANSPORT, then each queue's geometry + QUEUE_READY +
 * DRIVER_OK, on the owner's FIRST submit for that (transport, queue), from its
 * own records; the owner never writes a device-control register. Negotiation
 * is deliberately not repeated for a second queue: it starts with a device
 * reset, which would wipe the queues already programmed.
 *
 * Two stores the owner still issues are served from the fault path
 * (dma_leaf_store_kick), because the fault address names the register and
 * S-mode sees no store value:
 *   - V2_MMIO_QUEUE_NOTIFY: the kick (the kernel also kicks on submit);
 *   - V2_MMIO_INTERRUPT_ACK: the device interrupt ack - the kernel re-reads
 *     V2_MMIO_INTERRUPT_STATUS and writes it back to IACK (deasserting the
 *     level line). Any other store falls through to the park path.
 *
 * Source: OASIS VirtIO 1.x, sec. 4.2.2 (MMIO register layout) and sec. 2.7.9
 * (split-ring descriptors). Feature negotiation selects no optional feature
 * (DRIVER_FEATURES 0), which matches the drivers' existing "no device
 * features" policy.
 */
#include <stdint.h>

#include "caps.h"
#include "dev_leaves.h"
#include "dma_window.h"
#include "irq.h"
#include "kinternal.h"


#include "dma_window_state.h"

#include "dma_window_io.h"

#include "dma_window_device.h"

#include "dma_window_submit.h"

#include "dma_window_kick.h"
