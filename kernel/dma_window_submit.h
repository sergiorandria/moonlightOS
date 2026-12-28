/*
 * dma_window_submit.h - DMA submit INVOKE dispatch and queue programming.
 *
 * Verbatim split from dma_window.c; included only by dma_window.c
 * in the kernel single-TU build. Not standalone: shares queue
 * records and device helpers defined in earlier unity headers.
 */
#ifndef DMA_WINDOW_SUBMIT_H
#define DMA_WINDOW_SUBMIT_H

int syscall_dma_handles(uint64_t op)
{
    return op == V2_INV_DMA_SUBMIT;
}

long syscall_dma_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3)
{
    uint64_t kd[V2_DMA_DESC_MAX * V2_DMA_WORDS_PER_DESC];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    v2_dma_q_t *q;
    unsigned long tid = (unsigned long)cur;
    unsigned long ring_vpn = v2_dma_a3_ring_vpn(a3);
    unsigned long want_vpn1 = v2_dma_a3_transport_vpn1(a3);
    unsigned long want_qidx = v2_dma_a3_qidx(a3);
    unsigned long nwords;
    unsigned long i;
    uint16_t avail;
    uint16_t used;
    unsigned long tr = 0;
    uint32_t qnum;
    unsigned slot = 0;
    volatile uint32_t *regs;
    if (op != V2_INV_DMA_SUBMIT)
        return V2_ERR_INVALID;
    if (a2 < 1 || a2 > (uint64_t)V2_DMA_DESC_MAX)
        return V2_ERR_INVALID;
    nwords = (unsigned long)a2 * V2_DMA_WORDS_PER_DESC;
    /* a1 is a user pointer: range-check BEFORE the copy (S-mode, SUM off). */
    if (!v2_u_range_ok((uintptr_t)a1, nwords))
        return V2_ERR_INVALID;
    u_copy_in(kd, (uintptr_t)a1, nwords);
    if (v2_dma_prepare(&caps, tid, ring_vpn, (const v2_dma_desc *)kd, (unsigned long)a2, ent, &rpa) != V2_DMA_OK)
        return V2_ERR_INVALID;
    /* Resolve WHICH transport this submit programs. An owner with one live
     * transport infers it; an owner with two (gui) must name the l1 index, or
     * the submit fails closed - it must never silently program the other
     * device. The kernel is the only writer of that transport's registers. */
    if (want_vpn1 == 0)
    {
        tr = dev_leaf_transport_for(v2_dev_leaf_pa, (int)tid);
        if (tr == 0)
            return V2_ERR_INVALID; /* no/ambiguous transport: fail closed */
    }
    else
    {
        if (!dev_leaf_transport_lookup(v2_dev_leaf_pa, (int)tid, (int)want_vpn1, &tr) || tr == 0)
            return V2_ERR_INVALID; /* not this owner's live transport: fail closed */
    }
    q = dma_q_for(tid, want_vpn1, want_qidx);
    if (q == 0)
        return V2_ERR_INVALID; /* no free queue slot: fail closed */
    if (!q->bound)
    {
        q->transport_vpn1 = (uint8_t)want_vpn1;
        q->qidx = (uint8_t)want_qidx;
        q->ring_vpn = ring_vpn;
        q->bound = 1;
    }
    else if (q->ring_vpn != ring_vpn)
        return V2_ERR_INVALID; /* one ring frame per (transport, queue) */
    /* Bounded in-flight chains, fail closed: a SINGLE-buffer chain (a device's
     * own buffer) rotates through the descriptor table so a whole event batch
     * can be armed at once - the input device pops one descriptor PER event
     * and rolls the batch back unless every event has a buffer. A
     * multi-descriptor chain is one logical request and needs an idle queue
     * (v2_dma_plan). Either way, nothing is written unless the queue can take
     * the chain. */
    used = q->published ? dma_rd16(rpa.used_pa + 2u) : 0u;
    avail = q->published ? q->avail_idx : 0u;
    /* The kernel performs the one-time bring-up from its own records: the
     * owner's leaf is READ-ONLY and it never programs the device. Negotiation
     * runs once per TRANSPORT (a second run would reset the device and wipe
     * the queues already set up); each queue's geometry once per QUEUE. */
    regs = (volatile uint32_t *)(uintptr_t)tr;
    if (!q->negotiated)
    {
        if (dma_dev_negotiated(tid, want_vpn1))
            q->negotiated = 1; /* a sibling queue of this transport did it */
        else
        {
            if (!dma_device_negotiate(regs))
                return V2_ERR_INVALID; /* device refused the handshake: fail closed */
            q->negotiated = 1;
        }
    }
    if (!q->qready)
    {
        if (!dma_queue_setup(regs, want_qidx, &rpa, &qnum))
            return V2_ERR_INVALID; /* device refused the queue: fail closed */
        q->qnum = qnum;
        q->qready = 1;
    }
    qnum = q->qnum;
    if (!v2_dma_plan(avail, used, (unsigned)qnum, (unsigned)a2, &slot))
        return V2_ERR_INVALID; /* queue full / chain owns the table: fail closed */
    /* Descriptor chain + available entry, written into the caller's frame.
     * The avail RING slot advances one per chain, modulo the REAL queue length
     * (not DESC_MAX); the entry names the chain's head descriptor. */
    for (i = 0; i < (unsigned long)a2; i++)
    { /* bound: V2_DMA_DESC_MAX */
        dma_wr_desc(rpa.desc_pa + ((unsigned long)slot + i) * V2_DMA_DESC_BYTES, &ent[i]);
    }
    dma_wr16(rpa.avail_pa + 4u + (unsigned long)(avail % (uint16_t)qnum) * 2u, (uint16_t)slot);
    asm volatile("fence iorw,iorw" ::: "memory");
    dma_wr16(rpa.avail_pa + 2u, (uint16_t)(avail + 1u));
    asm volatile("fence iorw,iorw" ::: "memory");
    q->published = 1;
    q->avail_idx = (uint16_t)(avail + 1u);
    asm volatile("fence iorw,iorw" ::: "memory");
    regs[V2_MMIO_QUEUE_NOTIFY / 4u] = (uint32_t)want_qidx; /* kick THAT queue */
    asm volatile("fence iorw,iorw" ::: "memory");
    return V2_OK;
}

#endif /* DMA_WINDOW_SUBMIT_H */
