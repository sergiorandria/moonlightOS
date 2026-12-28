/* apps/editor/main.c - the Text Editor as a standalone app ELF.
 *
 * The document model is userspace/gui/editor.h, the same host-tested page
 * the display server used when the editor was a hosted window; this file is
 * the client half. It owns a window through lib/app.h and paints its client
 * area with RPC calls.
 *
 * SAVE is the one way out of the page, and it goes through the shell like
 * every other privileged action on this desktop: the document is serialised
 * to hex and typed at the prompt as `write [-a] -x <name> <bytes>`, where
 * <name> is the document's path (Save As repoints it through the server
 * file dialog). The console accepts key events from any service (that is
 * how the server typed for the hosted editor too), so the app needs no new
 * privilege - only the pacing in app_type(), which puts one character on
 * the console per slice. OPEN is the same path backwards: the server
 * types `cat -x <path>` and captures the hex off its own render stream
 * (gui/readback.h), so the page fills from the shell's file table.
 *
 * The page is a grid: the caret and the click hit test both use
 * ED_CELL_W/ED_CELL_H, so the glyphs are drawn one per fixed cell
 * (app_text_grid), never as a proportional run.
 */
#include "../lib/app.h"

#include "gui/editor.h"
#include "gui/input.h"
#include "editor_state.h"
#include "editor_paint.h"
#include "editor_io.h"
#include "editor_menu.h"
#include "editor_app.h"
