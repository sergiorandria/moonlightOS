/*
 * menu_bar_geom.h - menu text width, title placement and bar hit test.
 *
 * Verbatim split from menu.h; included only by that header. Not
 * standalone: shares menu types and constants defined in earlier
 * unity headers.
 */
#ifndef GUI_MENU_BAR_GEOM_H
#define GUI_MENU_BAR_GEOM_H

/* ---- text and bar geometry -------------------------------------------- */

/* Pixels a label occupies (the '&' is decoration, never ink). */
static inline uint32_t menu_text_w(const char *s)
{
    uint32_t w = 0, i;
    if (s == 0)
        return 0;
    for (i = 0; i + 1u < (uint32_t)MENU_LABEL && s[i] != '\0'; i++) /* bound: MENU_LABEL */
    {
        unsigned idx;
        if (s[i] == '&')
            continue;
        idx = (unsigned)(unsigned char)s[i];
        if (idx >= 128u)
            idx = 0u;
        w += text_adv(s[i], gui_font8x16[idx]);
    }
    return w;
}

static inline uint32_t menu_title_w(const menu_t *m, uint32_t bar)
{
    if (bar >= (uint32_t)MENU_BARS || bar >= (uint32_t)m->nbars)
        return 0u;
    return menu_text_w(m->bar[bar].label) + 2u * (uint32_t)CHROME_MENUBAR_TITLE_PAD;
}

/* Title origin relative to the start of the menu band (window border). */
static inline uint32_t menu_title_x(const menu_t *m, uint32_t bar)
{
    uint32_t x = (uint32_t)CHROME_MENUBAR_PAD, i;
    for (i = 0; i < bar && i < (uint32_t)MENU_BARS; i++) /* bound: MENU_BARS */
        x += menu_title_w(m, i);
    return x;
}

/* Bar under a window-local pointer, or -1. wx/wy are the outer window
 * origin; the band is the CHROME_MENUBAR_H strip under the caption. */
static inline int menu_bar_hit(const menu_t *m, uint32_t wx, uint32_t wy, uint32_t px,
                               uint32_t py)
{
    uint32_t band_y = wy + (uint32_t)CHROME_H;
    uint32_t bx = wx + (uint32_t)CHROME_BORDER;
    uint32_t i;
    if (py < band_y || py >= band_y + (uint32_t)CHROME_MENUBAR_H)
        return -1;
    for (i = 0; i < (uint32_t)m->nbars && i < (uint32_t)MENU_BARS; i++) /* bound: MENU_BARS */
    {
        uint32_t x = bx + menu_title_x(m, i);
        uint32_t w = menu_title_w(m, i);
        if (px >= x && px < x + w)
            return (int)i;
    }
    return -1;
}

#endif /* GUI_MENU_BAR_GEOM_H */
