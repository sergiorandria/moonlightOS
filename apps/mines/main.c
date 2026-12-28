/* apps/mines/main.c - Minesweeper as a standalone app ELF.
 *
 * The board model is userspace/gui/mines.h, the same portable header the
 * display server used when Minesweeper was a hosted window; this file is only
 * the client half. It owns a window through lib/app.h and paints its client
 * area with RPC calls - no framebuffer, no compositor, no server code.
 *
 * Two behaviours the hosted panel did not have:
 *   - the smiley is a real button: it reads pressed while the pointer holds
 *     it and only restarts the game when the release happens over it;
 *   - a lost game shows every mine and marks a flag that was wrong with a
 *     red cross, the way the original ends a board.
 *
 * Painting goes through the app library's silent-paint batch, so the server
 * composites once per repaint.
 */
#include "../lib/app.h"

#include "gui/input.h"
#include "gui/mines.h"

#include "mines_state.h"

#include "mines_led.h"

#include "mines_glyphs.h"

#include "mines_face.h"

#include "mines_cell.h"

#include "mines_input.h"

#include "mines_app.h"
