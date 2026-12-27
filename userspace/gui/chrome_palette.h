/*
 * chrome_palette.h - Windows 98 palette constants and caption ramp.
 *
 * Verbatim split from chrome.h; included only by that header. Not
 * standalone: shares palette and layout constants defined in earlier
 * unity headers.
 */
#ifndef GUI_CHROME_PALETTE_H
#define GUI_CHROME_PALETTE_H

/* ---- Windows 98 palette (0xRRGGBB) ------------------------------------ *
 * Sixteen-plus-grey: one face colour for every control, a hard 2px bevel
 * for relief, a caption ramp and a teal desktop. Only the caption ramps;
 * every other surface is one value. */
#define WIN98_FACE 0xC0C0C0u     /* window frame, buttons, taskbar, menus */
#define WIN98_HI 0xFFFFFFu       /* raised: top and left */
#define WIN98_LT 0xDFDFDFu       /* raised: the inner highlight row */
#define WIN98_SHADOW 0x808080u   /* raised: bottom and right */
#define WIN98_DARK 0x000000u     /* sunken: top and left, and 1px outlines */

#define WIN98_TITLE 0x000080u    /* active caption: left end of the ramp */
#define WIN98_TITLE_END 0x1084D0u /* active caption: right end of the ramp */
#define WIN98_TITLE_IN 0x808080u /* inactive caption band */
#define WIN98_TITLE_FG 0xFFFFFFu
#define WIN98_TITLE_FG_IN 0xC0C0C0u /* grey-on-grey, exactly as 98 draws it */

#define WIN98_CLIENT_BG 0xFFFFFFu /* default client page */
#define WIN98_TEXT 0x000000u
#define WIN98_TEXT_DIS 0x808080u /* disabled label */
#define WIN98_SELECT 0x000080u   /* list selection and menu hot row */
#define WIN98_SELECT_FG 0xFFFFFFu

/* Focused caption: 98 ramps the band horizontally from navy to #1084D0.
 * x is the column inside the band and w its width, so the same call paints
 * a 640px window caption and a 196px panel header, and the last column
 * always lands exactly on WIN98_TITLE_END. An unfocused caption never
 * calls this: it stays the flat WIN98_TITLE_IN. Integer only, one divide
 * per column. */
static inline uint32_t chrome_title_rgb(uint32_t x, uint32_t w)
{
    uint32_t t, d, r, g, b;

    if (w < 2u)
        return WIN98_TITLE;
    t = (x < w) ? x : w - 1u;
    d = w - 1u;
    r = (0x10u * t) / d;
    g = (0x84u * t) / d;
    b = 0x80u + (0x50u * t) / d;
    return (r << 16) | (g << 8) | b;
}

/* ---- desktop background ------------------------------------------------ *
 * 98's default teal. One flat colour: no wallpaper, no gradient, so every
 * window edge and icon outline stays crisp. Change this one constant to
 * repaint the desktop. */
#define WIN98_DESK_BG 0x008080u
/* Desktop icon captions: white with a 1px black shadow, and the navy box
 * behind a picked icon (the caption row only, not the glyph). */
#define WIN98_ICON_TEXT 0xFFFFFFu
#define WIN98_ICON_SHADOW 0x000000u
#define WIN98_ICON_SELECT 0x000080u

/* Start-button flag: four 6x6 tiles, the colours 98's logo uses. */
#define WIN98_FLAG_RED 0xFF0000u
#define WIN98_FLAG_GREEN 0x00A000u
#define WIN98_FLAG_BLUE 0x0000C0u
#define WIN98_FLAG_YELLOW 0xFFC800u

#endif /* GUI_CHROME_PALETTE_H */
