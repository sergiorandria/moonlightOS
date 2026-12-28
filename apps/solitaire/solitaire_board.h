/*
 * solitaire_board.h - move counter and whole-board painting.
 *
 * Verbatim split from solitaire/main.c; included only by main.c in
 * the solitaire single-TU build. Not standalone: shares app, game,
 * seed and letterbox state defined in earlier unity headers.
 */
#ifndef SOLITAIRE_BOARD_H
#define SOLITAIRE_BOARD_H

/* "0 moves", "1 move", "2 moves": the counter sits on the felt, so the
 * singular reads as English instead of as a debug string. */
static void paint_moves(void)
{
    char buf[16];
    uint32_t n = ui_num_str(sol.moved, buf);
    const char *noun = (sol.moved == 1u) ? " move" : " moves";
    uint32_t i = 0;
    while (noun[i] != '\0' && n + 1u < (uint32_t)sizeof(buf)) /* bound: 6 */
        buf[n++] = noun[i++];
    buf[n] = '\0';
    app_text(&app, SOL_NEW_X + SOL_NEW_W + 8u + sol_ox, SOL_NEW_Y + 2u + sol_oy, buf, 64u, WIN98_CLIENT_BG);
}

static void paint_board(void)
{
    int i, j;
    app_fill(&app, 0, 0, app.cw, app.ch, SOL_FELT);

    if (sol.stock.n > 0u)
        card_paint(SOL_STOCK_X, SOL_TOP_Y, &sol.stock.c[sol.stock.n - 1u], 0, 0);
    else
        slot(SOL_STOCK_X, SOL_TOP_Y);

    if (sol.waste.n > 0u)
        card_paint(SOL_WASTE_X, SOL_TOP_Y, &sol.waste.c[sol.waste.n - 1u], 1, sol.sel_pile == SOL_SEL_WASTE);
    else
        slot(SOL_WASTE_X, SOL_TOP_Y);

    for (i = 0; i < (int)SOL_FOUND_N; i++) /* bound: SOL_FOUND_N */
    {
        uint32_t fx = sol_found_x(i);
        if (sol.found[i].n > 0u)
            card_paint(fx, SOL_FOUND_Y, &sol.found[i].c[sol.found[i].n - 1u], 1, 0);
        else
            slot(fx, SOL_FOUND_Y);
    }

    for (i = 0; i < (int)SOL_TAB_N; i++) /* bound: SOL_TAB_N */
    {
        const sol_pile_t *p = &sol.tab[i];
        uint32_t cx = sol_tab_x(i);
        if (p->n == 0u)
        {
            slot(cx, SOL_TAB_Y);
            continue;
        }
        for (j = 0; j < (int)p->n; j++) /* bound: SOL_MAX */
        {
            uint32_t cy = sol_tab_y(i, j, p->n);
            int sel = sol.sel_pile == i && sol.sel_idx == j;
            /* Every card but the last is painted only down to the next
             * card's top edge, so a long column never draws a full card
             * over the one below it. */
            if (j + 1 < (int)p->n)
            {
                uint32_t next = sol_tab_y(i, j + 1, p->n);
                uint32_t strip = next > cy ? next - cy : 1u;
                if (strip > SOL_CARD_H)
                    strip = SOL_CARD_H;
                if (!p->up[j])
                {
                    fill(cx, cy, SOL_CARD_W, strip, SOL_CARD_BACK);
                    fill(cx, cy, 1u, strip, WIN98_HI);
                    fill(cx + SOL_CARD_W - 1u, cy, 1u, strip, WIN98_HI);
                }
                else
                {
                    card_paint(cx, cy, &p->c[j], 1, sel);
                    fill(cx + 1u, cy + strip, SOL_CARD_W - 2u, SOL_CARD_H - strip, SOL_FELT);
                }
            }
            else
                card_paint(cx, cy, &p->c[j], p->up[j], sel);
        }
    }

    app_button(&app, SOL_NEW_X + sol_ox, SOL_NEW_Y + sol_oy, SOL_NEW_W, SOL_NEW_H, "New Deal", 1);
    paint_moves();

    /* The 98 win: every foundation complete. */
    if (sol.won)
    {
        uint32_t bx = app.cw >= 120u ? app.cw / 2u - 60u : 0u;
        uint32_t by = app.ch >= 28u ? app.ch / 2u - 14u : 0u;
        fill(bx, by, 120u, 28u, WIN98_FACE);
        app_bevel(&app, bx, by, 120u, 28u, 1);
        app_text(&app, bx + (120u - app_text_w("YOU WIN!")) / 2u, by + 6u, "YOU WIN!", 120u, WIN98_TEXT);
    }
    app_sync(&app);
}

#endif /* SOLITAIRE_BOARD_H */
