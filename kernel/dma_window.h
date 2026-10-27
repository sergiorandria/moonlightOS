/* kernel/dma_window.h - R1.4 validated DMA window: the pure per-owner
 * virtio-queue model (validator + ring builder + leaf protection policy).
 *
 * R1.4 (docs/PRODUCTION_READINESS.md, finding K3): with no IOMMU, the only
 * software-enforced boundary is that the device sees addresses the KERNEL
 * chose. The caller names each device-visible buffer as a (vpn, off, len,
 * dir) tuple in ITS OWN VSpace (struct v2_dma_desc, kernel/kinternal.h); this
 * header resolves each tuple against the caller's mappings, rejects any tuple
 * the caller does not own, and produces the device-visible address itself
 * (V2_FRAME_PHYS_BASE + frame*4096 + off). No caller-supplied address ever
 * reaches a device. Empty IOMMU facade: userspace/abi/iommu.h (deleted with
 * its consumer in Task 1.5).
 *
 * Host-testable: no MMIO and no page tables. syscall_dma_invoke()
 * (kernel/dma_window.c) and tests/test_dma_window.c drive the SAME helpers
 * (the caps.h / dev_leaves.h precedent), so the test covers the real policy,
 * never a parallel copy.
 *
 * Source for the register offsets and descriptor flags: OASIS VirtIO 1.x,
 * sec. 4.2.2 "MMIO Device Register Layout" and sec. 2.7.9 "The Virtqueue
 * Descriptor" (split ring). The values are normative.
 */
#ifndef V2_DMA_WINDOW_H
#define V2_DMA_WINDOW_H

#include <stdint.h>

#include "caps.h"
#include "kinternal.h" /* v2_dma_desc, V2_FRAME_PHYS_BASE, V2_VPN_SLOTS */
#include "services.h"

/* ---- virtio-MMIO registers (VirtIO 1.x sec. 4.2.2). The kernel is the ONLY
 * writer of the device-control and queue registers; a converted driver maps
 * its transport leaf READ-ONLY and every store it issues faults here. ---- */
#define V2_MMIO_DEVICE_FEATURES 0x010u
#define V2_MMIO_DEVICE_FEATURES_SEL 0x014u
#define V2_MMIO_DRIVER_FEATURES 0x020u
#define V2_MMIO_DRIVER_FEATURES_SEL 0x024u
#define V2_MMIO_QUEUE_SEL 0x030u
#define V2_MMIO_QUEUE_NUM 0x038u
#define V2_MMIO_QUEUE_NUM_MAX 0x034u /* device's max entries for QUEUE_SEL */
#define V2_MMIO_QUEUE_READY 0x044u
#define V2_MMIO_QUEUE_NOTIFY 0x050u /* the kick: a store the kernel performs */
#define V2_MMIO_INTERRUPT_STATUS 0x060u /* read-only to the owner */
#define V2_MMIO_INTERRUPT_ACK 0x064u    /* the owner's ack store is served here */
#define V2_MMIO_STATUS 0x070u
#define V2_MMIO_QUEUE_DESC_LO 0x080u
#define V2_MMIO_QUEUE_DESC_HI 0x084u
#define V2_MMIO_QUEUE_AVAIL_LO 0x090u
#define V2_MMIO_QUEUE_AVAIL_HI 0x094u
#define V2_MMIO_QUEUE_USED_LO 0x0a0u
#define V2_MMIO_QUEUE_USED_HI 0x0a4u

/* Device status bits (VirtIO 1.x sec. 2.1). */
#define V2_MMIO_STATUS_ACK 1u
#define V2_MMIO_STATUS_DRIVER 2u
#define V2_MMIO_STATUS_DRIVER_OK 4u
#define V2_MMIO_STATUS_FEATURES_OK 8u

/* VirtIO 1.x feature bit 32 lives in the high word (page 1, bit 0). A modern
 * transport MUST accept it before the device will keep FEATURES_OK set; a
 * driver that offers zero features is a legacy-only handshake. Keep the
 * decision pure so the D7 policy is host-testable. */
#define V2_VIRTIO_F_VERSION_1 1u /* high-word bit 0 == feature bit 32 */

static inline int v2_dma_negotiate_features(uint32_t dev_hi, uint32_t *drv_hi)
{
    if (!drv_hi || !(dev_hi & V2_VIRTIO_F_VERSION_1))
        return 0;
    *drv_hi = V2_VIRTIO_F_VERSION_1;
    return 1;
}

/* ---- Ring geometry. The kernel OWNS this layout: a converted driver names
 * only its ring frame's vpn and polls its own used ring. The split is
 * desc[V2_DMA_DESC_MAX] @0, avail @256, used @512, driver buffers from 1024.
 * Bytes [0, V2_DMA_RING_RESERVED) are ring metadata and may NOT be named by a
 * descriptor; [1024, 4096) is free for the driver's own headers AND for the
 * device-writable buffers it names (off >= 1024).
 *
 * The real queue length is qnum = min(V2_DMA_DESC_MAX, QUEUE_NUM_MAX): a
 * device may cap its queue below our bound (QEMU's virtio-rng caps at 8), so
 * the kernel programs QUEUE_NUM = qnum and writes the avail entry at
 * avail % qnum. A converted driver computes the SAME qnum from its own
 * QUEUE_NUM_MAX read and indexes its used ring with it. ---- */
#define V2_DMA_PAGE 4096UL
#define V2_DMA_DESC_MAX 16u  /* upper bound: one queue's descriptor table */
#define V2_DMA_DESC_BYTES 16u /* sizeof(v2_dma_desc): vpn/off/len/dir */
#define V2_DMA_WORDS_PER_DESC (V2_DMA_DESC_BYTES / 8u)
#define V2_DMA_DESC_OFF 0u
#define V2_DMA_AVAIL_OFF 256u
#define V2_DMA_USED_OFF 512u
#define V2_DMA_RING_RESERVED 1024u

/* ---- Transport + queue selection (submit argument a3).
 *
 * An owner with ONE live transport (cryptblk, vault) names only its ring
 * frame's vpn; the kernel resolves the single transport itself. An owner with
 * TWO live transports (gui: kbd vpn1 9, mouse vpn1 10) must say WHICH one, or
 * a submit could silently program the wrong device: a3 packs the transport's
 * l1 index above the ring vpn. vpn1 == 0 keeps the single-transport fallback,
 * so the converted single-device drivers are unchanged.
 *
 * An owner whose device exposes MORE THAN ONE queue on one transport (net:
 * queue 0 = RX, queue 1 = TX) must also say WHICH queue it is programming:
 * a3 packs the queue index above the transport's l1 index. qidx 0 is that
 * transport's queue 0 (the reset default), so the converted single-queue
 * drivers are unchanged. The fields never overlap: vpn [0,16),
 * vpn1 [16,25), qidx [25,32). ---- */
#define V2_DMA_A3_VPN1_SHIFT 16u
#define V2_DMA_VPN1_MASK 0x1FFUL
#define V2_DMA_A3_QIDX_SHIFT 25u
#define V2_DMA_A3_QIDX_MASK 0x7FUL
#define V2_DMA_Q_SLOTS 4 /* (owner, transport, queue) records: gui 2x1, net 1x2 */

/* a3 -> the caller's ring frame vpn (low bits). */
static inline unsigned long v2_dma_a3_ring_vpn(uint64_t a3)
{
    return (unsigned long)(a3 & 0xFFFFu);
}

/* a3 -> the transport's l1 index (0 = "infer the single live transport"). */
static inline unsigned long v2_dma_a3_transport_vpn1(uint64_t a3)
{
    return (unsigned long)((a3 >> V2_DMA_A3_VPN1_SHIFT) & V2_DMA_VPN1_MASK);
}

/* a3 -> the queue index of that transport (0 = the transport's queue 0). */
static inline unsigned long v2_dma_a3_qidx(uint64_t a3)
{
    return (unsigned long)((a3 >> V2_DMA_A3_QIDX_SHIFT) & V2_DMA_A3_QIDX_MASK);
}

/* split-ring descriptor flags (VirtIO 1.x sec. 2.7.9) */
#define V2_DMA_F_NEXT 1u
#define V2_DMA_F_WRITE 2u

/* Caller-visible direction of one descriptor. */
#define V2_DMA_DIR_TO_DEV 0u   /* device reads the buffer (OUT): plain desc */
#define V2_DMA_DIR_FROM_DEV 1u /* device writes the buffer (IN): F_WRITE desc */

/* One descriptor as the kernel programs it into the caller's ring frame. */
typedef struct
{
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} v2_dma_ring_entry_t;

/* Device-visible PAs the kernel programs for the caller's ring frame. */
typedef struct
{
    unsigned long desc_pa;
    unsigned long avail_pa;
    unsigned long used_pa;
} v2_dma_ring_pa_t;

#define V2_DMA_OK 0
#define V2_DMA_ERR (-1)

/* v2_dma_frame_eligible: frame f is mapped somewhere in tid's VSpace, so it
 * is in tid's DMA-eligible frame set. bound: tid's V2_VPN_SLOTS mappings. */
static inline int v2_dma_frame_eligible(const v2_caps_t *caps, unsigned long tid, unsigned long f)
{
    int i;
    if (!caps)
        return 0;
    for (i = 0; i < V2_VPN_SLOTS; i++)
    { /* bound: V2_VPN_SLOTS */
        if (caps->vm[tid][i].valid && caps->vm[tid][i].frame == f)
            return 1;
    }
    return 0;
}

/* v2_dma_busy is TRUE while the device has not consumed the chain the kernel
 * last published: the used index must catch up to the avail index. A
 * multi-descriptor chain is one logical request that owns the whole
 * descriptor table, so it is still admitted only into an idle queue. */
static inline int v2_dma_busy(uint16_t avail_idx, uint16_t used_idx)
{
    return avail_idx != used_idx;
}

/* Chains the device has not consumed yet. 16-bit subtraction keeps this exact
 * across the avail index's 65536 wrap. */
static inline unsigned v2_dma_in_flight(uint16_t avail_idx, uint16_t used_idx)
{
    return (unsigned)(uint16_t)(avail_idx - used_idx);
}

/* Room to publish a chain of n descriptors given that at most qnum may be
 * outstanding. */
static inline int v2_dma_room(uint16_t avail_idx, uint16_t used_idx, unsigned qnum, unsigned n)
{
    return v2_dma_in_flight(avail_idx, used_idx) + n <= qnum;
}

/* v2_dma_plan: where a chain of n descriptors goes, and whether the queue can
 * take it (R1.4 window). ONE-outstanding is not enough for a device that
 * batches events: the input device pops one descriptor PER event and rolls the
 * whole batch back unless every event has a buffer, so the driver must keep a
 * POOL of chains outstanding. A single-descriptor chain therefore ROTATES
 * through the table (slot = avail % qnum) and up to qnum may be outstanding;
 * each is a device's own buffer, and the driver maps the completion's id back
 * to it. A multi-descriptor chain (virtio-blk's header/data/status) is one
 * logical request: it keeps the head of the table and needs an idle queue, so
 * a second chain can never overwrite its slots. Returns 1 and sets *slot on
 * success; 0 (fail closed) otherwise. bound: qnum <= V2_DMA_DESC_MAX. */
static inline int v2_dma_plan(uint16_t avail_idx, uint16_t used_idx, unsigned qnum, unsigned n, unsigned *slot)
{
    if (qnum == 0 || qnum > (unsigned)V2_DMA_DESC_MAX || n == 0 || n > qnum)
        return 0;
    if (n == 1)
    {
        if (!v2_dma_room(avail_idx, used_idx, qnum, 1u))
            return 0; /* queue full: fail closed */
        if (slot)
            *slot = (unsigned)((unsigned)avail_idx % qnum);
        return 1;
    }
    if (v2_dma_busy(avail_idx, used_idx))
        return 0; /* a chain is in flight: the table is not free */
    if (slot)
        *slot = 0u;
    return 1;
}

/* dev_leaf_readonly_owner: per-owner read-only transport leaf (R-A). An owner
 * whose driver no longer programs its own queue maps its transport
 * page(s) READ-ONLY, so any store faults to the kernel - the only writer of
 * queue registers (V2_INV_DMA_SUBMIT) - and a store to the queue-notify
 * register (V2_MMIO_QUEUE_NOTIFY) is served as a kick. Owners converted to
 * the DMA window: cryptblk (Task 1.5), vault, gui and net (Task 1.11). gui
 * maps BOTH its input transports (kbd vpn1 9, mouse vpn1 10) read-only; net
 * maps its one transport read-only and names its RX/TX queues via the a3
 * queue index. */
static inline int dev_leaf_readonly_owner(int tid)
{
    return tid == T_CRYPTBLK || tid == T_VAULT || tid == T_GUI || tid == T_NET;
}

/* v2_dma_prepare: the R1.4 validator + ring builder. Resolves the caller's
 * ring frame (ring_vpn must be a readable mapping of tid), then validates
 * every descriptor: known direction, 1 <= len, off + len within one 4K page,
 * and the named vpn mapped in tid's OWN VSpace. A descriptor may name the ring
 * frame only past the metadata region (drivers keep their request headers
 * there). On success fills out[0..n) with the kernel-chosen ring entries (in
 * order, NEXT-chained) and ring_pa with the three device-visible ring PAs;
 * returns V2_DMA_OK. Any failure returns V2_DMA_ERR with no partial write
 * (out[] is only written once every entry has validated) - fail closed.
 * bound: n <= V2_DMA_DESC_MAX, tid's V2_VPN_SLOTS mappings. */
static inline int v2_dma_prepare(const v2_caps_t *caps, unsigned long tid, unsigned long ring_vpn, const v2_dma_desc *d,
                                 unsigned long n, v2_dma_ring_entry_t *out, v2_dma_ring_pa_t *ring_pa)
{
    int ri;
    unsigned long ring_frame;
    unsigned long i;
    if (!caps || !d || !out || !ring_pa)
        return V2_DMA_ERR;
    if (n < 1 || n > (unsigned long)V2_DMA_DESC_MAX)
        return V2_DMA_ERR;
    if (ring_vpn >= (unsigned long)V2_VPN_SLOTS)
        return V2_DMA_ERR;
    ri = v2_vm_find(caps, tid, ring_vpn);
    if (ri < 0)
        return V2_DMA_ERR;
    /* The driver polls its own used ring, so the ring frame must be readable
     * by the caller; that also proves the ring frame is caller-owned. */
    if (!(caps->vm[tid][ri].rights & V2_RIGHT_R))
        return V2_DMA_ERR;
    ring_frame = caps->vm[tid][ri].frame;
    if (ring_frame >= (unsigned long)V2_FRAMES_MAX)
        return V2_DMA_ERR;
    for (i = 0; i < n; i++)
    { /* bound: V2_DMA_DESC_MAX */
        int mi;
        uint64_t off, len;
        unsigned long f;
        if (d[i].dir != V2_DMA_DIR_TO_DEV && d[i].dir != V2_DMA_DIR_FROM_DEV)
            return V2_DMA_ERR;
        len = (uint64_t)d[i].len;
        off = (uint64_t)d[i].off;
        if (len < 1 || len > (uint64_t)V2_DMA_PAGE)
            return V2_DMA_ERR;
        if (off >= (uint64_t)V2_DMA_PAGE || off + len > (uint64_t)V2_DMA_PAGE)
            return V2_DMA_ERR;
        mi = v2_vm_find(caps, tid, (unsigned long)d[i].vpn);
        if (mi < 0)
            return V2_DMA_ERR; /* not the caller's vpn: the K3 boundary */
        f = caps->vm[tid][mi].frame;
        if (f >= (unsigned long)V2_FRAMES_MAX)
            return V2_DMA_ERR;
        /* A descriptor may touch the ring frame only past its metadata. */
        if ((unsigned long)d[i].vpn == ring_vpn && off < (uint64_t)V2_DMA_RING_RESERVED)
            return V2_DMA_ERR;
        out[i].addr = (uint64_t)V2_FRAME_PHYS_BASE + (uint64_t)f * V2_DMA_PAGE + off;
        out[i].len = (uint32_t)len;
        out[i].flags =
            (uint16_t)((d[i].dir == V2_DMA_DIR_FROM_DEV ? V2_DMA_F_WRITE : 0u) | (i + 1UL < n ? V2_DMA_F_NEXT : 0u));
        out[i].next = (uint16_t)(i + 1UL < n ? i + 1UL : 0UL);
    }
    ring_pa->desc_pa = (unsigned long)V2_FRAME_PHYS_BASE + ring_frame * V2_DMA_PAGE + V2_DMA_DESC_OFF;
    ring_pa->avail_pa = (unsigned long)V2_FRAME_PHYS_BASE + ring_frame * V2_DMA_PAGE + V2_DMA_AVAIL_OFF;
    ring_pa->used_pa = (unsigned long)V2_FRAME_PHYS_BASE + ring_frame * V2_DMA_PAGE + V2_DMA_USED_OFF;
    return V2_DMA_OK;
}

#endif /* V2_DMA_WINDOW_H */
