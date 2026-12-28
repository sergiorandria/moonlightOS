/* apps/files/main.c - File System and Trash as one standalone app ELF.
 *
 * These two windows were always one model: deleting an entry in File System
 * is what makes it appear in Trash, and restoring or emptying Trash is what
 * makes it leave. Splitting them into two compartments would therefore need
 * a files service just to share the delete bits, so they are one app that
 * owns two windows - the reason the client library has APP_WINS 2.
 *
 * The desktop asks for a window with GUI_EV_OPEN and a role: on the first
 * request it spawns this app and sends the role, afterwards it just sends
 * the role again, and the app raises the window it already has. Whichever
 * window the user closes, the app keeps running for the other one and exits
 * when the last one goes.
 *
 * The model, the geometry and the row text/art are userspace/gui/explorer.h,
 * the same host-tested header the display server used when these were hosted
 * windows. Painting is the client ABI: every rectangle is a WM_PAINT and a
 * batch ends with COMPOSE. Icons are the desktop's own 16x16 art, drawn as
 * runs of one colour per row, so a row costs a few dozen fills instead of
 * one call per pixel.
 */
#include "../lib/app.h"

#include "gui/chrome.h"
#include "gui/explorer.h"
#include "gui/icons.h"
#include "gui/input.h"
#include "gui/text.h"
#include "files_state.h"
#include "files_icons.h"
#include "files_paint.h"
#include "files_role.h"
#include "files_input.h"
#include "files_app.h"
