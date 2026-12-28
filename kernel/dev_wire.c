/* dev_wire.c - R1.2 per-device MMIO leaf wiring (one page per owner).
 *
 * Split out of vm.c (SOLID: keep each S-mode TU <= 500 lines). The leaves
 * (l0_*mmio) are DEFINED in device.c; the owner tables (l1_t) in vm.c.
 * pagetable_init() runs pre-MMU and pre-discovery, so it cannot know which
 * transport each device was found at: each live virtio owner maps EXACTLY
 * ONE page - the transport the kernel discovered for its device - at slot 0
 * of its window, and every other slot stays invalid. kboot calls
 * vm_wire_device_leaves() immediately after device_init() discovers the
 * transports and before the first thread is entered; nothing reaches a
 * device window in between (no thread runs until kboot's enter_thread), and
 * the function fences at the end. The policy helpers (dev_leaf_page_pa,
 * dev_leaf_fill, dev_leaf_indices_distinct) live in kernel/dev_leaves.h and
 * are the same ones tests/test_dev_leaves.c drives. */
#include <stdint.h>

#include "dev_leaves.h"
#include "dma_window.h"
#include "kinternal.h"

#include "dev_wire_state.h"

#include "dev_wire_install.h"

void vm_wire_device_leaves(void)
{
    unsigned idx[DEV_LEAF_WINDOWS_MAX];
    int distinct;
#include "dev_wire_discover.h"
#include "dev_wire_platform.h"
}
