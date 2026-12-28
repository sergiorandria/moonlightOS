/*
 * charmap_paint.h - glyph cells, copy field and whole-window painting.
 *
 * Verbatim split from charmap/main.c; included only by main.c in
 * the charmap single-TU build. Not standalone: shares app, charmap
 * model and letterbox state defined in earlier unity headers.
 */
#ifndef CHARMAP_PAINT_H
#define CHARMAP_PAINT_H

static void paint_cells(void)
{
    uint32_t i;
    for (i = 0; i < CM_N; i++) /* bound: CM_N */
    {
        uint32_t x, y, w, h;
        char ch = cm_char(i);
        int on = cm.sel == (uint8_t)i;
        cm_cell_rect(i, &x, &y, &w, &h);
        x += cm_ox;
        y += cm_oy;
        if (on)
        {
            app_fill(&app, x, y, w, h, WIN98_SELECT);
            app_text_grid(&app, x + 7u, y + 4u, &ch, 1u, WIN98_SELECT_FG);
        }
        else
        {
            app_fill(&app, x, y, w, h, WIN98_CLIENT_BG);
            app_fill(&app, x, y, w, 1u, WIN98_SHADOW);
            app_fill(&app, x, y, 1u, h, WIN98_SHADOW);
            app_text_grid(&app, x + 7u, y + 4u, &ch, 1u, WIN98_TEXT);
        }
    }
}

static void paint_field(void)
{
    app_text(&app, CM_FIELD_X + cm_ox, CM_LABEL_Y + cm_oy, "Characters to copy:", CM_CLIENT_W, WIN98_TEXT);
    app_fill(&app, CM_FIELD_X + cm_ox, CM_FIELD_Y + cm_oy, CM_FIELD_W, CM_FIELD_H, WIN98_CLIENT_BG);
    app_bevel(&app, CM_FIELD_X + cm_ox, CM_FIELD_Y + cm_oy, CM_FIELD_W, CM_FIELD_H, 0);
    if (cm.len > 0u)
        app_text(&app, CM_FIELD_X + 4u + cm_ox, CM_FIELD_Y + 3u + cm_oy, cm.text, CM_FIELD_W, WIN98_TEXT);
}

static void paint_all(void)
{
    app_fill(&app, 0, 0, app.cw, app.ch, WIN98_FACE);
    app_text(&app, 8u + cm_ox, CM_HEAD_Y + cm_oy, "Font: Moonlight UI 8x16", CM_CLIENT_W, WIN98_TEXT);
    paint_cells();
    paint_field();
    app_button(&app, CM_BTN_COPY_X + cm_ox, CM_BTN_Y + cm_oy, CM_BTN_W, CM_BTN_H, "Copy", 1);
    app_button(&app, CM_BTN_CLEAR_X + cm_ox, CM_BTN_Y + cm_oy, CM_BTN_W, CM_BTN_H, "Clear", 1);
    app_sync(&app);
}

#endif /* CHARMAP_PAINT_H */
