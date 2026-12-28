/*
 * mines_state.h - app, game, face button and letterbox offset state.
 *
 * Verbatim split from mines/main.c; included only by main.c in
 * the mines single-TU build. Not standalone: shares app, game and
 * letterbox state defined in earlier unity headers.
 */
#ifndef MINES_STATE_H
#define MINES_STATE_H

static app_t app;
static ms_t game;
static uint8_t face_down; /* smiley currently held down */

/* Letterbox offset: the board is a fixed 152x184, so a resized (or
 * maximized) window centres it on the face-grey surround. Zero whenever
 * the client is no larger than the natural one, so a shrink clips the
 * top-left exactly as it always did. */
static uint32_t ms_ox, ms_oy;

static void ms_recenter(void)
{
    ms_ox = app.cw > MS_CLIENT_W ? (app.cw - MS_CLIENT_W) / 2u : 0u;
    ms_oy = app.ch > MS_CLIENT_H ? (app.ch - MS_CLIENT_H) / 2u : 0u;
}

#endif /* MINES_STATE_H */
