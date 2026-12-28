/*
 * vga_state.h - geometry, framebuffer and stats types and host backing.
 *
 * Verbatim split from vga.c; included only by vga.c in the driver
 * single-TU build. Not standalone: shares framebuffer state, stats
 * and draw helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VGA_STATE_H
#define DRIVERS_VGA_STATE_H

#define VGA_DRV_WIDTH 800u
#define VGA_DRV_HEIGHT 600u
#define VGA_DRV_CELL_W 8u
#define VGA_DRV_CELL_H 16u
#define VGA_DRV_GLYPH_H 8u
#define VGA_DRV_COLS (VGA_DRV_WIDTH / VGA_DRV_CELL_W)
#define VGA_DRV_ROWS (VGA_DRV_HEIGHT / VGA_DRV_CELL_H)
#define VGA_DRV_FG 0x00FFFFFFu
#define VGA_DRV_BG 0x00000000u

typedef struct {
    CHERI_CAP fb_cap;      // bounded 0x40000000 800*600*4
    uintptr_t fb_paddr;
    size_t fb_len;
    uint32_t width, height, bpp;
} vga_drv_t;

typedef struct {
    uint64_t chars_drawn;
    uint64_t pixels_written;
    uint64_t clears;
    uint64_t oob_rejects;
} vga_drv_stats_t;

static vga_drv_t g_vga;
static vga_drv_stats_t g_vga_st;
#if !defined(__riscv)
static uint32_t vga_host_fb[VGA_DRV_WIDTH * VGA_DRV_HEIGHT];
#endif

#endif /* DRIVERS_VGA_STATE_H */
