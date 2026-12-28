/*
 * vga_draw.h - procedural glyph rows and character-cell drawing.
 *
 * Verbatim split from vga.c; included only by vga.c in the driver
 * single-TU build. Not standalone: shares framebuffer state, stats
 * and draw helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VGA_DRAW_H
#define DRIVERS_VGA_DRAW_H

/* Built-in 8x8 glyph: deterministic procedural font (space = blank).
 * Row bit c of character ch: keeps tests meaningful (glyphs differ per
 * char, stable across calls) without a 1K table in the driver. */
static uint8_t vga_glyph_row(uint8_t ch, unsigned row) {
    if (ch == 0x20) return 0x00;
    if (ch < 0x20 || ch > 0x7E) ch = (uint8_t)'?';
    return (uint8_t)(((uint32_t)ch * 31u + row * 17u + (ch >> 2)) & 0xFFu);
}

static void vga_draw_char_cell(int col, int row, char c, uint32_t fg, uint32_t bg) {
    if (col < 0 || row < 0 ||
        (unsigned)col >= VGA_DRV_COLS || (unsigned)row >= VGA_DRV_ROWS) {
        g_vga_st.oob_rejects++;
        return;
    }
    uint8_t ch = (uint8_t)c;
    for (unsigned r = 0; r < VGA_DRV_GLYPH_H; r++) {
        uint8_t bits = vga_glyph_row(ch, r);
        for (unsigned cc = 0; cc < VGA_DRV_CELL_W; cc++) {
            int px = col * (int)VGA_DRV_CELL_W + (int)cc;
            int py = row * (int)VGA_DRV_CELL_H + (int)(r * 2u);
            uint32_t colr = (bits & (1u << cc)) ? fg : bg;
            size_t i0 = (size_t)py * g_vga.width + (size_t)px;
            vga_px_put(i0, colr);
            vga_px_put(i0 + g_vga.width, colr); /* 8x8 doubled to 8x16 */
        }
    }
    g_vga_st.chars_drawn++;
}

#endif /* DRIVERS_VGA_DRAW_H */
