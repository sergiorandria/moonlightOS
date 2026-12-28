/*
 * virtio_input_init.h - transport probe, geometry mirror and whole-pool arming.
 *
 * Verbatim split from virtio_input.c; included only by virtio_input.c
 * in the GUI single-TU build. Not standalone: shares ring state and
 * fence helper defined in earlier unity headers.
 */
#ifndef VIRTIO_INPUT_INIT_H
#define VIRTIO_INPUT_INIT_H

/*
 * Initialize one VirtIO input device: probe it, mirror the queue geometry the
 * kernel will program, and publish the whole event-buffer pool. The kernel
 * does the one-time transport bring-up (negotiation + queue setup) on the
 * first submit. Returns 1 on success, 0 on failure.
 */
int virtio_input_init(virtio_input_ring_t *ring, volatile uint32_t *transport,
                      unsigned long transport_vpn1)
{
    uint32_t qmax;
    unsigned int i;

    if (!ring || !transport)
        return 0;

    /* Presence probe: reads only (the transport leaf is read-only). */
    if (transport[VIRTIO_MMIO_MAGIC / 4] != 0x74726976u)
        return 0;
    if (transport[VIRTIO_MMIO_VERSION / 4] != 2u)
        return 0;
    if (transport[VIRTIO_MMIO_DEVICE_ID / 4] != 18u)
        return 0;

    /* The kernel programs qnum = min(V2_DMA_DESC_MAX, QUEUE_NUM_MAX); mirror
     * it so the used-ring index matches (queue 0 = eventq, the reset default,
     * which the driver itself cannot select on a read-only leaf). */
    qmax = transport[VIRTIO_MMIO_QUEUE_NUM_MAX / 4];
    ring->qnum = (qmax < VI_SLOTS) ? (uint16_t)qmax : (uint16_t)VI_SLOTS;
    if (ring->qnum == 0)
        return 0;

    ring->ring_vpn = ((unsigned long)(uintptr_t)ring - ML_U_FRAME_BASE) >> 12;
    ring->transport_vpn1 = transport_vpn1;
    ring->transport = transport;
    ring->last_used_idx = 0;
    ring->next_slot = 0;

    /* Fresh ring page: the loader zeroes .bss, but be explicit so a re-init
     * cannot inherit a stale used index. */
    for (i = 0; i < VI_USED_OFF; i++)
        ring->meta[i] = 0;
    ring->used.flags = 0;
    ring->used.idx = 0;
    for (i = 0; i < VI_SLOTS; i++) {
        ring->used.ring[i].id = 0;
        ring->used.ring[i].len = 0;
    }

    /* Arm the WHOLE pool: the device pops one descriptor per event and drops
     * the batch unless every event in it has a buffer (a key press is a press
     * AND a release in one SYN_REPORT), so one buffer would lose every
     * keystroke. qnum single-buffer chains fit exactly in a fresh queue, so a
     * refusal here means the geometry is wrong: fail closed, never run short. */
    for (i = 0; i < (unsigned int)ring->qnum; i++) { /* bound: VI_SLOTS */
        if (!virtio_input_arm(ring))
            return 0;
    }
    return 1;
}

#endif /* VIRTIO_INPUT_INIT_H */
