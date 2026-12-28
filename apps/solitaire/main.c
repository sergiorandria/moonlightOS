/* apps/solitaire/main.c - Klondike Solitaire as a standalone app ELF.
 *
 * The rules are userspace/gui/solitaire.h, the same host-tested model the
 * display server used when this was a hosted window; this file is the client
 * half. It owns the window, paints the felt, the card faces and the win
 * banner with the client primitives, and reads presses and keys from its own
 * endpoint. The card colours and the 7x8 suit marks are shared with the
 * server's fallback panel through the same header, so a card cannot look
 * like one thing in the app and another in the fallback.
 *
 * Two things the hosted panel did not have: a visible New Deal button (the
 * keyboard's N still works) and a move counter on the felt. Both are drawn
 * from the model's own fields, never from a second copy of the game.
 */
#include "../lib/app.h"

#include "gui/chrome.h"
#include "gui/input.h"
#include "gui/solitaire.h"

#include "solitaire_state.h"

#include "solitaire_draw.h"

#include "solitaire_board.h"

#include "solitaire_input.h"

#include "solitaire_app.h"
