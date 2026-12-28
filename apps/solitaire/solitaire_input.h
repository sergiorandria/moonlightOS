/*
 * solitaire_input.h - new deal and board click handling.
 *
 * Verbatim split from solitaire/main.c; included only by main.c in
 * the solitaire single-TU build. Not standalone: shares app, game,
 * seed and letterbox state defined in earlier unity headers.
 */
#ifndef SOLITAIRE_INPUT_H
#define SOLITAIRE_INPUT_H

static void new_deal(void)
{
    seed += 0x9E3779B9u;
    sol_deal(&sol, seed | 1u);
    paint_board();
}

static void board_click(uint32_t x, uint32_t y)
{
    if (x < sol_ox || y < sol_oy)
        return;
    x -= sol_ox;
    y -= sol_oy;
    if (x >= SOL_NEW_X && x < SOL_NEW_X + SOL_NEW_W && y >= SOL_NEW_Y && y < SOL_NEW_Y + SOL_NEW_H)
    {
        new_deal();
        return;
    }
    if (sol_click(&sol, x, y))
    {
        sol.won = (uint8_t)sol_win(&sol);
        paint_board();
    }
}

#endif /* SOLITAIRE_INPUT_H */
