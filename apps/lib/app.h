/* apps/lib/app.h - the client side of the display-server window ABI.
 *
 * An app is a standalone ELF spawned into an app compartment (tid 11..19).
 * It owns a window by asking the display server for one, paints its client
 * area through the RPC tags in gui/display.h, and receives input as events on
 * its own endpoint. All of the window management - caption, frame, close and
 * minimize buttons, z-order, taskbar - stays in the server, so an app is a
 * client area plus a model.
 *
 * Painting is batched. Paint calls go out with ASEND (never block) and the
 * GUI_RPC_SILENT flag, so the server applies them without a reply and holds
 * the composite; app_sync() sends the blocking COMPOSE that ends the batch.
 * IPC preserves per-sender order, so the COMPOSE is the barrier: when its
 * reply arrives every earlier paint is already in the surface.
 *
 * Header-only and stdint-only: the app build has no libc. The font and the
 * advance table are the server's own (gui/font_ui.h, gui/text.h), so a client
 * positions runs exactly where the server inks them.
 */
#ifndef APP_H
#define APP_H

#include <stdint.h>

#include "gui/chrome.h"
#include "gui/display.h"
#include "gui/font_ui.h"
#include "gui/menu.h"
#include "gui/text.h"
#include "services/ipc_protocol.h"
#include "services/v2_uabi.h"

/* The display server's endpoint (kernel/services.h T_GUI, initrd 10). */
#define APP_GUI_TID 10u
/* A repaint is split into batches of this many silent calls, which keeps the
 * server's 32-slot endpoint queue from overflowing while it drains. */
#define APP_BATCH 8u
/* Events buffered while a call waits for its reply. Input is advisory: a
 * full queue drops the newest event rather than blocking the app. */
#define APP_EVQ 16u
/* Windows one compartment can own. One is the common case (a single window
 * app); the Files app is the reason for two - File System and Trash are one
 * model, so they are one compartment, not two that would need a service to
 * share the delete bits. */
#define APP_WINS 2u

typedef struct
{
    uint64_t w[4];
} app_event_t;

/* One window: the id the server allocated and the client size it paints. */
typedef struct
{
    uint32_t id; /* APP_NO_WIN when the server closed it */
    uint32_t cw, ch;
} app_win_t;

typedef struct
{
    unsigned long tid; /* own tid, from V2_INV_SELF: the RECV endpoint */
    uint32_t win;      /* window the paint calls address, or APP_NO_WIN */
    uint32_t cw, ch;   /* client size of that window */
    uint8_t closed;    /* the server closed a window of this app */
    uint8_t npen;      /* silent calls since the last barrier */
    uint8_t nwin;      /* windows registered (ids stay in their slot) */
    uint8_t head;      /* event ring */
    uint8_t qn;
    app_win_t wins[APP_WINS];
    app_event_t q[APP_EVQ];
} app_t;

#define APP_NO_WIN 0xFFFFFFFFu
#define APP_ERR (-1L)

/* The IPC transport, named once so a host test can drive the batching state
 * machine against a fake server (tests/test_app_batch.c). The target build
 * uses the real ecalls; only the host test defines these. */
#ifndef APP_SEND
#define APP_SEND u_send
#endif
#ifndef APP_ASEND
#define APP_ASEND u_asend
#endif
#ifndef APP_RECV
#define APP_RECV u_recv
#endif
#ifndef APP_SELF
#define APP_SELF u_self
#endif


#include "app_plumb.h"

#include "app_window.h"

#include "app_menu.h"

#include "app_msgbox.h"

#include "app_clip.h"

#include "app_file.h"

#include "app_paint.h"

#include "app_pixel.h"

#include "app_console.h"

#include "app_input.h"

#endif /* APP_H */
