/*
 * app_pixel.h - clipped pixel, line, outline and ellipse primitives.
 *
 * Verbatim split from app.h; included only by app.h in each app
 * single-TU build. Not standalone: shares app_t, protocol constants
 * and helpers defined by app.h and earlier unity headers.
 */
#ifndef APP_PIXEL_H
#define APP_PIXEL_H

/* ---- client pixel primitives ------------------------------------------ *
 * The server inks rectangles, so a line or an outline is a run of 1x1
 * fills. These clip to the client box themselves: a call that would cross
 * it is denied and ends the paint batch, so the server never sees a stray
 * pixel. The integer shapes are the ones gui_hw.c draws for the server's
 * own panels, so an app and a hosted fallback outline a shape the same way.
 */
static inline void app_pixel(app_t *a, int32_t x, int32_t y, uint32_t rgb)
{
    if (x < 0 || y < 0 || (uint32_t)x >= a->cw || (uint32_t)y >= a->ch)
        return;
    app_fill(a, (uint32_t)x, (uint32_t)y, 1u, 1u, rgb);
}

/* Bresenham between two inclusive endpoints. */
static inline void app_line(app_t *a, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t rgb)
{
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int32_t dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int32_t sx = x0 < x1 ? 1 : -1;
    int32_t sy = y0 < y1 ? 1 : -1;
    int32_t err = (dy > dx ? -dy : dx) / 2;
    for (;;) /* bound: the client width plus height */
    {
        app_pixel(a, x0, y0, rgb);
        if (x0 == x1 && y0 == y1)
            break;
        {
            int32_t e2 = err;
            if (e2 > -dx)
            {
                err -= dy;
                x0 += sx;
            }
            if (e2 < dy)
            {
                err += dx;
                y0 += sy;
            }
        }
    }
}

/* Axis-aligned rectangle outline through four sides. */
static inline void app_rect_outline(app_t *a, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb)
{
    if (w <= 0 || h <= 0)
        return;
    app_line(a, x, y, x + w - 1, y, rgb);
    app_line(a, x, y + h - 1, x + w - 1, y + h - 1, rgb);
    app_line(a, x, y, x, y + h - 1, rgb);
    app_line(a, x + w - 1, y, x + w - 1, y + h - 1, rgb);
}

/* Outline of the ellipse inscribed in the rx/ry box: a pixel is on the
 * outline when it is inside and a right/down neighbour is outside. Integer
 * arithmetic only, so no float and no libm in a freestanding app. */
static inline void app_ellipse(app_t *a, int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint32_t rgb)
{
    int64_t aa = (int64_t)rx * (int64_t)rx;
    int64_t bb = (int64_t)ry * (int64_t)ry;
    int64_t edge;
    int32_t dx, dy;
    if (rx <= 0 || ry <= 0)
    {
        app_pixel(a, cx, cy, rgb);
        return;
    }
    edge = aa * bb;
    for (dy = -ry; dy <= ry; dy++) /* bound: client height */
    {
        for (dx = -rx; dx <= rx; dx++) /* bound: client width */
        {
            int64_t in = (int64_t)dx * dx * bb + (int64_t)dy * dy * aa;
            int64_t in_r = (int64_t)(dx + 1) * (dx + 1) * bb + (int64_t)dy * dy * aa;
            int64_t in_d = (int64_t)dx * dx * bb + (int64_t)(dy + 1) * (dy + 1) * aa;
            if (in <= edge && (in_r > edge || in_d > edge))
                app_pixel(a, cx + dx, cy + dy, rgb);
        }
    }
}

#endif /* APP_PIXEL_H */
