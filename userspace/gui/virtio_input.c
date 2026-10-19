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
#include "virtio_input.h"

/* V2 syscalls */
#define V2_INVOKE 7
#define V2_INV_DMA_SUBMIT 17

/* GUI U-image base (v2_user.ld): the per-thread frame window. */
#define GUI_U_BASE 0x80800000UL

/* Mirrors kernel/kinternal.h v2_dma_desc exactly (16 bytes). */
#define V2_DMA_DIR_FROM_DEV 1u
typedef struct
{
    uint32_t vpn;
    uint32_t off;
    uint32_t len;
    uint32_t dir;
} v2_dma_desc_t;

/* a3 packs the ring frame vpn in the low 16 bits and the chosen transport's
 * l1 index above bit 16 (kernel/dma_window.h): a two-transport owner (gui)
 * must say WHICH device it is programming. */
#define V2_DMA_A3_VPN1_SHIFT 16

/* Syscall helpers */
static long u_ecall4(long sys, long a0, long a1, long a2, long a3) {
#ifdef __riscv
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall"
                 : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3)
                 : "r"(r_a7)
                 : "memory");
    return r_a0;
#else
    (void)sys; (void)a0; (void)a1; (void)a2; (void)a3;
    return -1;
#endif
}

static long u_invoke(long op, long a1, long a2, long a3) {
    return u_ecall4(V2_INVOKE, op, a1, a2, a3);
}

/* Memory fence for device-kick ordering */
static inline void virtio_fence(void) {
#ifdef __riscv
    asm volatile("fence rw,rw" ::: "memory");
#else
    __asm__ volatile("" ::: "memory");
#endif
}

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

    ring->ring_vpn = ((unsigned long)(uintptr_t)ring - GUI_U_BASE) >> 12;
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
