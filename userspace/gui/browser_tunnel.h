/* userspace/gui/browser_tunnel.h - the Browser's transport to the host proxy.
 *
 * The guest has no TLS stack and no certificate store, so it does not pretend
 * to speak HTTPS. The Browser opens one TCP connection to tools/moon_proxy.py
 * (QEMU slirp: guest 10.0.2.2:8088 -> host 127.0.0.1:8088) and every request
 * and response travels in a ChaCha20-Poly1305 frame. The host does the fetch.
 *
 * This header is the one copy of that transport, used by both the standalone
 * Browser app and the server-hosted fallback panel. What differs between
 * them is only what happens to a message that arrives from someone other
 * than the net service while a fetch waits: the app queues it as input, the
 * server dispatches it as a client RPC. `br_net_t.foreign` is that seam.
 *
 * The state machine is unchanged from the server version that has been
 * boot-tested: open a socket on a port nobody just used, read the proxy's
 * 8-byte salt, seal the URL as nonce=salt||1 with AD "MLOS-REQ1", send it as
 * [u32 len][ct][tag], then read [u32 len][ct][tag] response frames until the
 * authenticated empty terminator (counter high bit set, AD "MLOS-RES1").
 * Each plaintext starts with a status byte (0 payload, 1 error text) and is
 * fed to br_feed() byte by byte, so no response-sized buffer is needed.
 *
 * The abortive close is deliberate: the empty terminator IS the end of the
 * stream at the application layer, so the FIN handshake buys nothing and its
 * 2MSL TIME_WAIT would hold the local port and one of the net service's four
 * TCB slots until the next fetch could no longer open a socket.
 *
 * Freestanding: stdint only, no libc, no malloc. All buffers are static.
 */
#ifndef BROWSER_TUNNEL_H
#define BROWSER_TUNNEL_H

#include <stdint.h>

#include "../../kernel/qube.h"
#include "../crypt/aead.h"
#include "browser.h"
#include "display.h"
#include "services/v2_uabi.h"

#include "browser_tunnel_defs.h"
#include "browser_tunnel_state.h"
#include "browser_tunnel_scratch.h"
#include "browser_tunnel_call.h"
#include "browser_tunnel_recv.h"
#include "browser_tunnel_send.h"
#include "browser_tunnel_codec.h"
#include "browser_tunnel_error.h"
#include "browser_tunnel_fetch.h"

#endif /* BROWSER_TUNNEL_H */
