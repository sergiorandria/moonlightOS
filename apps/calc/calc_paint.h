/*
 * calc_paint.h - key, display and whole-grid painting plus key application.
 *
 * Verbatim split from calc/main.c; included only by main.c in
 * the calc single-TU build. Not standalone: shares app, calculator,
 * focus and letterbox state defined in earlier unity headers.
 */
#ifndef CALC_PAINT_H
#define CALC_PAINT_H

static void paint_key(int index)
{
    int key;
    uint32_t x, y, w, h;
    const char *label;
    if (!cell_at(index, &key, &x, &y, &w, &h))
        return;
    label = calc_key_name(key);
    app_button(&app, x + calc_ox, y + calc_oy, w, h, label, 1);
    if (index == focus)
        focus_ring(x + calc_ox, y + calc_oy, w, h);
}

static void paint_display(void)
{
    char disp[24];
    uint32_t n = 0, off = 0, tw, x;

    app_fill(&app, CALC_PAD + calc_ox, CALC_PAD + calc_oy, CALC_GRID_W, CALC_DISPLAY_H, WIN98_CLIENT_BG);
    app_bevel(&app, CALC_PAD + calc_ox, CALC_PAD + calc_oy, CALC_GRID_W, CALC_DISPLAY_H, 0);

    calc_display(&calc_state, disp, (uint32_t)sizeof(disp));
    while (disp[n] != '\0') /* bound: 24 */
        n++;
    tw = app_text_w(disp);
    /* Right-aligned like the original. A value that cannot fit drops its
     * leading characters instead of painting over the border. */
    while (off < n && tw > CALC_GRID_W - 8u) /* bound: 24 */
    {
        off++;
        tw = app_text_w(disp + off);
    }
    x = CALC_PAD + calc_ox + CALC_GRID_W - 4u - tw;
    app_text(&app, x, CALC_PAD + calc_oy + 6u, disp + off, CALC_GRID_W, WIN98_TEXT);
}

static void paint_all(void)
{
    int i;
    app_fill(&app, 0, 0, app.cw, app.ch, CALC_FACE);
    for (i = 0; i < focus_count; i++) /* bound: CALC_ROWS*CALC_COLS */
        paint_key(i);
    app_sync(&app);
}

/* A key changed the model: repaint the field (buttons never change state),
 * then flush the batch so the new value is on screen. */
static void apply_key(int key)
{
    if (key == CALC_K_NONE)
        return;
    calc_key(&calc_state, key);
    paint_display();
    app_sync(&app);
}

static void set_focus(int index)
{
    int old = focus;
    if (focus_count <= 0)
        return;
    focus = ((index % focus_count) + focus_count) % focus_count;
    if (old >= 0 && old != focus)
        paint_key(old);
    paint_key(focus);
    app_sync(&app);
}

#endif /* CALC_PAINT_H */
