/*
 * dma_window_device.h - modern transport negotiation and queue setup.
 *
 * Verbatim split from dma_window.c; included only by dma_window.c
 * in the kernel single-TU build. Not standalone: shares queue
 * records and device helpers defined in earlier unity headers.
 */
#ifndef DMA_WINDOW_DEVICE_H
#define DMA_WINDOW_DEVICE_H

/* One-time modern-transport NEGOTIATION for an owner whose leaf is READ-ONLY,
 * so the owner cannot (and must not) write any device-control register.
 * Mirrors the sequence the RW drivers issued themselves
 * (userspace/vault/v2_main.c): STATUS reset -> ACK|DRIVER -> read device
 * features, program driver features 0 -> FEATURES_OK (read back). Per
 * TRANSPORT, not per queue: net's second queue must NOT reset the device (that
 * would wipe queue 0). The queue geometry, QUEUE_READY and DRIVER_OK are the
 * queue setup's (dma_queue_setup). Returns 1 on success; 0 fail-closed (the
 * owner parks). */
static int dma_device_negotiate(volatile uint32_t *regs)
{
    uint32_t dev_hi;
    uint32_t drv_hi;
    regs[V2_MMIO_STATUS / 4u] = 0u; /* reset */
    asm volatile("fence iorw,iorw" ::: "memory");
    regs[V2_MMIO_STATUS / 4u] = V2_MMIO_STATUS_ACK | V2_MMIO_STATUS_DRIVER;
    asm volatile("fence iorw,iorw" ::: "memory");
    /* Modern transport: read both device-feature words, then offer
     * VIRTIO_F_VERSION_1 (bit 32) and nothing optional. A device without
     * the bit is legacy-only; fail closed rather than issue a handshake it
     * will reject. */
    regs[V2_MMIO_DEVICE_FEATURES_SEL / 4u] = 0u;
    (void)regs[V2_MMIO_DEVICE_FEATURES / 4u];
    regs[V2_MMIO_DEVICE_FEATURES_SEL / 4u] = 1u;
    dev_hi = regs[V2_MMIO_DEVICE_FEATURES / 4u];
    if (!v2_dma_negotiate_features(dev_hi, &drv_hi))
        return 0;
    regs[V2_MMIO_DRIVER_FEATURES_SEL / 4u] = 0u;
    regs[V2_MMIO_DRIVER_FEATURES / 4u] = 0u;
    regs[V2_MMIO_DRIVER_FEATURES_SEL / 4u] = 1u;
    regs[V2_MMIO_DRIVER_FEATURES / 4u] = drv_hi;
    regs[V2_MMIO_STATUS / 4u] = V2_MMIO_STATUS_ACK | V2_MMIO_STATUS_DRIVER | V2_MMIO_STATUS_FEATURES_OK;
    asm volatile("fence iorw,iorw" ::: "memory");
    if (!(regs[V2_MMIO_STATUS / 4u] & V2_MMIO_STATUS_FEATURES_OK))
        return 0;
    return 1;
}

/* One queue's geometry on an already-negotiated transport: select the queue,
 * program QUEUE_NUM (never above QUEUE_NUM_MAX), the three ring PAs and
 * QUEUE_READY, then DRIVER_OK. The queue length is min(V2_DMA_DESC_MAX,
 * QUEUE_NUM_MAX): a device may cap below our bound (QEMU's virtio-rng caps at
 * 8) and QUEUE_NUM must never exceed it, so *qnum names the real length the
 * caller then uses for the avail/used ring index. Returns 1 on success; 0
 * fail-closed (the owner parks). */
static int dma_queue_setup(volatile uint32_t *regs, unsigned long qidx, const v2_dma_ring_pa_t *rpa, uint32_t *qnum)
{
    unsigned long base = (unsigned long)(uintptr_t)regs;
    uint32_t qmax;
    uint32_t qn;
    regs[V2_MMIO_QUEUE_SEL / 4u] = (uint32_t)qidx;
    asm volatile("fence iorw,iorw" ::: "memory");
    qmax = regs[V2_MMIO_QUEUE_NUM_MAX / 4u];
    qn = (uint32_t)V2_DMA_DESC_MAX;
    if (qmax < qn)
        qn = qmax;
    if (qn == 0u)
        return 0; /* no usable queue: fail closed */
    regs[V2_MMIO_QUEUE_NUM / 4u] = qn;
    dma_wr32(base + V2_MMIO_QUEUE_DESC_LO, (uint32_t)rpa->desc_pa);
    dma_wr32(base + V2_MMIO_QUEUE_DESC_HI, (uint32_t)(rpa->desc_pa >> 32));
    dma_wr32(base + V2_MMIO_QUEUE_AVAIL_LO, (uint32_t)rpa->avail_pa);
    dma_wr32(base + V2_MMIO_QUEUE_AVAIL_HI, (uint32_t)(rpa->avail_pa >> 32));
    dma_wr32(base + V2_MMIO_QUEUE_USED_LO, (uint32_t)rpa->used_pa);
    dma_wr32(base + V2_MMIO_QUEUE_USED_HI, (uint32_t)(rpa->used_pa >> 32));
    regs[V2_MMIO_QUEUE_READY / 4u] = 1u;
    asm volatile("fence iorw,iorw" ::: "memory");
    regs[V2_MMIO_STATUS / 4u] =
        V2_MMIO_STATUS_ACK | V2_MMIO_STATUS_DRIVER | V2_MMIO_STATUS_FEATURES_OK | V2_MMIO_STATUS_DRIVER_OK;
    asm volatile("fence iorw,iorw" ::: "memory");
    *qnum = qn;
    return 1;
}

#endif /* DMA_WINDOW_DEVICE_H */
