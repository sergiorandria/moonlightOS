/*
 * virtio_input.c - VirtIO input device driver (keyboard and mouse)
 *
 * Implements VirtIO-input protocol (VirtIO v1.1 spec section 5.8) for
 * keyboard and mouse event delivery. Production microkernel version.
 *
 * R1.4 (Task 1.11): the queue is programmed by the KERNEL through the
 * validated DMA window (kernel/dma_window.c); this driver never writes a
 * device-control register - both input transports are wired READ-ONLY
 * (dev_leaf_readonly_owner). It publishes one device-writable event buffer
 * per V2_INV_DMA_SUBMIT to the kernel, which validates the buffer, writes the
 * descriptor chain + available entry into the driver's OWN ring page and
 * programs the queue registers. The driver only polls its own used ring. The
 * window publishes a POOL of single-buffer chains (one descriptor slot each,
 * rotating), so this driver arms qnum buffers up front and re-arms one per
 * completion: the device pops one descriptor PER event and drops the whole
 * SYN_REPORT batch unless every event in it has a buffer (a single key press
 * is a press AND a release), which a single in-flight buffer could never
 * satisfy. No V2_INV_FRAME_PA: no caller-supplied address reaches a device.
 */

#include <stdint.h>
#include "services/v2_uabi.h" /* syscall numbers, DMA descriptor, ecall stubs */
#include "virtio_input.h"

#include "virtio_input_fence.h"

#include "virtio_input_arm.h"

#include "virtio_input_init.h"

#include "virtio_input_ops.h"
