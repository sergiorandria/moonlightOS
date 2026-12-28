/*
 * paint_input.h - pointer and keyboard input handling.
 *
 * Verbatim split from apps/paint/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares paint state
 * and model helpers defined in earlier headers.
 */
#ifndef APPS_PAINT_INPUT_H
#define APPS_PAINT_INPUT_H

/* One press: tool/colour redraw the chrome, Clear wipes the sheet, and a
 * canvas press starts a stroke (freehand plots its first dot now). */
static void press(uint32_t x, uint32_t y)
{
    int a = pa_press(&pa, x, y, app.cw, app.ch);
    switch (a)
    {
    case PA_ACT_TOOL:
    case PA_ACT_COLOR:
        paint_chrome();
        app_sync(&app);
        break;
    case PA_ACT_CLEAR:
        clear_canvas();
        app_sync(&app);
        break;
    case PA_ACT_DOWN:
        if (!pa_is_shape(pa.tool))
        {
            stroke(pa.ax, pa.ay, pa.ax, pa.ay);
            app_sync(&app);
        }
        break;
    default:
        break;
    }
}

/* Motion with the button held: freehand strokes as a segment from the last
 * point. A shape tool paints nothing until release, because there is no
 * canvas copy to rubber-band over. */
static void drag(uint32_t x, uint32_t y)
{
    int32_t ox = pa.lx, oy = pa.ly;
    if (!pa_move(&pa, x, y, app.cw, app.ch))
        return;
    stroke(ox, oy, pa.lx, pa.ly);
    app_sync(&app);
}

/* Release: a shape tool commits its outline from the anchor, and a freehand
 * stroke has already painted. A release outside the canvas paints nothing,
 * which is also what the hosted panel did. */
static void release(uint32_t x, uint32_t y)
{
    uint32_t c;
    if (!pa_release(&pa, x, y, app.cw, app.ch))
        return;
    c = pa_pen_rgb(&pa);
    if (pa.tool == (uint8_t)PA_TOOL_LINE)
        app_line(&app, pa.ax, pa.ay, pa.lx, pa.ly, c);
    else if (pa.tool == (uint8_t)PA_TOOL_RECT)
    {
        int32_t x0 = pa.ax < pa.lx ? pa.ax : pa.lx;
        int32_t y0 = pa.ay < pa.ly ? pa.ay : pa.ly;
        int32_t w = (pa.ax < pa.lx ? pa.lx - pa.ax : pa.ax - pa.lx) + 1;
        int32_t h = (pa.ay < pa.ly ? pa.ly - pa.ay : pa.ay - pa.ly) + 1;
        app_rect_outline(&app, x0, y0, w, h, c);
    }
    else
    {
        int32_t rx = (pa.ax < pa.lx ? pa.lx - pa.ax : pa.ax - pa.lx) / 2;
        int32_t ry = (pa.ay < pa.ly ? pa.ly - pa.ay : pa.ay - pa.ly) / 2;
        int32_t cx = (pa.ax + pa.lx) / 2;
        int32_t cy = (pa.ay + pa.ly) / 2;
        app_ellipse(&app, cx, cy, rx, ry, c);
    }
    app_sync(&app);
}

/* Keyboard: C/Delete clears the sheet, 1..6 pick a tool. */
static void key_press(uint32_t code)
{
    switch (code)
    {
    case KEY_DELETE:
    case KEY_BACKSPACE:
        clear_canvas();
        break;
    case KEY_1:
        pa.tool = (uint8_t)PA_TOOL_PENCIL;
        pa.drawing = 0u;
        paint_chrome();
        break;
    case KEY_2:
        pa.tool = (uint8_t)PA_TOOL_BRUSH;
        pa.drawing = 0u;
        paint_chrome();
        break;
    case KEY_3:
        pa.tool = (uint8_t)PA_TOOL_ERASER;
        pa.drawing = 0u;
        paint_chrome();
        break;
    case KEY_4:
        pa.tool = (uint8_t)PA_TOOL_LINE;
        pa.drawing = 0u;
        paint_chrome();
        break;
    case KEY_5:
        pa.tool = (uint8_t)PA_TOOL_RECT;
        pa.drawing = 0u;
        paint_chrome();
        break;
    case KEY_6:
        pa.tool = (uint8_t)PA_TOOL_ELLIPSE;
        pa.drawing = 0u;
        paint_chrome();
        break;
    default:
        return;
    }
    app_sync(&app);
}

#endif /* APPS_PAINT_INPUT_H */
