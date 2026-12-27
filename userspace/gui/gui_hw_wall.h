/*
 * gui_hw_wall.h - wallpaper sampling, desktop paint and clear rect.
 *
 * Verbatim split from gui_hw_desktop.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_WALL_H
#define GUI_HW_WALL_H

/* ---- desktop background ------------------------------------------------ *
 * A night sky with the full Moon, stored as a 400x300 4bpp image (moon_wall.h)
 * and reconstructed at 2x from its 16-colour palette. Doubling by nearest
 * neighbour made every source pixel a hard 2x2 block; instead each output
 * pixel is a fixed 3:1 bilinear blend in RGB. Destination x maps to source
 * x/2 - 1/4, so the sample is 9/16 one palette entry, 3/16 each of its two
 * neighbours and 1/16 the diagonal. The LFB is 32-bit, so the blend may land
 * between palette entries - that is what turns the coarse 400x300 source
 * into a moon that reads photographic at 800x600. Nothing is precomputed:
 * the wall is 60,000 bytes of rodata and no 800x600 buffer ever exists: a
 * wallpaper on this machine must not cost a second framebuffer. Every
 * desktop repaint goes through wall_px(), so an icon erase and the boot
 * paint can never disagree about what the background is. */

/* Palette colour at source pixel (sx,sy), clamped to the image edge: the
 * reconstruction samples one pixel past the border at x=0 and x=799. */
static uint32_t wall_src(int32_t sx, int32_t sy)
{
    uint32_t x = (sx < 0) ? 0u : (uint32_t)sx;
    uint32_t y = (sy < 0) ? 0u : (uint32_t)sy;
    const uint8_t *row;
    uint8_t packed;

    if (x >= (uint32_t)MOON_WALL_W)
        x = (uint32_t)MOON_WALL_W - 1u;
    if (y >= (uint32_t)MOON_WALL_H)
        y = (uint32_t)MOON_WALL_H - 1u;
    row = &moon_wall_px[y * MOON_WALL_ROW_BYTES];
    packed = row[x >> 1];
    return moon_wall_pal[(x & 1u) ? (uint32_t)(packed & 0x0Fu) : (uint32_t)(packed >> 4)];
}

/* Wallpaper pixel at desktop (x,y). Also what a vacated console backing
 * store is replaced with, instead of leaving terminal text on the desktop.
 * R and B ride in one packed lane: the 9+3+3+1 weights sum to 16 and no
 * field can carry into the other, so this is two multiplies per channel
 * pair instead of twelve. */
static uint32_t wall_px(uint32_t x, uint32_t y)
{
    uint32_t sx = x >> 1;
    uint32_t sy = y >> 1;
    int32_t ax = (x & 1u) ? 1 : -1; /* neighbour away from the sample centre */
    int32_t ay = (y & 1u) ? 1 : -1;
    uint32_t c00 = wall_src((int32_t)sx, (int32_t)sy);
    uint32_t c10 = wall_src((int32_t)sx + ax, (int32_t)sy);
    uint32_t c01 = wall_src((int32_t)sx, (int32_t)sy + ay);
    uint32_t c11 = wall_src((int32_t)sx + ax, (int32_t)sy + ay);
    uint32_t rb = ((c00 & 0x00FF00FFu) * 9u + (c10 & 0x00FF00FFu) * 3u +
                   (c01 & 0x00FF00FFu) * 3u + (c11 & 0x00FF00FFu) + 0x00080008u) >> 4;
    uint32_t g = (((c00 >> 8) & 0xFFu) * 9u + ((c10 >> 8) & 0xFFu) * 3u +
                  ((c01 >> 8) & 0xFFu) * 3u + ((c11 >> 8) & 0xFFu) + 8u) >> 4;

    return 0xFF000000u | (rb & 0x00FF00FFu) | ((g & 0xFFu) << 8);
}

static void wall_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t cx, cy, cw, ch, r, c;
    if (!rect_clip_fill(x, y, w, h, &cx, &cy, &cw, &ch))
        return;
    for (r = 0; r < ch; r++) /* bound: 600 */
    {
        uint32_t py = cy + r;
        uint32_t *dst = fb + py * FB_WIDTH;
        for (c = 0; c < cw; c++) /* bound: 800 */
            dst[cx + c] = wall_px(cx + c, py);
    }
    fb_damage(cy, cy + ch);
}

static void desktop_clear_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    wall_blit(x, y, w, h);
}

/* Brand, top-right. White on a 1px navy shadow reads on the desktop colour
 * and is the same treatment the icon captions use. */
static void desktop_brand(void)
{
    uint32_t bx = (uint32_t)GUI_W - 12u - ui_text_w("MoonlightOS");
    ink_text(fb, FB_WIDTH, bx + 1u, 9u, "MoonlightOS", 12u, WIN98_ICON_SHADOW, 1);
    ink_text(fb, FB_WIDTH, bx, 8u, "MoonlightOS", 12u, WIN98_ICON_TEXT, 1);
}

/* Paint the desktop once: flat colour, then the brand. Windows, the taskbar
 * and the icons composite on top of it, so this runs at boot and after any
 * full repaint - never per frame. */
static void desktop_paint(void)
{
    desktop_clear_rect(0, 0, (uint32_t)FB_WIDTH, (uint32_t)FB_HEIGHT);
    desktop_brand();
    fb_damage(0, (uint32_t)FB_HEIGHT);
}

#endif /* GUI_HW_WALL_H */
