/* apps/charmap/main.c - Character Map as a standalone app ELF.
 *
 * The model is userspace/gui/charmap.h, the same host-tested grid, copy
 * string and hit tests the display server used when this was a hosted
 * window; this file is the client half. It owns the window through
 * lib/app.h and paints the 16x6 glyph grid with the fixed-cell run
 * helper, so a cell and its glyph share one origin.
 *
 * Copy is the point of the app, and it really copies: Copy (button or
 * Ctrl+C) puts the string on the server clipboard, and Ctrl+V pastes it
 * back into the field. From there it reaches the Editor or the console
 * prompt the same way, so the characters land where the user can use
 * them, not just in the app's own field.
 */
#include "../lib/app.h"

#include "gui/charmap.h"
#include "gui/input.h"

static app_t app;
static cm_t cm;

/* Letterbox offset: the grid and field are fixed-size, so a resized (or
 * maximized) window centres them on the face-grey surround. Zero whenever
 * the client is no larger than the natural one, so a shrink clips the
 * top-left exactly as it always did. */
static uint32_t cm_ox, cm_oy;

static void cm_recenter(void)
{
    cm_ox = app.cw > CM_CLIENT_W ? (app.cw - CM_CLIENT_W) / 2u : 0u;
    cm_oy = app.ch > CM_CLIENT_H ? (app.ch - CM_CLIENT_H) / 2u : 0u;
}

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

/* One press: a cell selects and appends, a button copies or clears. */
static void click(uint32_t x, uint32_t y)
{
    if (x < cm_ox || y < cm_oy)
        return;
    switch (cm_press(&cm, x - cm_ox, y - cm_oy))
    {
    case CM_ACT_COPY:
        /* Copy is a real clipboard set now (Ctrl+V pastes it back here, in
         * the Editor, or at the console prompt). */
        (void)app_clip_set(&app, cm.text);
        break;
    case CM_ACT_SELECT:
    case CM_ACT_CLEAR:
        paint_all();
        break;
    default:
        break;
    }
}

static void key_press(uint32_t code)
{
    switch (code)
    {
    case KEY_LEFT:
        cm_move(&cm, -1, 0);
        break;
    case KEY_RIGHT:
        cm_move(&cm, 1, 0);
        break;
    case KEY_UP:
        cm_move(&cm, 0, -1);
        break;
    case KEY_DOWN:
        cm_move(&cm, 0, 1);
        break;
    case KEY_ENTER:
    case KEY_SPACE:
        (void)cm_append(&cm, cm_char(cm.sel));
        break;
    case KEY_BACKSPACE:
        (void)cm_backspace(&cm);
        break;
    case KEY_DELETE:
        cm_clear(&cm);
        break;
    default:
        return;
    }
    paint_all();
}

int app_main(void)
{
    app_event_t ev;

    cm_init(&cm);
    if (app_open(&app, CM_CLIENT_W, CM_CLIENT_H, "Character Map") != 0)
        return 1;
    paint_all();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_SIZE:
            /* New client: recentre the fixed grid on the surround and
             * repaint the whole window. */
            cm_recenter();
            paint_all();
            break;
        case GUI_EV_MOUSE_DOWN:
            if (app_ev_button(&ev) == 1u)
                click(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_KEY:
            if (((uint32_t)ev.w[3] & 0xFFFFu) != 0u)
            {
                uint32_t code = (uint32_t)ev.w[2];
                if (((uint32_t)ev.w[3] >> 16) & KEY_MOD_CTRL)
                {
                    if (code == KEY_C)
                        (void)app_clip_set(&app, cm.text);
                    else if (code == KEY_V)
                    {
                        char buf[GUI_CLIP_MAX + 1];
                        int n = app_clip_get(&app, buf, (uint32_t)sizeof(buf));
                        int i;
                        for (i = 0; i < n; i++) /* bound: GUI_CLIP_MAX */
                            (void)cm_append(&cm, buf[i]);
                        if (n > 0)
                            paint_all();
                    }
                }
                else
                    key_press(code);
            }
            break;
        default:
            break;
        }
    }
    return 0;
}
