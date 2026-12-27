/*
 * block_request.h - request enqueue and read/write entry points.
 *
 * Verbatim split from block.c; included only by block.c as the driver
 * translation unit. Not standalone: shares device state, ring tables
 * and helpers defined in earlier unity headers.
 */
#ifndef BLOCK_REQUEST_H
#define BLOCK_REQUEST_H

static int blk_enqueue(uint32_t sector, uintptr_t paddr, size_t len, uint8_t is_write)
{
    if (!blk_regs || !dma_pool)
        return -1;
    if (len == 0 || len % BLK_SECTOR || len > BLK_MAX_BYTES)
        return -1;
    uint32_t nsec = (uint32_t)(len / BLK_SECTOR);
    /* Wrap-safe range check against capacity */
    if (sector >= g_nsectors || nsec > g_nsectors - sector)
        return -1;
    if (!block_map_dma(paddr, len))
        return -1;
    if (g_dma_len == 0)
        return -1;
    if (blk_pending >= BLK_QSIZE)
        return -1;
    uint16_t slot = (uint16_t)(blk_head % BLK_QSIZE);
    for (uint16_t i = 0; i < BLK_QSIZE; i++)
    {
        uint16_t s = (uint16_t)((slot + i) % BLK_QSIZE);
        if (!blk_q[s].in_use)
        {
            blk_q[s].paddr = paddr;
            blk_q[s].len = len;
            blk_q[s].sector = sector;
            blk_q[s].is_write = is_write;
            blk_q[s].in_use = 1;
            blk_q[s].done = 0;
            blk_q[s].status = 0;
            blk_pending++;
            blk_head = (uint16_t)((s + 1u) % BLK_QSIZE);
            blk_st.pending = blk_pending;
#ifdef __riscv
            /* Real device: program the descriptor chain + notify. The ring
             * may hold fewer triples than shadow slots (device queue size);
             * roll back the shadow alloc when the ring is full. */
            if (b_desc_n == 0)
            {
                blk_q[s].in_use = 0;
                if (blk_pending > 0)
                    blk_pending--;
                blk_st.pending = blk_pending;
                return -1;
            }
            block_chain_program(s, b_desc_free[--b_desc_n], paddr, len, is_write);
#else
            /* Host-sim: program the virtual-device chain + queue notify.
             * Roll back the shadow alloc when the ring is full. */
            if (h_free_n == 0)
            {
                blk_q[s].in_use = 0;
                if (blk_pending > 0)
                    blk_pending--;
                blk_st.pending = blk_pending;
                return -1;
            }
            if (!block_host_chain(s, h_free[--h_free_n], paddr, len, is_write))
            {
                blk_q[s].in_use = 0;
                if (blk_pending > 0)
                    blk_pending--;
                blk_st.pending = blk_pending;
                return -1;
            }
            vmm_w((volatile uint32_t *)blk_regs, VMM_QNOTIFY, 0u);
            vmm_fence();
#endif
            return (int)len;
        }
    }
    return -1;
}

/* Derive the DMA address for a pool buffer. Bring-up identity maps the
 * pool (VA == PA), so the address is the pointer value; on purecap it is the
 * capability's address (bounds stay on the caller's cap, ownership is proven
 * by block_map_dma, never by this cast alone). */
static uintptr_t block_buf_paddr(const void *buf)
{
#ifdef __CHERI_PURE_CAPABILITY__
    return cheri_address_get(buf);
#else
    return (uintptr_t)buf;
#endif
}

int block_read(uint32_t sector, void *buf, size_t len)
{
    if (!blk_regs || !buf)
        return -1;
    if (len % 512)
        return -1;
    return blk_enqueue(sector, block_buf_paddr(buf), len, VIRTIO_BLK_T_IN);
}

int block_write(uint32_t sector, const void *buf, size_t len)
{
    if (!blk_regs || !buf)
        return -1;
    if (len % 512)
        return -1;
    return blk_enqueue(sector, block_buf_paddr(buf), len, VIRTIO_BLK_T_OUT);
}

#endif /* BLOCK_REQUEST_H */
