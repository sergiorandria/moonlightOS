/*
 * app_paint.h - client-area paint primitives.
 *
 * Verbatim split from app.h; included only by app.h in each app
 * single-TU build. Not standalone: shares app_t, protocol constants
 * and helpers defined by app.h and earlier unity headers.
 */
#ifndef APP_PAINT_H
#define APP_PAINT_H

/* ---- paint primitives -------------------------------------------------- */

/* One exact-colour rectangle (client-local). */
static inline void app_fill(app_t *a, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    if (w == 0u || h == 0u)
        return;
    app_paint(a, GUI_RPC_WM_PAINT, a->win, ((uint64_t)x << 16) | y, ((uint64_t)w << 16) | h, rgb & 0x00FFFFFFu);
}

/* The 98 relief: a 1px highlight on the top/left, shadow on bottom/right. */
static inline void app_bevel(app_t *a, uint32_t x, uint32_t y, uint32_t w, uint32_t h, int raised)
{
    uint32_t hi = raised ? WIN98_HI : WIN98_SHADOW;
    uint32_t lo = raised ? WIN98_SHADOW : WIN98_HI;
    if (w < 2u || h < 2u)
        return;
    app_fill(a, x, y, w, 1u, hi);
    app_fill(a, x, y, 1u, h, hi);
    app_fill(a, x, y + h - 1u, w, 1u, lo);
    app_fill(a, x + w - 1u, y, 1u, h, lo);
}

static inline uint32_t app_glyph_adv(char c)
{
    unsigned idx = (unsigned)(unsigned char)c;
    if (idx >= 128u)
        idx = 0u;
    return text_adv(c, gui_font8x16[idx]);
}

static inline uint32_t app_text_w(const char *s)
{
    uint32_t w = 0;
    while (*s != '\0') /* bound: NUL-terminated */
    {
        w += app_glyph_adv(*s);
        s++;
    }
    return w;
}

/* Text in the UI font, clipped to `maxw` client pixels. The server inks up
 * to four glyphs per call with the same proportional advances, so runs are
 * cut at four cells and positioned by the app. `fg` is 24-bit RGB and the
 * background is whatever the caller already painted - a client fills the
 * cell (button face, display field) first. */
static inline void app_text(app_t *a, uint32_t x, uint32_t y, const char *s, uint32_t maxw, uint32_t fg)
{
    uint32_t used = 0;
    while (*s != '\0') /* bound: NUL-terminated */
    {
        char run[4];
        uint32_t n = 0, rcw = 0;
        while (n < 4u && s[n] != '\0') /* bound: 4 */
        {
            uint32_t adv = app_glyph_adv(s[n]);
            if (used + rcw + adv > maxw)
                break;
            rcw += adv;
            n++;
        }
        if (n == 0u)
            return;
        for (uint32_t i = 0; i < n; i++) /* bound: 4 */
            run[i] = s[i];
        {
            uint32_t chars = 0;
            for (uint32_t i = 0; i < n; i++) /* bound: 4 */
                chars |= (uint32_t)(uint8_t)run[i] << (8u * i);
            app_paint(a, GUI_RPC_WM_TEXT_RGB, a->win, ((uint64_t)(x + used) << 16) | y,
                      ((uint64_t)n << 24) | (fg & 0x00FFFFFFu), chars);
        }
        used += rcw;
        s += n;
    }
}

/* One push button: face, raised relief and a centred label, clipped so a
 * long caption never paints outside the control. */
static inline void app_button(app_t *a, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const char *label, int enabled)
{
    uint32_t lw, tx, ty;
    if (w < 2u || h < 2u)
        return;
    app_fill(a, x, y, w, h, WIN98_FACE);
    app_bevel(a, x, y, w, h, 1);
    if (!enabled)
    {
        app_fill(a, x + 1u, y + 1u, w - 2u, h - 2u, WIN98_FACE);
        app_fill(a, x, y, w, 1u, WIN98_LT);
        app_fill(a, x, y, 1u, h, WIN98_LT);
        app_fill(a, x, y + h - 1u, w, 1u, WIN98_SHADOW);
        app_fill(a, x + w - 1u, y, 1u, h, WIN98_SHADOW);
    }
    lw = app_text_w(label);
    if (lw + 4u > w)
        lw = w > 4u ? w - 4u : 0u;
    tx = x + (w - lw) / 2u;
    ty = y + (h - TEXT_GLYPH_H) / 2u + 2u;
    app_text(a, tx, ty, label, lw, enabled ? WIN98_TEXT : WIN98_TEXT_DIS);
}

/* Fixed-cell run: every glyph sits on an 8-pixel grid. A caret is
 * positioned at column * TEXT_GLYPH_W, so a proportional run would drift
 * away from it; the editor page uses this. */
static inline void app_text_grid(app_t *a, uint32_t x, uint32_t y, const char *s, uint32_t max, uint32_t fg)
{
    uint32_t i;
    for (i = 0; i < max && s[i] != '\0'; i++) /* bound: max */
        app_paint(a, GUI_RPC_WM_TEXT_RGB, a->win, ((uint64_t)(x + i * TEXT_GLYPH_W) << 16) | y,
                  ((uint64_t)1u << 24) | (fg & 0x00FFFFFFu), (uint32_t)(uint8_t)s[i]);
}

#endif /* APP_PAINT_H */
