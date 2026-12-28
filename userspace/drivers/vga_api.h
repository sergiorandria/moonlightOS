/*
 * vga_api.h - stats snapshot, bounded text output and clear.
 *
 * Verbatim split from vga.c; included only by vga.c in the driver
 * single-TU build. Not standalone: shares framebuffer state, stats
 * and draw helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VGA_API_H
#define DRIVERS_VGA_API_H

void vga_drv_stats(vga_drv_stats_t *out) {
    if (!out) return;
    *out = g_vga_st;
}

// CHERI-bounded put - traps on OOB, driver cannot escape FB.
// Returns chars drawn, or -1 when the (x,y) origin itself is out of range.
int vga_drv_puts(const char *s, int x, int y) {
    if (!s) return -1;
    if (g_vga.width == 0) return -1;
    if (x < 0 || y < 0 ||
        (unsigned)x >= VGA_DRV_COLS || (unsigned)y >= VGA_DRV_ROWS) {
        g_vga_st.oob_rejects++;
        return -1;
    }
    int cx = x, drawn = 0;
    while (*s) {
        if (*s == '\n') { cx = x; y++; s++; continue; }
        if ((unsigned)y >= VGA_DRV_ROWS) break; /* clip at bottom */
        if ((unsigned)cx >= VGA_DRV_COLS) { cx = x; y++; if ((unsigned)y >= VGA_DRV_ROWS) break; continue; }
        vga_draw_char_cell(cx, y, *s, VGA_DRV_FG, VGA_DRV_BG);
        drawn++;
        cx++;
        s++;
    }
    return drawn;
}

int vga_drv_putc_at(char c, int x, int y, uint32_t fg, uint32_t bg) {
    if (g_vga.width == 0) return -1;
    if (x < 0 || y < 0 ||
        (unsigned)x >= VGA_DRV_COLS || (unsigned)y >= VGA_DRV_ROWS) {
        g_vga_st.oob_rejects++;
        return -1;
    }
    vga_draw_char_cell(x, y, c, fg, bg);
    return 0;
}

void vga_drv_clear(uint32_t color){
    size_t pixels = vga_max_pixels();
    for(size_t i=0;i<pixels;i++) {
        // CHERI bounds check per store - would trap if i beyond fb_len
        vga_fb()[i]=color;
        g_vga_st.pixels_written++;
    }
    g_vga_st.clears++;
}

#endif /* DRIVERS_VGA_API_H */
