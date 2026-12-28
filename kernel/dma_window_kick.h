/*
 * dma_window_kick.h - read-only leaf store-kick fault hook.
 *
 * Verbatim split from dma_window.c; included only by dma_window.c
 * in the kernel single-TU build. Not standalone: shares queue
 * records and device helpers defined in earlier unity headers.
 */
#ifndef DMA_WINDOW_KICK_H
#define DMA_WINDOW_KICK_H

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
        /* The line is now low, so a claim that has not happened yet would read
         * 0 and never post the badge. The ack means the owner observed
         * completion, so deliver it here (idempotent with irq_trap). */
#ifdef __riscv
        irq_deliver_kind((uint8_t)cur, IRQ_KIND_BLK);
#endif
    }
    asm volatile("fence iorw,iorw" ::: "memory");
    return 1;
}

#endif /* DMA_WINDOW_KICK_H */
