/* apps/paint/main.c - MS Paint as a standalone app ELF.
 *
 * The model is userspace/gui/paint.h, the same host-tested tool/palette
 * state machine the display server used when this was a hosted window; this
 * file is the client half. It owns the window, paints the tool column, the
 * palette band and the canvas with the client pixel primitives, and reads
 * presses, motion and releases from its own endpoint.
 *
 * WHERE THE PIXELS LIVE. The canvas is still the window's own client
 * surface, and this app is the only writer: it streams 1x1 and span fills
 * through the paint ABI as the pointer moves. That means no second
 * framebuffer in app memory and no undo buffer - a 368x272 backup would be
 * 400 KB, which is why the shape tools commit on release instead of
 * rubber-banding over a copy.
 *
 * The freehand stroke is a Bresenham segment between the last point and the
 * new one, so a fast pointer still paints a continuous line rather than a
 * trail of dots. The eraser plots the canvas background, which is the same
 * thing the hosted panel did.
 */
#include "../lib/app.h"

#include "gui/chrome.h"
#include "gui/input.h"
#include "gui/paint.h"

static app_t app;
static pa_t pa;
/* Client size at the last full paint. The server preserves the overlap
 * across a resize, so GUI_EV_SIZE only blanks the newly exposed canvas
 * strips instead of wiping the sheet the way paint_all() does. */
static uint32_t pa_prev_cw, pa_prev_ch;

/* Menu command ids (our own; the bar shape follows Paint's 98 template). */
#define PA_CMD_NEW 1u
#define PA_CMD_EXIT 3u
#define PA_CMD_CLEAR 10u
#define PA_CMD_TOOLBOX 20u  /* checked + grayed: always shown */
#define PA_CMD_COLORBOX 21u /* checked + grayed: always shown */
#define PA_CMD_ABOUT 30u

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

/* Tool pictograms: the six shapes a user has to tell apart at 26 px. */
static void tool_glyph(int t, uint32_t x, uint32_t y)
{
    switch (t)
    {
    case PA_TOOL_PENCIL:
        app_line(&app, (int32_t)x + 7, (int32_t)y + 19, (int32_t)x + 19, (int32_t)y + 7, WIN98_DARK);
        app_line(&app, (int32_t)x + 6, (int32_t)y + 19, (int32_t)x + 7, (int32_t)y + 17, 0xC0A000u);
        break;
    case PA_TOOL_BRUSH: {
        int k;
        for (k = -1; k <= 1; k++) /* bound: 3 */
            app_line(&app, (int32_t)x + 8 + k, (int32_t)y + 19, (int32_t)x + 19 + k, (int32_t)y + 9, WIN98_DARK);
        break;
    }
    case PA_TOOL_ERASER:
        app_fill(&app, x + 7u, y + 8u, 12u, 10u, 0xFFFFFFu);
        app_rect_outline(&app, (int32_t)x + 7, (int32_t)y + 8, 12, 10, WIN98_SHADOW);
        break;
    case PA_TOOL_LINE:
        app_line(&app, (int32_t)x + 7, (int32_t)y + 19, (int32_t)x + 19, (int32_t)y + 7, WIN98_DARK);
        break;
    case PA_TOOL_RECT:
        app_rect_outline(&app, (int32_t)x + 6, (int32_t)y + 8, 14, 11, WIN98_DARK);
        break;
    default:
        app_ellipse(&app, (int32_t)x + 13, (int32_t)y + 13, 7, 5, WIN98_DARK);
        break;
    }
}

/* The non-canvas chrome: tool column, Clear button, current colour and the
 * palette band. Redrawn on a tool/colour change and never touches the
 * canvas, so a user's work survives a palette click. */
static void paint_chrome(void)
{
    uint32_t i;
    uint32_t pal_y = pa_pal_y(app.ch);
    app_fill(&app, 0, 0, PA_TOOL_W < app.cw ? PA_TOOL_W : app.cw,
             pal_y < app.ch ? pal_y : app.ch, WIN98_FACE);
    app_fill(&app, 0, pal_y, app.cw, app.ch - pal_y, WIN98_FACE);
    for (i = 0; i < (uint32_t)PA_TOOL_N; i++) /* bound: PA_TOOL_N */
    {
        uint32_t x, y, w, h;
        int on = pa.tool == (uint8_t)i;
        pa_tool_rect((int)i, &x, &y, &w, &h);
        app_fill(&app, x, y, w, h, on ? WIN98_CLIENT_BG : WIN98_FACE);
        app_bevel(&app, x, y, w, h, on ? 0 : 1);
        tool_glyph((int)i, x, y);
    }
    /* Clear: a white sheet with a red cross. */
    app_fill(&app, PA_CLEAR_X, PA_CLEAR_Y, PA_CLEAR_W, PA_CLEAR_H, WIN98_FACE);
    app_bevel(&app, PA_CLEAR_X, PA_CLEAR_Y, PA_CLEAR_W, PA_CLEAR_H, 1);
    app_fill(&app, PA_CLEAR_X + 7u, PA_CLEAR_Y + 6u, 12u, 14u, WIN98_CLIENT_BG);
    app_rect_outline(&app, (int32_t)PA_CLEAR_X + 7, (int32_t)PA_CLEAR_Y + 6, 12, 14, WIN98_SHADOW);
    app_line(&app, (int32_t)PA_CLEAR_X + 9, (int32_t)PA_CLEAR_Y + 9, (int32_t)PA_CLEAR_X + 16, (int32_t)PA_CLEAR_Y + 17,
             0xC00000u);
    app_line(&app, (int32_t)PA_CLEAR_X + 16, (int32_t)PA_CLEAR_Y + 9, (int32_t)PA_CLEAR_X + 9, (int32_t)PA_CLEAR_Y + 17,
             0xC00000u);
    /* Current colour: face box with a sunken swatch. */
    app_fill(&app, PA_FG_X, PA_FG_Y, PA_FG_W, PA_FG_H, WIN98_FACE);
    app_bevel(&app, PA_FG_X, PA_FG_Y, PA_FG_W, PA_FG_H, 0);
    app_fill(&app, PA_FG_X + 4u, PA_FG_Y + 4u, PA_FG_W - 8u, PA_FG_H - 8u, pa_color(pa.fg));
    for (i = 0; i < (uint32_t)PA_SW_N; i++) /* bound: PA_SW_N */
    {
        uint32_t x, y, w, h;
        pa_swatch_rect((int)i, app.ch, &x, &y, &w, &h);
        app_fill(&app, x, y, w, h, pa_color(i));
        app_bevel(&app, x, y, w, h, 0);
        if (pa.fg == (uint8_t)i)
            app_rect_outline(&app, (int32_t)x - 1, (int32_t)y - 1, (int32_t)w + 2, (int32_t)h + 2, WIN98_DARK);
    }
}

static void paint_all(void)
{
    clear_canvas();
    paint_chrome();
    pa_prev_cw = app.cw;
    pa_prev_ch = app.ch;
    app_sync(&app);
}

/* Resize without losing the drawing: the server copied the overlap into
 * the new surface, so repaint the chrome and blank only the canvas area
 * that did not exist before. A shrink needs nothing (the surface itself
 * clipped the drawing). */
static void paint_resized(void)
{
    uint32_t nw = pa_canvas_w(app.cw), nh = pa_canvas_h(app.ch);
    uint32_t pw = pa_canvas_w(pa_prev_cw), ph = pa_canvas_h(pa_prev_ch);

    pa.drawing = 0u;
    paint_chrome();
    if (nw > pw && nh > 0u)
        app_fill(&app, PA_CANVAS_X + pw, PA_CANVAS_Y, nw - pw, nh, PA_BG_RGB);
    if (nh > ph && pw > 0u)
        app_fill(&app, PA_CANVAS_X, PA_CANVAS_Y + ph, pw, nh - ph, PA_BG_RGB);
    pa_prev_cw = app.cw;
    pa_prev_ch = app.ch;
    app_sync(&app);
}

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

static void send_menu(void)
{
    (void)app_menu_bar(&app, 0u, "&File");
    (void)app_menu_item(&app, 0u, 0u, PA_CMD_NEW, 0u, "&New");
    (void)app_menu_sep(&app, 0u, 1u);
    (void)app_menu_item(&app, 0u, 2u, PA_CMD_EXIT, 0u, "E&xit");

    (void)app_menu_bar(&app, 1u, "&Image");
    (void)app_menu_item(&app, 1u, 0u, PA_CMD_CLEAR, 0u, "&Clear Image");

    (void)app_menu_bar(&app, 2u, "&View");
    (void)app_menu_item(&app, 2u, 0u, PA_CMD_TOOLBOX, MENU_F_CHECK | MENU_F_DISABLE,
                        "&Tool Box");
    (void)app_menu_item(&app, 2u, 1u, PA_CMD_COLORBOX, MENU_F_CHECK | MENU_F_DISABLE,
                        "&Color Box");

    (void)app_menu_bar(&app, 3u, "&Help");
    (void)app_menu_item(&app, 3u, 0u, PA_CMD_ABOUT, 0u, "&About Paint...");
}

/* One menu command. Returns 0 to keep running, -1 to exit. */
static int do_command(uint32_t cmd)
{
    switch (cmd)
    {
    case PA_CMD_NEW:
    case PA_CMD_CLEAR:
        clear_canvas();
        app_sync(&app);
        return 0;
    case PA_CMD_ABOUT:
        (void)app_message(&app,
                          "MoonlightOS Paint\n"
                          "Draw with the pencil, brush, line,\n"
                          "rectangle and ellipse tools.",
                          0);
        return 0;
    case PA_CMD_EXIT:
        app_destroy(&app);
        return -1;
    default:
        return 0;
    }
}

int app_main(void)
{
    app_event_t ev;

    pa_init(&pa);
    if (app_open_menu(&app, PA_CLIENT_W, PA_CLIENT_H, "Paint") != 0)
        return 1;
    send_menu();
    paint_all();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_COMMAND:
            if (do_command((uint32_t)ev.w[2]) < 0)
                return 0;
            break;
        case GUI_EV_MOUSE_DOWN:
            if (app_ev_button(&ev) == 1u)
                press(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_MOUSE_MOVE:
            drag(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_MOUSE_UP:
            release(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_KEY:
            if (((uint32_t)ev.w[3] & 0xFFFFu) != 0u)
                key_press((uint32_t)ev.w[2]);
            break;
        case GUI_EV_PAINT:
            /* The server could not preserve the pixels across a resize
             * (or restored the window): ink the whole client again. */
            paint_all();
            break;
        case GUI_EV_SIZE:
            /* The server reallocated the surface and preserved the
             * overlap: redraw the chrome at the new size and blank only
             * the newly exposed sheet. The drawing itself survives. */
            if (pa_prev_cw == 0u)
                paint_all();
            else
                paint_resized();
            break;
        default:
            break;
        }
    }
    return 0;
}
