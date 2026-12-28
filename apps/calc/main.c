/* apps/calc/main.c - the Calculator as a standalone app ELF.
 *
 * The model and geometry are userspace/gui/calc.h, the same header the
 * display server used when the Calculator was a hosted window; this file is
 * only the client half: it owns a window through lib/app.h and paints its
 * client area with RPC calls. Nothing here touches the framebuffer or the
 * compositor, and nothing in the server knows what a calculator is.
 *
 * Painting is split into a display field and a button grid. A key press only
 * changes the display, so it repaints that field and not the 24 buttons;
 * the full paint runs once when the window opens. Both go through the app
 * library's silent-paint batch, so the server composites once per repaint.
 */
#include "../lib/app.h"

#include "gui/calc.h"
#include "gui/input.h"
#include "services/ipc_protocol.h"

#include "calc_state.h"

#include "calc_cells.h"

#include "calc_paint.h"

#include "calc_input.h"

#include "calc_app.h"
