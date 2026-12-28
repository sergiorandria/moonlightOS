/* apps/browser/main.c - the Browser as a standalone app ELF.
 *
 * The model is userspace/gui/browser.h (URL editing, history, the HTML
 * stripper's line table) and the transport is userspace/gui/browser_tunnel.h
 * (one TCP socket to tools/moon_proxy.py, AEAD-framed request/response). Both
 * are shared with the server-hosted fallback, so this file is only the
 * window: a 400x300 client with a command band, a 15-row text page and a
 * status strip.
 *
 * The fetch is a synchronous round trip - the app blocks until the proxy
 * answers or the receive budget expires - but here that is harmless: the
 * compartment is not the display server, so the desktop keeps painting and
 * routing input while a host fetch runs. The busy status is painted and
 * presented BEFORE the tunnel call, which is the difference between a
 * window that says what it is doing and one that looks hung.
 *
 * The host proxy is the TLS endpoint: the guest has no certificate store,
 * so it does not pretend to verify a site. See docs/ARCHITECTURE.md.
 */
#include "../lib/app.h"

#include "gui/browser.h"
#include "gui/browser_tunnel.h"
#include "gui/input.h"

#include "browser_state.h"
#include "browser_status.h"
#include "browser_paint.h"
#include "browser_nav.h"
#include "browser_input.h"
#include "browser_app.h"
