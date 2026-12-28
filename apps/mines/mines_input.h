/*
 * mines_input.h - letterboxed mouse press and release handling.
 *
 * Verbatim split from mines/main.c; included only by main.c in
 * the mines single-TU build. Not standalone: shares app, game and
 * letterbox state defined in earlier unity headers.
 */
#ifndef MINES_INPUT_H
#define MINES_INPUT_H

static void mouse_down(uint32_t lx, uint32_t ly, uint32_t button)
{
    if (lx < ms_ox || ly < ms_oy)
        return;
    lx -= ms_ox;
    ly -= ms_oy;
    if (button == 2u)
    {
        int cell = ms_cell_at(lx, ly);
        if (cell >= 0 && !face_down)
        {
            ms_flag(&game, cell % MS_W, cell / MS_W);
            paint_cell(cell % MS_W, cell / MS_W);
            app_sync(&app);
        }
        return;
    }
    if (button != 1u)
        return;
    if (ms_face_hit(lx, ly))
    {
        face_down = 1;
        paint_face();
        app_sync(&app);
        return;
    }
    {
        int cell = ms_cell_at(lx, ly);
        if (cell < 0)
            return;
        ms_open(&game, cell % MS_W, cell / MS_W);
        paint_all();
    }
}

static void mouse_up(uint32_t lx, uint32_t ly, uint32_t button)
{
    if (button != 1u || !face_down)
        return;
    face_down = 0;
    if (lx >= ms_ox && ly >= ms_oy && ms_face_hit(lx - ms_ox, ly - ms_oy))
    {
        ms_reset(&game);
        paint_all();
        return;
    }
    paint_face();
    app_sync(&app);
}

#endif /* MINES_INPUT_H */
