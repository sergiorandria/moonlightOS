/*
 * shell_http.h - `wget`: an HTTP/1.0 GET over the net service's TCP sockets
 *
 * This is the first *user* of the socket RPC (shell_net.h only borrows
 * S_STATUS/S_PING). A client compartment has no NIC and no frame window shared
 * with the driver, so a request/response runs over two grants:
 *
 *   open      S_OPEN [8, NET_SOCK_TCP, local_port, 0]  -> [S_OK, id]
 *   connect   S_CONNECT [20, id, ip, port]             -> [S_OK] (ESTABLISHED)
 *   send      PT_ALLOC a frame, MAP it, write the request, UNMAP, then
 *             GRANT(frame, 6, GRANT_ANY) and announce
 *             [T_FWD 6, slot, len, fnv1a]               -> [S_OK]
 *   recv      S_TRYRECV [10, id, 0, 0] -> [S_DATA, len, slot, 0] with the
 *             payload granted into the kernel-chosen slot: MAP slot, copy,
 *             UNMAP, PT_FREE
 *   release   S_ABORT [21, id, 0, 0]                    -> [S_OK]
 *
 * The release is abortive, not graceful. This client sends
 * `Connection: close`, so the peer's FIN is the end of the response and the
 * socket is in CLOSE_WAIT when the loop exits: an S_CLOSE there sends a FIN,
 * parks the TCB in LAST_ACK and keeps local port 49153 bound until the
 * peer's ACK retires it. The next `wget` binds the same port and hits the
 * duplicate-port check, so one fetch used to wedge every later one. An
 * abort releases the TCB and the port at once, and the RST costs nothing
 * because no payload follows a `Connection: close` response.
 *
 * Slot discipline is part of the protocol: the kernel picks the destination
 * slot (GRANT_ANY) and reports it, so neither side reserves a slot number its
 * own ELF page caps may already hold. Every grant we receive is released with
 * PT_FREE (owner-local) - never REVOKE, which is system-wide and would drop
 * the server's cap to the reply frame it keeps re-granting. The scratch vpn is
 * derived from the link-time image end (_v2_end) instead of a constant, so
 * image growth can never map a frame over live code (fail closed instead).
 *
 * Host builds (unit tests include shell_core.h without a kernel) take the
 * moonlight_invoke stub, which fails closed: `wget` reports the service as
 * unavailable rather than hanging.
 */

#ifndef SHELL_HTTP_H
#define SHELL_HTTP_H

#include "../../kernel/qube.h" /* qube_fnv1a: the payload hash net verifies */
#include "../lib/moonlight.h"
#include "shell_net.h" /* SH_NET_TID, SH_NET_EP, reply matching */

#include "shell_http_proto.h"
#include "shell_http_state.h"
#include "shell_http_rpc.h"
#include "shell_http_drain.h"
#include "shell_http_wget.h"

#endif /* SHELL_HTTP_H */
