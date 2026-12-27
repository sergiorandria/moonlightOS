/* virtio_net driver - unprivileged CHERI compartment.
 * Only gets: MMIO cap (virtio regs), IRQ cap, DMA Frame caps. No kernel access.
 * Crash -> micro-reboot: mem_server revokes old Frame caps, re-mints new ones.
 *
 * DMA confinement (R1.4): there is no IOMMU, so the enforced boundary is a
 * driver-side pool range check here PLUS the kernel's per-submit validation of
 * the (vpn,off) the driver names through V2_INV_DMA_SUBMIT. The driver can only
 * ever name buffers inside its own DMA pool; it never hands the device an
 * arbitrary PA.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>

#include "../abi/cheri.h"
#include "../abi/cap.h"
#include "virtio_mmio.h"

#include "vnet_state.h"
#include "vnet_dma.h"
#include "vnet_queue.h"
#include "vnet_transport.h"
#include "vnet_tx.h"
#include "vnet_rx.h"
#include "vnet_sim.h"
#include "vnet_irq.h"
#include "vnet_reboot.h"
