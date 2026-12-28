/* apps/paint/main.c - MS Paint as a standalone app ELF.
 *
 * The model is userspace/gui/paint.h, the same host-tested tool/palette
 * state machine the display server used when this was a hosted window; this
 * file is the client half. It owns the window, paints the tool column, the
 * palette band and the canvas with the client pixel primitives, and reads
 * presses, motion and releases from its own endpoint.
 *
 * WHERE THE PIXELS LIVE. The canvas is still the window's own client
 * surface, and this app is the only writer: it streams 1x1 and span fills
 * through the paint ABI as the pointer moves. That means no second
 * framebuffer in app memory and no undo buffer - a 368x272 backup would be
 * 400 KB, which is why the shape tools commit on release instead of
 * rubber-banding over a copy.
 *
 * The freehand stroke is a Bresenham segment between the last point and the
 * new one, so a fast pointer still paints a continuous line rather than a
 * trail of dots. The eraser plots the canvas background, which is the same
 * thing the hosted panel did.
 */
#include "../lib/app.h"

#include "gui/chrome.h"
#include "gui/input.h"
#include "gui/paint.h"
#include "paint_state.h"
#include "paint_draw.h"
#include "paint_paint.h"
#include "paint_input.h"
#include "paint_menu.h"
#include "paint_app.h"
