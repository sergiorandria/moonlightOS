/*
 * virtio_input_arm.h - publish one event buffer through the kernel DMA window.
 *
 * Verbatim split from virtio_input.c; included only by virtio_input.c
 * in the GUI single-TU build. Not standalone: shares ring state and
 * fence helper defined in earlier unity headers.
 */
#ifndef VIRTIO_INPUT_ARM_H
#define VIRTIO_INPUT_ARM_H

/*
 * Publish the next device-writable event buffer through the kernel DMA window.
 * The buffer is (ring page vpn, VI_BUF_OFF + next_slot*8, 8, FROM_DEV); the
 * kernel resolves it against our own mappings and writes it into the next free
 * descriptor slot, which is the id it will complete with. Buffers are named in
 * submission order, so slot k always holds events[k] and a completion's id
 * indexes the event directly. next_slot only advances on acceptance, so it
 * mirrors the kernel's avail index and cannot drift on a refused submit.
 * Returns 1 if the kernel accepted the submit, 0 otherwise.
 */
int virtio_input_arm(virtio_input_ring_t *ring)
{
    v2_dma_desc_t d[1];
    long rc;

    if (!ring || ring->qnum == 0 || ring->qnum > VI_SLOTS)
        return 0;

    d[0].vpn = (uint32_t)ring->ring_vpn;
    d[0].off = (uint32_t)(VI_BUF_OFF + (unsigned)ring->next_slot * sizeof(struct virtio_input_event));
    d[0].len = (uint32_t)sizeof(struct virtio_input_event);
    d[0].dir = V2_DMA_DIR_FROM_DEV;

    virtio_fence();
    rc = u_invoke((long)V2_INV_DMA_SUBMIT, (long)(uintptr_t)d, 1L,
                  (long)(ring->ring_vpn |
                         (ring->transport_vpn1 << V2_DMA_A3_VPN1_SHIFT)));
    if (rc != 0)
        return 0;
    ring->next_slot = (uint16_t)((ring->next_slot + 1u) % ring->qnum);
    return 1;
}

#endif /* VIRTIO_INPUT_ARM_H */
