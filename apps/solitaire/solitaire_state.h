/*
 * solitaire_state.h - app, game, seed, New Deal geometry and letterbox state.
 *
 * Verbatim split from solitaire/main.c; included only by main.c in
 * the solitaire single-TU build. Not standalone: shares app, game,
 * seed and letterbox state defined in earlier unity headers.
 */
#ifndef SOLITAIRE_STATE_H
#define SOLITAIRE_STATE_H

static app_t app;
static sol_t sol;
static uint32_t seed = 0x51ED5EEDu;

/* New Deal button, in the free felt between the waste and the foundations. */
#define SOL_NEW_X 120u
#define SOL_NEW_Y 3u
#define SOL_NEW_W 64u
#define SOL_NEW_H 20u

/* Letterbox offset: the layout is a fixed 400x300, so a resized (or
 * maximized) window centres the felt table on the surround. Zero whenever
 * the client is no larger than the natural one, so a shrink clips the
 * top-left exactly as it always did. Every fill goes through fill(), so
 * the offset lives in one place. */
static uint32_t sol_ox, sol_oy;

static void sol_recenter(void)
{
    sol_ox = app.cw > SOL_CLIENT_W ? (app.cw - SOL_CLIENT_W) / 2u : 0u;
    sol_oy = app.ch > SOL_CLIENT_H ? (app.ch - SOL_CLIENT_H) / 2u : 0u;
}

#endif /* SOLITAIRE_STATE_H */
