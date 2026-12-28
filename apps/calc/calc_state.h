/*
 * calc_state.h - app, calculator, focus and letterbox offset state.
 *
 * Verbatim split from calc/main.c; included only by main.c in
 * the calc single-TU build. Not standalone: shares app, calculator,
 * focus and letterbox state defined in earlier unity headers.
 */
#ifndef CALC_STATE_H
#define CALC_STATE_H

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

#endif /* CALC_STATE_H */
