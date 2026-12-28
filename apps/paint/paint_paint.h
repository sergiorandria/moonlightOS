/*
 * paint_paint.h - tool glyphs, chrome and resize painting.
 *
 * Verbatim split from apps/paint/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares paint state
 * and model helpers defined in earlier headers.
 */
#ifndef APPS_PAINT_PAINT_H
#define APPS_PAINT_PAINT_H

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

#endif /* APPS_PAINT_PAINT_H */
