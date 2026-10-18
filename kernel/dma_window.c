/* dma_window.c - R1.4 kernel-owned virtio queue: the target-side submit path.
 *
 * R1.4 (docs/PRODUCTION_READINESS.md, finding K3): with no IOMMU, the only
 * software-enforced boundary is that the device sees addresses the KERNEL
 * chose. V2_INV_FRAME_PA handed a driver the raw PA of its frame and the
 * driver programmed descriptor `addr` fields and the queue registers itself
 * (userspace/cryptblk/v2_main.c). This TU closes that: the kernel is the ONLY
 * writer of the device queue registers (QDESC/QDRV/QDEV/QNUM/QREADY/QNOTIFY),
 * and it translates every device-visible address from a caller-owned
 * (vpn, off, len, dir) tuple after validating the tuple against the caller's
 * OWN VSpace (kernel/dma_window.h). No caller-supplied address reaches a
 * device.
 *
 * Submit handoff (R-C): a3 names the caller-owned ring frame's vpn. The rings
 * stay in the CALLER's own frames - the driver keeps polling its own used
 * ring - so no new VA region and no linker.ld change are needed. The kernel
 * writes the descriptor chain and the available entry into that frame (S-mode
 * identity map of the frame pool), programs the queue registers from its own
 * records, and kicks. Ring layout: kernel/dma_window.h (desc[16] @0, avail
 * @256, used @512; driver headers from 1024).
 *
 * One outstanding request per queue: the kernel records the avail index it
 * last published and reads the frame's used index; a submit while the previous
 * chain is still outstanding is denied (fail closed).
 *
 * Device bring-up is the kernel's, too (Task 1.5): an owner whose driver no
 * longer programs its own queue maps its transport page READ-ONLY
 * (dev_leaf_readonly_owner, applied in dev_wire.c), so it cannot write STATUS,
 * the feature selectors, or the queue registers. The kernel performs the
 * one-time modern-transport negotiation (STATUS ACK|DRIVER, features,
 * FEATURES_OK, DRIVER_OK) and the queue setup on the owner's FIRST submit,
 * from its own records; the owner never writes a device-control register.
 *
 * Two stores the owner still issues are served from the fault path
 * (dma_leaf_store_kick), because the fault address names the register and
 * S-mode sees no store value:
 *   - V2_MMIO_QUEUE_NOTIFY: the kick (the kernel also kicks on submit);
 *   - V2_MMIO_INTERRUPT_ACK: the device interrupt ack - the kernel re-reads
 *     V2_MMIO_INTERRUPT_STATUS and writes it back to IACK (deasserting the
 *     level line). Any other store falls through to the park path.
 *
 * Source: OASIS VirtIO 1.x, sec. 4.2.2 (MMIO register layout) and sec. 2.7.9
 * (split-ring descriptors). Feature negotiation selects no optional feature
 * (DRIVER_FEATURES 0), which matches the drivers' existing "no device
 * features" policy.
 */
#include <stdint.h>

#include "caps.h"
#include "dev_leaves.h"
#include "dma_window.h"
#include "kinternal.h"

/* Per-owner queue record: the kernel's own view of the one ring it programmed.
 * ring_vpn == 0 => no ring yet. Kept kernel-side: the frame only carries what
 * the device must see. */
typedef struct
{
    unsigned long ring_vpn;
    int have;
    int ready;          /* one-time bring-up done (negotiate + queue setup) */
    uint32_t qnum;      /* programmed queue length = min(DESC_MAX, NUM_MAX) */
    uint16_t avail_idx; /* the avail index the kernel last published */
} v2_dma_q_t;

static v2_dma_q_t dma_q[NTHREADS];

/* Frame-pool memory is identity-mapped S-only via l0_frames, so a frame PA is
 * directly addressable here (same pattern as frame_zero/v2_real_write). */
static uint16_t dma_rd16(unsigned long pa)
{
    return *(volatile uint16_t *)(uintptr_t)pa;
}

static void dma_wr16(unsigned long pa, uint16_t v)
{
    *(volatile uint16_t *)(uintptr_t)pa = v;
}

static void dma_wr32(unsigned long pa, uint32_t v)
{
    *(volatile uint32_t *)(uintptr_t)pa = v;
}

/* Write one 16-byte split-ring descriptor (addr/len/flags/next) into the
 * caller's ring frame. */
static void dma_wr_desc(unsigned long pa, const v2_dma_ring_entry_t *e)
{
    volatile v2_dma_ring_entry_t *d = (volatile v2_dma_ring_entry_t *)(uintptr_t)pa;
    d->addr = e->addr;
    d->len = e->len;
    d->flags = e->flags;
    d->next = e->next;
}

/* One-time modern-transport bring-up for an owner whose leaf is READ-ONLY, so
 * the owner cannot (and must not) write any device-control register. Mirrors
 * the sequence the RW drivers issued themselves (userspace/vault/v2_main.c):
 * STATUS reset -> ACK|DRIVER -> read device features, program driver features
 * 0 -> FEATURES_OK (read back) -> queue geometry + ring PAs -> QUEUE_READY ->
 * DRIVER_OK. The queue length is min(V2_DMA_DESC_MAX, QUEUE_NUM_MAX): a device
 * may cap below our bound (QEMU's virtio-rng caps at 8) and QUEUE_NUM must
 * never exceed it, so *qnum names the real length the caller then uses for the
 * avail/used ring index. Returns 1 on success; 0 fail-closed (the owner
 * parks). */
static int dma_device_bringup(volatile uint32_t *regs, const v2_dma_ring_pa_t *rpa, uint32_t *qnum)
{
    unsigned long base = (unsigned long)(uintptr_t)regs;
    uint32_t qmax;
    uint32_t qn;
    regs[V2_MMIO_STATUS / 4u] = 0u; /* reset */
    asm volatile("fence iorw,iorw" ::: "memory");
    regs[V2_MMIO_STATUS / 4u] = V2_MMIO_STATUS_ACK | V2_MMIO_STATUS_DRIVER;
    asm volatile("fence iorw,iorw" ::: "memory");
    /* No driver features: read the device set to advance the handshake, then
     * offer zero (the pre-conversion drivers' policy). */
    regs[V2_MMIO_DEVICE_FEATURES_SEL / 4u] = 0u;
    (void)regs[V2_MMIO_DEVICE_FEATURES / 4u];
    regs[V2_MMIO_DRIVER_FEATURES_SEL / 4u] = 0u;
    regs[V2_MMIO_DRIVER_FEATURES / 4u] = 0u;
    regs[V2_MMIO_STATUS / 4u] = V2_MMIO_STATUS_ACK | V2_MMIO_STATUS_DRIVER | V2_MMIO_STATUS_FEATURES_OK;
    asm volatile("fence iorw,iorw" ::: "memory");
    if (!(regs[V2_MMIO_STATUS / 4u] & V2_MMIO_STATUS_FEATURES_OK))
        return 0;
    /* Queue 0 geometry. QUEUE_NUM must not exceed QUEUE_NUM_MAX (a device may
     * cap below V2_DMA_DESC_MAX); a zero max is unusable. */
    regs[V2_MMIO_QUEUE_SEL / 4u] = 0u;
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

int syscall_dma_handles(uint64_t op)
{
    return op == V2_INV_DMA_SUBMIT;
}

long syscall_dma_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3)
{
    uint64_t kd[V2_DMA_DESC_MAX * V2_DMA_WORDS_PER_DESC];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    unsigned long tid = (unsigned long)cur;
    unsigned long ring_vpn = (unsigned long)a3;
    unsigned long nwords;
    unsigned long i;
    uint16_t avail;
    uint16_t used;
    unsigned long tr;
    uint32_t qnum;
    volatile uint32_t *regs;
    if (op != V2_INV_DMA_SUBMIT)
        return V2_ERR_INVALID;
    if (a2 < 1 || a2 > (uint64_t)V2_DMA_DESC_MAX)
        return V2_ERR_INVALID;
    nwords = (unsigned long)a2 * V2_DMA_WORDS_PER_DESC;
    /* a1 is a user pointer: range-check BEFORE the copy (S-mode, SUM off). */
    if (!v2_range_ok((uintptr_t)a1, nwords, (uintptr_t)0x80800000UL, (uintptr_t)0x82000000UL))
        return V2_ERR_INVALID;
    u_copy_in(kd, (uintptr_t)a1, nwords);
    if (v2_dma_prepare(&caps, tid, ring_vpn, (const v2_dma_desc *)kd, (unsigned long)a2, ent, &rpa) != V2_DMA_OK)
        return V2_ERR_INVALID;
    if (dma_q[tid].have && dma_q[tid].ring_vpn != ring_vpn)
        return V2_ERR_INVALID; /* one queue per owner */
    /* One outstanding per queue, fail closed: the device must have consumed
     * the chain the kernel last published (its used index reaches the avail
     * index) before a new one may be posted. */
    if (dma_q[tid].have)
    {
        used = dma_rd16(rpa.used_pa + 2u);
        if (v2_dma_busy(dma_q[tid].avail_idx, used))
            return V2_ERR_INVALID;
    }
    avail = dma_q[tid].have ? dma_q[tid].avail_idx : 0u;
    /* The transport page is the one Task 1.2 wired into this owner's leaf.
     * An owner with no transport, or with two (gui: kbd+mouse) that the
     * caller cannot disambiguate here, fails closed. The kernel performs the
     * one-time bring-up (negotiation + queue setup, learning the real queue
     * length) on the FIRST submit, then only rings the doorbell: the owner's
     * leaf is READ-ONLY and it never programs the device. */
    tr = dev_leaf_transport_for(v2_dev_leaf_pa, (int)tid);
    if (tr == 0)
        return V2_ERR_INVALID; /* no/ambiguous discovered transport: fail closed */
    regs = (volatile uint32_t *)(uintptr_t)tr;
    if (!dma_q[tid].ready)
    {
        if (!dma_device_bringup(regs, &rpa, &qnum))
            return V2_ERR_INVALID; /* device refused the handshake: fail closed */
        dma_q[tid].qnum = qnum;
        dma_q[tid].ready = 1;
    }
    qnum = dma_q[tid].qnum;
    if ((unsigned long)a2 > (unsigned long)qnum)
        return V2_ERR_INVALID; /* chain longer than the device queue: fail closed */
    /* Descriptor chain + available entry, written into the caller's frame.
     * The avail slot is taken modulo the REAL queue length, not DESC_MAX. */
    for (i = 0; i < (unsigned long)a2; i++)
    { /* bound: V2_DMA_DESC_MAX */
        dma_wr_desc(rpa.desc_pa + i * V2_DMA_DESC_BYTES, &ent[i]);
    }
    dma_wr16(rpa.avail_pa + 4u + (unsigned long)(avail % (uint16_t)qnum) * 2u, 0u); /* chain head id 0 */
    asm volatile("fence iorw,iorw" ::: "memory");
    dma_wr16(rpa.avail_pa + 2u, (uint16_t)(avail + 1u));
    asm volatile("fence iorw,iorw" ::: "memory");
    dma_q[tid].ring_vpn = ring_vpn;
    dma_q[tid].have = 1;
    dma_q[tid].avail_idx = (uint16_t)(avail + 1u);
    asm volatile("fence iorw,iorw" ::: "memory");
    regs[V2_MMIO_QUEUE_NOTIFY / 4u] = 0u; /* kick queue 0 */
    asm volatile("fence iorw,iorw" ::: "memory");
    return V2_OK;
}

/* dma_leaf_store_kick: serve a store fault from an owner whose transport leaf
 * is READ-ONLY. The fault address names the register and S-mode sees no store
 * value, so only two stores can be honoured without decoding a value:
 *   - V2_MMIO_QUEUE_NOTIFY: the kick (write 0);
 *   - V2_MMIO_INTERRUPT_ACK: the device ack - re-read INTERRUPT_STATUS and
 *     write it back, which deasserts the level line.
 * Every other store returns 0 and the caller falls through to the park path. */
int dma_leaf_store_kick(uint64_t fault_addr)
{
    unsigned long va = (unsigned long)fault_addr;
    unsigned long vpn1, off, tr;
    if (!dev_leaf_readonly_owner(cur))
        return 0;
    if (va < 0x80000000UL || va >= 0x82000000UL)
        return 0;
    vpn1 = (va >> 21) & 0x1FFUL; /* Sv39 VPN[1] of the faulting address */
    off = va & 0xFFFUL;
    if (off != V2_MMIO_QUEUE_NOTIFY && off != V2_MMIO_INTERRUPT_ACK)
        return 0; /* only a kick or an interrupt ack is honoured */
    /* The faulting vpn1 must be one of this owner's live device leaves (the
     * transport page wired by vm_wire_device_leaves), else fall through. */
    if (!dev_leaf_transport_lookup(v2_dev_leaf_pa, (int)cur, (int)vpn1, &tr))
        return 0;
    if (off == V2_MMIO_QUEUE_NOTIFY)
        dma_wr32(tr + V2_MMIO_QUEUE_NOTIFY, 0u);
    else
    {
        uint32_t st = *(volatile uint32_t *)(uintptr_t)(tr + V2_MMIO_INTERRUPT_STATUS);
        if (st != 0u)
            dma_wr32(tr + V2_MMIO_INTERRUPT_ACK, st);
    }
    asm volatile("fence iorw,iorw" ::: "memory");
    return 1;
}
