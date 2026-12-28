/* apps/charmap/main.c - Character Map as a standalone app ELF.
 *
 * The model is userspace/gui/charmap.h, the same host-tested grid, copy
 * string and hit tests the display server used when this was a hosted
 * window; this file is the client half. It owns the window through
 * lib/app.h and paints the 16x6 glyph grid with the fixed-cell run
 * helper, so a cell and its glyph share one origin.
 *
 * Copy is the point of the app, and it really copies: Copy (button or
 * Ctrl+C) puts the string on the server clipboard, and Ctrl+V pastes it
 * back into the field. From there it reaches the Editor or the console
 * prompt the same way, so the characters land where the user can use
 * them, not just in the app's own field.
 */
#include "../lib/app.h"

#include "gui/charmap.h"
#include "gui/input.h"

#include "charmap_state.h"

#include "charmap_paint.h"

#include "charmap_input.h"

#include "charmap_app.h"
