/* kernel/blk_hal.h - Block device Hardware Abstraction Layer (HAL).
 *
 * Microkernel contract (mirrors Linux's blkdev + genhd interface role):
 *   The kernel's responsibility for block devices is:
 *     1. Scan virtio-mmio transports to find a virtio-blk device.
 *     2. Record the transport's PLIC IRQ number.
 *     3. Enable + bind that IRQ → T_CRYPTBLK (tid 9) with BLK_IRQ_BIT.
 *     4. Map the transport's ONE MMIO page into tid 9's U-leaf (R1.2), and
 *        mark that leaf READ-ONLY (R1.4): the owner never writes a
 *        device-control register.
 *     5. Dispatch IRQ notifications to the owner thread.
 *     6. Program the virtqueue (geometry, ring PAs, QUEUE_READY, DRIVER_OK)
 *        and negotiate the modern-transport handshake on the owner's FIRST
 *        V2_INV_DMA_SUBMIT, from its own records (Task 1.5). Kick the queue
 *        (QUEUE_NOTIFY) on each submit, and serve the owner's two remaining
 *        stores from the READ-ONLY leaf: a QUEUE_NOTIFY kick, and an
 *        INTERRUPT_ACK (re-read INTERRUPT_STATUS, write it back).
 *
 * The kernel does NOT:
 *   - Let the driver name any device address: every descriptor entry is a
 *     caller-owned (vpn,off) tuple the kernel validates and translates.
 *   - Issue any I/O (read/write sectors).
 *   - Allocate or manage DMA buffers.
 *   - Touch any device-specific configuration register beyond
 *     magic/version/device-id (the identity read in blk_hal_discover) and the
 *     virtio-mmio control/queue registers listed above.
 *
 * All protocol work lives in userspace/cryptblk/v2_main.c (tid 9 only).
 *
 * This header is host-testable: no MMIO except inside __riscv guards.
 */
#ifndef V2_BLK_HAL_H
#define V2_BLK_HAL_H

#include <stdint.h>
#include "platform.h"
#include "irq.h"
#include "services.h"

/* Transport descriptor: filled by blk_hal_discover, consumed by kboot. */
typedef struct {
    uint32_t irq;        /* PLIC IRQ number (1+transport-index on virt) */
    uint32_t dev_id;     /* Virtio device ID (must equal VIRTIO_DEV_BLK) */
    uint8_t  transport;  /* Transport index (0..VIRTIO_NTRANSPORTS-1) */
    uint8_t  found;      /* 1 if a virtio-blk transport was found */
} blk_hal_transport_t;

/* blk_hal_discover - Scan the VIRTIO0 transport array for a virtio-blk
 * device.  Reads only magic/version/device-id (VIRTIO identity registers).
 * The kernel MUST NOT write to any device register here.
 *
 * On success: fills *out, sets out->found=1, returns 1.
 * On failure (no blk device found): sets out->found=0, returns 0.
 * NULL out: returns 0 (fail-closed).
 *
 * Host-testable: MMIO scan is __riscv-only (host build returns 0,
 * which causes the caller to skip PLIC enable and IRQ bind gracefully).
 */
static inline int blk_hal_discover(blk_hal_transport_t *out)
{
    int ti;
    if (!out)
        return 0;
    out->found = 0;
    out->irq = VIRTIO_IRQ_NOT_FOUND;
    out->dev_id = 0;
    out->transport = 0;
#ifdef __riscv
    for (ti = 0; ti < VIRTIO_NTRANSPORTS; ti++) /* bound: 8 */
    {
        extern unsigned long v2_virtio_base_v; /* DTB-authoritative (timebase.c) */
        volatile uint32_t *tr =
            (volatile uint32_t *)(v2_virtio_base_v + (unsigned long)ti * 0x1000UL);
        /* Identity read only: magic, version, device-id */
        uint32_t magic   = tr[0]; /* offset 0x000: magic "virt" */
        uint32_t version = tr[1]; /* offset 0x004: version 2 = modern */
        uint32_t dev_id  = tr[2]; /* offset 0x008: virtio device ID */
        if (magic   != VIRTIO_MAGIC)         continue;
        if (version != VIRTIO_VERSION_MODERN) continue;
        if (dev_id  != VIRTIO_DEV_BLK)       continue;
        out->transport = (uint8_t)ti;
        out->irq       = (uint32_t)(1u + (unsigned)ti);
        out->dev_id    = dev_id;
        out->found     = 1;
        return 1;
    }
#else
    (void)ti;
#endif
    return 0;
}

/* blk_hal_bind_irq - Enable the block IRQ in the PLIC and register it in
 * the kernel IRQ route table.  Fail-closed on bad irq or bind failure.
 *
 * Microkernel rule: the kernel binds the IRQ to T_CRYPTBLK (tid 9) with
 * notify-bit BLK_IRQ_BIT.  The driver thread receives a V2_WAIT wakeup
 * and reads the used-ring completion itself.  The driver's ack of the
 * device's InterruptAck register arrives as a store fault on its READ-ONLY
 * leaf; the kernel re-reads INTERRUPT_STATUS and writes IACK itself
 * (kernel/dma_window.c dma_leaf_store_kick), deasserting the level line.
 *
 * Returns 1 on success, 0 on failure.
 */
static inline int blk_hal_bind_irq(uint32_t irq)
{
    if (irq == VIRTIO_IRQ_NOT_FOUND || irq == 0)
        return 0;
    irq_plic_enable(irq);
    return (irq_bind_service(irq, IRQ_KIND_BLK, BLK_IRQ_BIT) == 0) ? 1 : 0;
}

/* blk_hal_mmio_uva - User-mode VA at which the block driver (tid 9) can
 * access its virtio-mmio transport.  This is the single-page MMIO leaf
 * filled by vm_wire_device_leaves() (l0_blkmmio at l1_t[9][6]).
 *
 * The kernel maps EXACTLY the discovered virtio-blk transport page at this
 * base (R1.2); the userspace driver confirms it with one identity read
 * (magic/version/device-id).  No other device's transport is mapped, so the
 * old "scan all 8" loop is gone - iteration 2 would read an unmapped page.
 */
#define BLK_HAL_MMIO_UVA 0x80C00000UL /* VPN[1]=6, tid 9 U-leaf */
#define BLK_HAL_MMIO_LEN 0x1000u /* one transport page (was 8) */

/* blk_hal_irq_bit - The notify badge OR'd into tid 9's notify word on
 * every blk IRQ.  Userspace reads this from V2_WAIT return value. */
#define BLK_HAL_IRQ_BIT BLK_IRQ_BIT

/* blk_hal_tid - Owning driver thread.  Matches T_CRYPTBLK in services.h. */
#define BLK_HAL_TID ((unsigned)T_CRYPTBLK) /* == 9 */

/* blk_hal_disk_sectors - Default virtual-disk sector count (512B sectors).
 * Matches the 256M raw image created by tools/run_qemu.sh.
 * The userspace driver reads the actual count from virtio-blk config
 * registers; this constant is for documentation / smoke-gate checks. */
#define BLK_HAL_DISK_MB      256u
#define BLK_HAL_SECTOR_BYTES 512u
#define BLK_HAL_DISK_SECTORS \
    ((BLK_HAL_DISK_MB * 1024u * 1024u) / BLK_HAL_SECTOR_BYTES) /* 524288 */

#endif /* V2_BLK_HAL_H */
