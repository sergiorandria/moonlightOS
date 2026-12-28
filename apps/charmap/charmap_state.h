/*
 * charmap_state.h - app, charmap model and letterbox offset state.
 *
 * Verbatim split from charmap/main.c; included only by main.c in
 * the charmap single-TU build. Not standalone: shares app, charmap
 * model and letterbox state defined in earlier unity headers.
 */
#ifndef CHARMAP_STATE_H
#define CHARMAP_STATE_H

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

#endif /* CHARMAP_STATE_H */
