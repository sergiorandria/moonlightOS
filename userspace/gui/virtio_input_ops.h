/*
 * virtio_input_ops.h - completion recycle, interrupt acknowledge and queue notify.
 *
 * Verbatim split from virtio_input.c; included only by virtio_input.c
 * in the GUI single-TU build. Not standalone: shares ring state and
 * fence helper defined in earlier unity headers.
 */
#ifndef VIRTIO_INPUT_OPS_H
#define VIRTIO_INPUT_OPS_H

/*
 * Consume the current completion and re-arm the buffer. Returns 1 on success
 * (the next event buffer is again in flight), 0 on corrupt state or a refused
 * submit.
 */
int virtio_input_recycle(virtio_input_ring_t *ring, uint16_t queue_size,
                         uint16_t desc_id)
{
    (void)queue_size;
    if (!virtio_input_complete(ring, desc_id))
        return 0;
    return virtio_input_arm(ring);
}

/* Acknowledge the device interrupt. The store faults to the kernel
 * (dma_leaf_store_kick), which re-reads INTERRUPT_STATUS and writes IACK. */
void virtio_input_ack(virtio_input_ring_t *ring)
{
    uint32_t isr;
    if (!ring || !ring->transport)
        return;
    isr = ring->transport[VIRTIO_MMIO_INTERRUPT_STATUS / 4];
    if (isr != 0) {
        ring->transport[VIRTIO_MMIO_INTERRUPT_ACK / 4] = isr;
        virtio_fence();
    }
}

/* Kick the queue after re-arming. The store faults to the kernel
 * (dma_leaf_store_kick), which writes QUEUE_NOTIFY. */
void virtio_input_notify(virtio_input_ring_t *ring)
{
    if (!ring || !ring->transport)
        return;
    virtio_fence();
    ring->transport[VIRTIO_MMIO_QUEUE_NOTIFY / 4] = 0;
    virtio_fence();
    virtio_input_ack(ring);
}

#endif /* VIRTIO_INPUT_OPS_H */
