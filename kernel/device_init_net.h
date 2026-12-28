/*
 * device_init_net.h - network transport discovery and route binding.
 *
 * Verbatim split from device.c; included only inside device_init in device.c. Not standalone: uses device_init scope.
 */
#ifndef DEVICE_INIT_NET_H
#define DEVICE_INIT_NET_H

/* Phase-2 NIC discovery: transports live at VIRTIO0_BASE+i*0x1000
 * (S-only UART megapage, pre-MMU-mapped). QEMU attaches backends
 * last-first, so scan for the modern net device instead of assuming
 * transport 0. A found IRQ gets priority 1 + its enable bit with
 * threshold 0 (any priority-1 IRQ fires); none found leaves
 * net_virtio_irq at 0xFFFFFFFF (handler matches nothing, fail closed). */
net_virtio_irq = virtio_find((uint32_t)VIRTIO_DEV_NET, 0);
if (net_virtio_irq != VIRTIO_IRQ_NOT_FOUND)
{
    irq_plic_enable(net_virtio_irq);
    irq_bind_or_report(net_virtio_irq, IRQ_KIND_NET, NET_IRQ_BIT);
}

#endif /* DEVICE_INIT_NET_H */
