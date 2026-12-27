/*
 * block_io.h - driver init, DMA pool window, capacity and stats.
 *
 * Verbatim split from block.c; included only by block.c as the driver
 * translation unit. Not standalone: shares device state, ring tables
 * and helpers defined in earlier unity headers.
 */
#ifndef BLOCK_IO_H
#define BLOCK_IO_H

bool block_driver_init(blk_caps_t c, void *dma_mem, size_t dma_len)
{
    caps = c;
    if (c.mmio_len < 0x1000)
        return false;
#ifdef __CHERI_PURE_CAPABILITY__
    __capability void *cap = (void *)c.mmio_base;
    if (!__builtin_cheri_tag_get(cap))
        return false;
    if (__builtin_cheri_length_get(cap) < c.mmio_len)
        return false;
    blk_regs = (__capability volatile uint32_t *)cap;
#else
    if (!vmm_range_within(0x10000000u, 0x10000000u, c.mmio_base, c.mmio_len))
        return false;
#if defined(__riscv)
    blk_regs = (volatile uint32_t *)c.mmio_base;
#else
    /* Host sim: physical MMIO is not host-valid; bind the host-backed
     * virtual-device regs (identity + rings, reset above). */
    block_host_reset();
    blk_regs = (volatile uint32_t *)host_blk_regs;
#endif
#endif
    dma_pool = (uint8_t *)dma_mem;
    dma_pool_size = dma_len;
    // The DMA pool window must be bound before DMA (checked on every enqueue)
#ifdef __riscv
    /* Production: refuse to run against an unvalidated MMIO device. */
    if (!block_transport_probe())
    {
        blk_regs = NULL;
        return false;
    }
#endif
    return true;
}

/* Bind the DMA pool window. Must precede any I/O. There is no IOMMU: the pool
 * bounds are the driver-side range the device may see, and the kernel
 * re-validates every submitted (vpn,off) against the driver's own frames. */
bool block_set_dma(uintptr_t dma_paddr, size_t dma_size)
{
    if (dma_size == 0 || dma_size % PAGE_SIZE || dma_paddr % PAGE_SIZE ||
        dma_paddr > UINTPTR_MAX - dma_size)
        return false;
    g_dma_base = dma_paddr;
    g_dma_len = dma_size;
    return true;
}

bool block_dma_map(uintptr_t paddr, size_t size, uint32_t perms)
{
    (void)perms;
    if (g_dma_len == 0 || size == 0 ||
        !vmm_range_within(g_dma_base, g_dma_len, paddr, size))
        return false;
    return true;
}

bool block_dma_unmap(uintptr_t paddr)
{
    (void)paddr; /* no window state to tear down without an IOMMU */
    return g_dma_len != 0;
}

bool block_dma_check(uintptr_t paddr, size_t len, bool is_write)
{
    (void)is_write;
    if (g_dma_len == 0)
        return false;
    return vmm_range_within(g_dma_base, g_dma_len, paddr, len);
}

void block_set_capacity(uint32_t nsectors)
{
    g_nsectors = nsectors;
}
uint32_t block_capacity(void)
{
    return g_nsectors;
}

void block_stats(blk_stats_t *out)
{
    if (!out)
        return;
    *out = blk_st;
    out->pending = blk_pending;
}

// Pool-membership precheck for a DMA buffer: the buffer must lie entirely
// inside the driver's DMA pool (wrap-safe). This is the driver-side boundary;
// the kernel re-validates the same range on submit.
bool block_map_dma(uintptr_t paddr, size_t len)
{
    if (!dma_pool)
        return false;
    return vmm_range_within((uintptr_t)dma_pool, dma_pool_size, paddr, len);
}

#endif /* BLOCK_IO_H */
