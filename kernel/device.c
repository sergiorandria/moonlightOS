/* device.c - virtio device discovery (SRP: device management).
 *
 * Split out of kboot.c (SOLID Sprint 1): net/blk/input transport
 * discovery and STUB routes for unowned devices live here. kboot() keeps
 * orchestration only. Display PCI policy (BAR assignment + VBE mode) is
 * userspace (userspace/gui/gui_hw.c, D5): the kernel only maps the fixed
 * LFB/config/VBE pages into tid 10. */
#include <stdint.h>

#include "blk_hal.h"
#include "dev.h"
#include "dev_leaves.h"
#include "irq.h"
#include "kinternal.h"
#include "platform.h"
#include "services.h"
#include "virtio_ident.h"

#include "device_state.h"

#include "device_leaves.h"

/* device_init: virtio transport discovery + IRQ routing.
 * Runs after MMU-on in kboot(); fail-closed on every discovery miss. */
void device_init(void)
{
#include "device_init_net.h"
#include "device_init_blk.h"
#include "device_init_input.h"
#include "device_init_stub.h"
}

#include "device_lookup.h"
