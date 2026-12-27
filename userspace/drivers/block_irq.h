/*
 * block_irq.h - completion hooks, IRQ drain and micro-reboot.
 *
 * Verbatim split from block.c; included only by block.c as the driver
 * translation unit. Not standalone: shares device state, ring tables
 * and helpers defined in earlier unity headers.
 */
#ifndef BLOCK_IRQ_H
#define BLOCK_IRQ_H

/* Device completion hooks (host-sim device step + target test hook).
 * Both go through the used ring: the device writes completions, the IRQ
 * path drains them. Returns the number completed. */
uint16_t block_sim_complete(uint16_t n)
{
#if !defined(__riscv)
    return block_device_emulate(n, 0);
#else
    uint16_t marked = 0;
    for (uint16_t i = 0; i < BLK_QSIZE && marked < n; i++)
    {
        if (blk_q[i].in_use && !blk_q[i].done)
        {
            blk_q[i].done = 1;
            blk_q[i].status = 0;
            marked++;
        }
    }
    return marked;
#endif
}

uint16_t block_sim_fail(uint16_t n)
{
#if !defined(__riscv)
    return block_device_emulate(n, 1);
#else
    uint16_t marked = 0;
    for (uint16_t i = 0; i < BLK_QSIZE && marked < n; i++)
    {
        if (blk_q[i].in_use && !blk_q[i].done)
        {
            blk_q[i].done = 1;
            blk_q[i].status = 1;
            marked++;
        }
    }
    return marked;
#endif
}

void block_driver_handle_irq(void)
{
    uint32_t status;
    if (!blk_regs)
        return;
    blk_st.irqs++;
#ifdef __riscv
    /* Real completion path: used ring -> shadow done flags. */
    (void)vmm_irq_ack(blk_regs);
    block_drain_used();
    status = 0;
#else
    /* Host-sim completion path: used ring -> shadow done flags, then ACK
     * exactly what was pending via the ISTATUS/IACK registers. */
    status = blk_regs[VMM_ISTATUS / 4u];
    block_host_drain();
#endif
    uint32_t drained = 0;
    for (uint16_t i = 0; i < BLK_QSIZE && drained < BLK_MAX_DRAIN; i++)
    {
        if (!blk_q[i].in_use || !blk_q[i].done)
            continue;
        bool confined = false;
        if (g_dma_len != 0)
            confined = vmm_range_within(g_dma_base, g_dma_len, blk_q[i].paddr, blk_q[i].len);
        uint8_t was_write = blk_q[i].is_write;
        size_t blen = blk_q[i].len;
        uint8_t dev_ok = blk_q[i].status;
        blk_q[i].in_use = 0;
        blk_q[i].done = 0;
        if (blk_pending > 0)
            blk_pending--;
        if (confined && dev_ok == 0)
        {
            if (was_write)
            {
                blk_st.writes++;
                blk_st.write_bytes += blen;
            }
            else
            {
                blk_st.reads++;
                blk_st.read_bytes += blen;
            }
        }
        else
        {
            blk_st.errors++;
        }
        drained++;
    }
    blk_st.pending = blk_pending;
    /* ACK exactly what was pending, via MMIO (never kernel memory). */
#ifdef __riscv
    (void)status;
#else
    if (status)
    {
        vmm_w((volatile uint32_t *)blk_regs, VMM_IACK, status);
        /* Host-sim device side effect: ACK clears the pending ISTATUS bits
         * (real devices do this in hardware; vmm_w only stores the reg). */
        host_blk_regs[VMM_ISTATUS / 4u] &= (uint32_t)~status;
        vmm_fence();
    }
#endif
}

bool block_driver_reboot(void)
{
    // Micro-reboot: clear queues, re-init with same caps, no kernel restart.
    // The driver only drops its own DMA pool window binding; revocation of
    // the underlying caps is the kernel/mem_server's job over IPC, re-bound
    // before the next block_set_dma.
    g_dma_base = 0;
    g_dma_len = 0;
    memset(blk_q, 0, sizeof(blk_q));
    blk_head = 0;
    blk_pending = 0;
    memset(&blk_st, 0, sizeof(blk_st));
    /* block_driver_init resets the transport (host rings / target probe). */
    return block_driver_init(caps, dma_pool, dma_pool_size);
}

#endif /* BLOCK_IRQ_H */
