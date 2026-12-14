/* apps/calc/main.c - the Calculator as a standalone app ELF.
 *
 * The model and geometry are userspace/gui/calc.h, the same header the
 * display server used when the Calculator was a hosted window; this file is
 * only the client half: it owns a window through lib/app.h and paints its
 * client area with RPC calls. Nothing here touches the framebuffer or the
 * compositor, and nothing in the server knows what a calculator is.
 *
 * Painting is split into a display field and a button grid. A key press only
 * changes the display, so it repaints that field and not the 24 buttons;
 * the full paint runs once when the window opens. Both go through the app
 * library's silent-paint batch, so the server composites once per repaint.
 */
#include "../lib/app.h"

#include "gui/calc.h"
#include "gui/input.h"
#include "services/ipc_protocol.h"

static app_t app;
static calc_t calc_state;

/* Keyboard focus over the button grid, in paint order (-1 = none). Tab walks
 * it and Space presses it, the dialog keyboard model the 98 calculator
 * exposes; Enter stays "=" because arithmetic from the keypad is the
 * primary use. */
static int focus = -1;
static int focus_count;

/* Letterbox offset: the pad and grid are fixed-size, so a resized (or
 * maximized) window centres them on the face-grey surround. Zero whenever
 * the client is no larger than the natural one, so a shrink clips the
 * top-left exactly as it always did. */
static uint32_t calc_ox, calc_oy;

static void calc_recenter(void)
{
    calc_ox = app.cw > CALC_CLIENT_W ? (app.cw - CALC_CLIENT_W) / 2u : 0u;
    calc_oy = app.ch > CALC_CLIENT_H ? (app.ch - CALC_CLIENT_H) / 2u : 0u;
}

#define CALC_FACE WIN98_FACE

/* Enumerate the grid exactly as calc.h defines it: the wide zero and the
 * tall equals are one cell each, and their second halves are not cells. */
static int cell_at(int index, int *key, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h)
{
    int row, col, ci = 0;
    for (row = 0; row < CALC_ROWS; row++) /* bound: CALC_ROWS */
    {
        for (col = 0; col < CALC_COLS; col++) /* bound: CALC_COLS */
        {
            int k = calc_cell_key(row, col);
            if (k == CALC_K_NONE)
                continue;
            if (ci == index)
            {
                calc_key_rect(row, col, x, y, w, h);
                *key = k;
                return 1;
            }
            ci++;
        }
    }
    return 0;
}

static int cell_index_of(int key)
{
    int row, col, ci = 0;
    for (row = 0; row < CALC_ROWS; row++) /* bound: CALC_ROWS */
    {
        for (col = 0; col < CALC_COLS; col++) /* bound: CALC_COLS */
        {
            int k = calc_cell_key(row, col);
            if (k == CALC_K_NONE)
                continue;
            if (k == key)
                return ci;
            ci++;
        }
    }
    return -1;
}

/* The 98 focus cue: a one-pixel inner frame, inset past the bevel. */
static void focus_ring(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    if (w < 8u || h < 8u)
        return;
    app_fill(&app, x + 3u, y + 3u, w - 6u, 1u, WIN98_DARK);
    app_fill(&app, x + 3u, y + h - 4u, w - 6u, 1u, WIN98_DARK);
    app_fill(&app, x + 3u, y + 3u, 1u, h - 6u, WIN98_DARK);
    app_fill(&app, x + w - 4u, y + 3u, 1u, h - 6u, WIN98_DARK);
}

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

static void key_event(uint32_t code, uint32_t value, uint32_t mods_raw)
{
    kbd_modifiers_t mods = {0};
    char ch;

    if (value != 1u) /* act on presses; releases would double every key */
        return;
    mods.shift = (mods_raw & KEY_MOD_SHIFT) != 0u;
    mods.ctrl = (mods_raw & KEY_MOD_CTRL) != 0u;
    mods.alt = (mods_raw & KEY_MOD_ALT) != 0u;

    if (code == KEY_TAB)
    {
        set_focus(focus < 0 ? 0 : focus + (mods.shift ? -1 : 1));
        return;
    }
    if (code == KEY_SPACE)
    {
        int key;
        uint32_t x, y, w, h;
        if (focus >= 0 && cell_at(focus, &key, &x, &y, &w, &h))
            apply_key(key);
        return;
    }

    ch = keycode_to_ascii((uint16_t)code, &mods);
    if (ch == 0)
        return;
    apply_key(calc_key_from_char(ch));
}

static void mouse_down(uint32_t lx, uint32_t ly)
{
    int key;
    if (lx < calc_ox || ly < calc_oy)
        return;
    key = calc_key_at(lx - calc_ox, ly - calc_oy);
    if (key == CALC_K_NONE)
        return;
    {
        int idx = cell_index_of(key);
        if (idx >= 0 && idx != focus)
            set_focus(idx);
    }
    apply_key(key);
}

int app_main(void)
{
    app_event_t ev;
    int i;

    calc_init(&calc_state);
    focus_count = 0;
    for (i = 0;; i++) /* bound: CALC_ROWS*CALC_COLS */
    {
        int key;
        uint32_t x, y, w, h;
        if (!cell_at(i, &key, &x, &y, &w, &h))
            break;
        focus_count++;
    }

    if (app_open(&app, CALC_CLIENT_W, CALC_CLIENT_H, "Calculator") != 0)
        return 1;

    app_fill(&app, 0, 0, app.cw, app.ch, CALC_FACE);
    paint_display();
    paint_all();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_SIZE:
            /* New client: recentre the fixed pad on the surround and
             * repaint display and grid. */
            calc_recenter();
            app_fill(&app, 0, 0, app.cw, app.ch, CALC_FACE);
            paint_display();
            paint_all();
            break;
        case GUI_EV_MOUSE_DOWN:
            if (app_ev_button(&ev) == 1u)
                mouse_down(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_KEY:
            key_event((uint32_t)ev.w[2], (uint32_t)ev.w[3] & 0xFFFFu, (uint32_t)ev.w[3] >> 16);
            break;
        default:
            break; /* motion/up/right-click do not change the calculator */
        }
    }
    return 0;
}
