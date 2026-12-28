/*
 * vga_init.h - capability validation and bounded framebuffer pixel access.
 *
 * Verbatim split from vga.c; included only by vga.c in the driver
 * single-TU build. Not standalone: shares framebuffer state, stats
 * and draw helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VGA_INIT_H
#define DRIVERS_VGA_INIT_H

int vga_drv_init(CHERI_CAP fb_cap, uintptr_t paddr, size_t len) {
    if (!cheri_tag_get(fb_cap)) return -1;
    if (cheri_base_get(fb_cap) != paddr) return -1;
    if (cheri_length_get(fb_cap) < len) return -1;
    if (len < (size_t)VGA_DRV_WIDTH * VGA_DRV_HEIGHT * 4u) return -1;
    g_vga.fb_cap = fb_cap;
    g_vga.fb_paddr = paddr;
    g_vga.fb_len = len;
    g_vga.width = VGA_DRV_WIDTH; g_vga.height = VGA_DRV_HEIGHT; g_vga.bpp = 32;
    // prove bounds
    if (!cheri_cap_is_valid(fb_cap, paddr, len, CHERI_PERM_LOAD|CHERI_PERM_STORE)) return -1;
    return 0;
}

#if defined(__riscv)
static uintptr_t vga_cap_addr(CHERI_CAP c) {
#ifdef __CHERI_PURE_CAPABILITY__
    return cheri_address_get(c);
#else
    return c.addr;
#endif
}
#endif

static volatile uint32_t *vga_fb(void) {
#if defined(__riscv)
    return (volatile uint32_t*)vga_cap_addr(g_vga.fb_cap);
#else
    (void)g_vga;
    return (volatile uint32_t*)vga_host_fb;
#endif
}

static size_t vga_max_pixels(void) {
    size_t by_cap = g_vga.fb_len / 4u;
    size_t by_mode = (size_t)g_vga.width * g_vga.height;
    return by_cap < by_mode ? by_cap : by_mode;
}

static inline void vga_px_put(size_t idx, uint32_t color) {
    if (idx >= vga_max_pixels()) { g_vga_st.oob_rejects++; return; }
    vga_fb()[idx] = color;
    g_vga_st.pixels_written++;
}

#endif /* DRIVERS_VGA_INIT_H */
