/*
 * charmap_input.h - mouse click and keyboard press handling.
 *
 * Verbatim split from charmap/main.c; included only by main.c in
 * the charmap single-TU build. Not standalone: shares app, charmap
 * model and letterbox state defined in earlier unity headers.
 */
#ifndef CHARMAP_INPUT_H
#define CHARMAP_INPUT_H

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

#endif /* CHARMAP_INPUT_H */
