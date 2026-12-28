/*
 * mines_cell.h - cell and whole-board painting.
 *
 * Verbatim split from mines/main.c; included only by main.c in
 * the mines single-TU build. Not standalone: shares app, game and
 * letterbox state defined in earlier unity headers.
 */
#ifndef MINES_CELL_H
#define MINES_CELL_H

static void paint_cell(int x, int y)
{
    uint32_t px = ms_cell_x(x) + ms_ox, py = ms_cell_y(y) + ms_oy;
    char num[2];

    app_fill(&app, px, py, MS_CELL, MS_CELL, WIN98_FACE);
    if (game.open[y][x])
    {
        /* A cleared cell is flat with a 1px sunken grid line. */
        app_fill(&app, px, py, MS_CELL, 1u, WIN98_SHADOW);
        app_fill(&app, px, py, 1u, MS_CELL, WIN98_SHADOW);
        if (game.mine[y][x])
            draw_mine(px + 4u, py + 4u);
        else if (game.num[y][x] != 0)
        {
            num[0] = (char)('0' + game.num[y][x]);
            num[1] = '\0';
            app_text(&app, px + 4u, py, num, MS_CELL, digit_color(game.num[y][x]));
        }
        return;
    }
    app_bevel(&app, px, py, MS_CELL, MS_CELL, 1);
    if (game.flag[y][x])
    {
        draw_flag(px + 4u, py + 4u);
        /* A flag that was not a mine gets the red cross once the game is
         * lost; the same cross marks a flag on a mine, the way 98 does. */
        if (game.over && !game.won && !game.mine[y][x])
            draw_cross(px + 4u, py + 4u);
    }
    else if (game.over && !game.won && game.mine[y][x])
        draw_mine(px + 4u, py + 4u);
}

static void paint_all(void)
{
    int x, y;
    app_fill(&app, 0, 0, app.cw, app.ch, WIN98_FACE);
    /* Header: the mine counter, the cells-left field and the smiley. The
     * right field counts cells left to clear - an app has no clock it can
     * read, so a dead "000" timer would be a lie painted on screen. */
    led(MS_COUNTER_X, MS_COUNTER_Y, ms_mines_left(&game));
    led(MS_TIMER_X, MS_TIMER_Y, (int)(MS_W * MS_H - MS_MINES) - (int)game.opened);
    paint_face();
    for (y = 0; y < MS_H; y++)     /* bound: MS_H */
        for (x = 0; x < MS_W; x++) /* bound: MS_W */
            paint_cell(x, y);
    app_sync(&app);
}

#endif /* MINES_CELL_H */
