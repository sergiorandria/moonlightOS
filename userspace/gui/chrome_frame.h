/*
 * chrome_frame.h - window frame, menu bar and control button geometry.
 *
 * Verbatim split from chrome.h; included only by that header. Not
 * standalone: shares palette and layout constants defined in earlier
 * unity headers.
 */
#ifndef GUI_CHROME_FRAME_H
#define GUI_CHROME_FRAME_H

/* ---- frame geometry ---------------------------------------------------- */

/* Outer rect = border + title + client. The title bar spans the full
 * width; the side and bottom borders sit below it. */
static inline uint32_t chrome_client_x(uint32_t x)
{
    return x + CHROME_BORDER;
}

static inline uint32_t chrome_client_y(uint32_t y)
{
    return y + (uint32_t)CHROME_H;
}

static inline uint32_t chrome_client_w(uint32_t w)
{
    return w - 2u * (uint32_t)CHROME_BORDER;
}

static inline uint32_t chrome_client_h(uint32_t h)
{
    return h - (uint32_t)CHROME_H - (uint32_t)CHROME_BORDER;
}

/* ---- window menu bar --------------------------------------------------- *
 * Every window that carries a menu puts a face-grey band under the caption.
 * The band is non-client, like the caption: the server paints and hit-tests
 * it, the app only names its titles and items. Height: Windows 98 derives
 * MenuHeight from SPI_GETNONCLIENTMETRICS, whose documented default is -285
 * twips (19 px at 96 dpi). This skin's only font cell is 16 px, so 20 px
 * leaves the same one pixel above and below the ink the 24 px caption does;
 * shrinking the band would clip the glyphs. */
#define CHROME_MENUBAR_H 20
#define CHROME_MENUBAR_PAD 6        /* left inset of the first title */
#define CHROME_MENUBAR_TITLE_PAD 7  /* padding on each side of a title */

/* ---- control buttons --------------------------------------------------- */

/* index 0 is the rightmost button (close), then maximize, then minimize. */
static inline uint32_t chrome_btn_x(uint32_t wx, uint32_t ww, uint32_t index)
{
    return wx + ww - (uint32_t)CHROME_BORDER - (uint32_t)CHROME_BTN -
           index * ((uint32_t)CHROME_BTN + (uint32_t)CHROME_BTN_GAP);
}

static inline uint32_t chrome_btn_y(uint32_t wy)
{
    return wy + ((uint32_t)CHROME_H - (uint32_t)CHROME_BTN) / 2u;
}

/* Which control button (CHROME_BTN_CLOSE / CHROME_BTN_MAX / CHROME_BTN_MIN)
 * contains the pointer, or -1. Paint and input share this, so a button
 * cannot be drawn one place and clicked in another. */
static inline int chrome_btn_hit(uint32_t wx, uint32_t wy, uint32_t ww, uint32_t px, uint32_t py)
{
    uint32_t by = chrome_btn_y(wy);
    uint32_t i;
    if (ww < (uint32_t)CHROME_BORDER + (uint32_t)CHROME_BTN)
        return -1;
    if (py < by || py >= by + (uint32_t)CHROME_BTN)
        return -1;
    for (i = 0; i < (uint32_t)CHROME_BTN_COUNT; i++)
    {
        uint32_t bx = chrome_btn_x(wx, ww, i);
        if (px >= bx && px < bx + (uint32_t)CHROME_BTN)
            return (int)i;
    }
    return -1;
}

/* Title glyphs that fit beside the control buttons. */
static inline uint32_t chrome_title_chars(uint32_t ww)
{
    uint32_t used = (uint32_t)CHROME_BORDER;
    used += (uint32_t)CHROME_BTN_COUNT * ((uint32_t)CHROME_BTN + (uint32_t)CHROME_BTN_GAP);
    used += 12u; /* left padding, gap to the buttons, one bold column */
    if (ww <= used)
        return 0u;
    return (ww - used) / 8u;
}

#endif /* GUI_CHROME_FRAME_H */
