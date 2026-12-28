/*
 * device_init_blk.h - block HAL discovery and IRQ binding.
 *
 * Verbatim split from device.c; included only inside device_init in device.c. Not standalone: uses device_init scope.
 */
#ifndef DEVICE_INIT_BLK_H
#define DEVICE_INIT_BLK_H

/* FDE block discovery via HAL (blk_hal.h): scan VIRTIO0 transports for
 * a modern virtio-blk device (identity-read only: magic/version/dev-id).
 * The HAL fills blk_transport with the IRQ; blk_hal_bind_irq enables the
 * PLIC line and registers the route to T_CRYPTBLK (tid 9) with BLK_IRQ_BIT.
 * On no device: blk_virtio_irq stays VIRTIO_IRQ_NOT_FOUND → handler matches
 * nothing, the ELF parks fail-closed at probe (never spins).
 *
 * Microkernel HAL contract: the kernel reads only identity registers here.
 * Queue setup, feature negotiation, DMA, and sector I/O are ALL in the
 * userspace cryptblk compartment (tid 9 via BLK_HAL_MMIO_UVA leaf). */
{
    blk_hal_transport_t blk_transport;
    if (blk_hal_discover(&blk_transport))
    {
        blk_virtio_irq = blk_transport.irq;
        if (blk_hal_bind_irq(blk_virtio_irq))
        {
            kputs("BLK-HAL: virtio-blk found, IRQ bound to T_CRYPTBLK\n");
        }
        else
        {
            kputs("BLK-HAL: IRQ bind failed; block driver will park\n");
        }
    }
    else
    {
        kputs("BLK-HAL: no virtio-blk transport found (diskless boot)\n");
    }
}

#endif /* DEVICE_INIT_BLK_H */
