/*
 * paint_draw.h - pen colour, stroke rasteriser and canvas clearing.
 *
 * Verbatim split from apps/paint/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares paint state
 * and model helpers defined in earlier headers.
 */
#ifndef APPS_PAINT_DRAW_H
#define APPS_PAINT_DRAW_H

/* The colour a stroke plots: the eraser paints the background. */
static uint32_t pen_rgb(void)
{
    if (pa.tool == (uint8_t)PA_TOOL_ERASER)
        return PA_BG_RGB;
    return pa_pen_rgb(&pa);
}

/* One freehand segment. Each point of the line gets a square blob of side
 * 2r+1 and consecutive blobs overlap, so the union inside a row is one
 * horizontal run: paint the segment a row at a time instead of a pixel at a
 * time. A 260-pixel eraser stroke is 11 fills for the whole band rather than
 * 31,000 one-pixel RPCs, which is the difference between a stroke that keeps
 * up with the pointer and one that takes seconds of IPC. */
static void stroke(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    int r = pa_radius(pa.tool);
    uint32_t c = pen_rgb();
    int32_t ylo = (y0 < y1 ? y0 : y1) - r;
    int32_t yhi = (y0 > y1 ? y0 : y1) + r;
    int32_t y;

    if (ylo < (int32_t)PA_CANVAS_Y)
        ylo = (int32_t)PA_CANVAS_Y;
    if (yhi > (int32_t)pa_canvas_h(app.ch) - 1)
        yhi = (int32_t)pa_canvas_h(app.ch) - 1;
    for (y = ylo; y <= yhi; y++) /* bound: the client height */
    {
        int32_t lo = 0x7FFFFFFF, hi = -0x7FFFFFFF;
        int32_t px = x0, py = y0;
        int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1;
        int32_t dy = y1 > y0 ? y1 - y0 : y0 - y1;
        int32_t sx = x0 < x1 ? 1 : -1;
        int32_t sy = y0 < y1 ? 1 : -1;
        int32_t err = (dy > dx ? -dy : dx) / 2;
        for (;;) /* bound: the segment length */
        {
            if (py - r <= y && y <= py + r)
            {
                if (px - r < lo)
                    lo = px - r;
                if (px + r > hi)
                    hi = px + r;
            }
            if (px == x1 && py == y1)
                break;
            {
                int32_t e2 = err;
                if (e2 > -dx)
                {
                    err -= dy;
                    px += sx;
                }
                if (e2 < dy)
                {
                    err += dx;
                    py += sy;
                }
            }
        }
        if (lo > hi)
            continue;
        if (lo < (int32_t)PA_CANVAS_X)
            lo = (int32_t)PA_CANVAS_X;
        if (hi > (int32_t)app.cw - 1)
            hi = (int32_t)app.cw - 1;
        if (lo > hi)
            continue;
        app_fill(&app, (uint32_t)lo, (uint32_t)y, (uint32_t)(hi - lo + 1), 1u, c);
    }
}

/* Blank sheet: the whole canvas in the background colour. */
static void clear_canvas(void)
{
    uint32_t cy = pa_canvas_h(app.ch);
    if (app.cw > PA_CANVAS_X && cy > 0u)
        app_fill(&app, PA_CANVAS_X, PA_CANVAS_Y, pa_canvas_w(app.cw), cy, PA_BG_RGB);
}

#endif /* APPS_PAINT_DRAW_H */
