/*
 * vnet_dma.h - driver initialisation and DMA pool window checks.
 *
 * Verbatim split from virtio_net.c; included only by that translation
 * unit. Not standalone: shares driver caps, queue state and transport
 * helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VNET_DMA_H
#define DRIVERS_VNET_DMA_H

bool net_driver_init(drv_caps_t c) {
    caps = c;
    if (c.mmio_len < 0x1000 || c.mmio_base == 0) return false;
#ifdef __CHERI_PURE_CAPABILITY__
    /* Purecap: c.mmio_base is a sealed Frame cap. Derive exact-bounds cap.
     * Mirrors alloc.c: cheri_bounds_set + seal check. */
    __capability void *raw = (__capability void *)c.mmio_base;
    if (!cheri_tag_get(raw)) return false;
    if (cheri_length_get(raw) < c.mmio_len) return false;
    /* Bounds-exact derivation: same pattern as alloc_frame() cheri_bounds_set */
    __capability void *bounded = cheri_bounds_set(raw, c.mmio_len);
    if (!cheri_tag_get(bounded)) return false;
    if (cheri_length_get(bounded) < c.mmio_len) return false;
    virtio_regs = (volatile uint32_t *)bounded;
#else
    /* Hybrid sim: checked-pointer simulation + CHERI sim bounds */
    if (c.mmio_base < 0x10000000 || c.mmio_base + c.mmio_len > 0x20000000) return false;
    /* Simulate vspace_map with CHERI bounds: construct a sim cap and validate */
    sim_cap_t mmio_cap = {0};
    mmio_cap.base = c.mmio_base;
    mmio_cap.top = c.mmio_base + c.mmio_len;
    mmio_cap.addr = c.mmio_base;
    mmio_cap.tag = 1;
    mmio_cap.sealed = 0;
    mmio_cap.perms = CHERI_PERM_LOAD | CHERI_PERM_STORE;
    if (!cheri_tag_get(mmio_cap)) return false;
    if (cheri_length_get(mmio_cap) < c.mmio_len) return false;
    /* In production, MMIO Frame would be mapped via vspace_map(..., cheri_bounds_set(...)) */
    /* Host sim: 0x10002000 is not host-valid, use host-backed buffer for actual accesses
     * while keeping the sim cap for bounds proof. */
    static uint32_t host_mmio[1024] __attribute__((aligned(4096))) = {0};
    (void)mmio_cap;
    virtio_regs = (volatile uint32_t*)host_mmio;
#endif
#ifdef __riscv
    /* Production: refuse to run against an unvalidated MMIO device. */
    if (!net_transport_probe()) {
        virtio_regs = NULL;
        return false;
    }
#endif
    return true;
}

/* Bind the DMA pool window. Must be called before any DMA. There is no IOMMU:
 * the pool bounds are the driver-side range the device may see, and the kernel
 * re-validates every submitted (vpn,off) against the driver's own frames. */
bool net_driver_set_dma(uintptr_t dma_paddr, size_t dma_size) {
    if (dma_size == 0 || dma_size % PAGE_SIZE || dma_paddr % PAGE_SIZE ||
        dma_paddr > UINTPTR_MAX - dma_size) return false;
    g_dma_base = dma_paddr;
    g_dma_len = dma_size;
    return true;
}

/* A DMA buffer must lie wholly inside the pool. `perms` is accepted for source
 * compatibility with the old window API but is not consulted: the device
 * direction is expressed per-buffer at submit time. */
bool net_driver_dma_map(uintptr_t paddr, size_t size, uint32_t perms) {
    (void)perms;
    if (g_dma_len == 0 || size == 0 ||
        !vmm_range_within(g_dma_base, g_dma_len, paddr, size)) return false;
    return true;
}

bool net_driver_dma_unmap(uintptr_t paddr) {
    (void)paddr; /* no window state to tear down without an IOMMU */
    return g_dma_len != 0;
}

/* Hot-path check: every device-visible buffer must be inside the pool. */
bool net_driver_dma_check(uintptr_t paddr, size_t len, bool is_write) {
    (void)is_write;
    if (g_dma_len == 0) return false;
    return vmm_range_within(g_dma_base, g_dma_len, paddr, len);
}

#endif /* DRIVERS_VNET_DMA_H */
