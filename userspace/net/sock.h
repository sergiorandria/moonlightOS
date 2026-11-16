/* userspace/net/sock.h - Socket table (UDP + TCP TCBs), fail-closed.
 * The live net ELF owns the NIC and serves sockets over its S_* RPC; this
 * is plain table logic, never a kernel syscall. */
#ifndef NET_SOCK_H
#define NET_SOCK_H

#include <stdint.h>

#define NET_SOCK_MAX 8
#define NET_SOCK_NONE 0
#define NET_SOCK_UDP 1
#define NET_SOCK_TCP 2

/* Per-socket TCB table depth (design Sec 1, RFC 793 one state machine
 * per connection): at most 4 TCP sockets open concurrently under the
 * sock.c fair-share bound, so 4 entries never overflow. */
#define NET_TCP_MAX 4

typedef struct
{
    uint8_t kind;
    uint8_t used;
    uint16_t port;
    unsigned owner;
} net_sock_t;

struct net_waiter
{
    int armed;
    int sock_id;
    unsigned owner;
    uint64_t deadline;
};

int net_sock_open(unsigned kind, uint16_t port, unsigned owner);
int net_sock_close(int id);
/* net_sock_abort: park a header-only RST|ACK for this socket's live TCP
 * entry (read it back with net_sock_tcp_tx_for) so the caller can transmit
 * it before net_sock_close() frees the entry. Returns 0 when a frame is
 * parked, -1 when there is no live connection or no route for the RST.
 * See the seam comment in sock.c: this is the "authenticated end of stream,
 * skip the FIN handshake" close used by the browser tunnel. */
int net_sock_abort(int id);
int net_sock_demux(uint16_t dport);
int net_sock_owned(long id, unsigned long owner);
/* net_sock_send: unified TCP send seam. Returns the payload bytes accepted
 * into the parked TX frame, or -1 when the id is not a bound ESTABLISHED
 * TCP connection (state gate + one segment in flight). UDP callers use
 * net_stack_udp_send directly: no per-socket route is stored, so the UDP
 * leg stays intentionally fail-closed here. */
int net_sock_send(int id, const uint8_t *buf, unsigned long len);
int net_waiter_arm(int sock_id, unsigned owner, uint64_t now, uint64_t timeout);
int net_waiter_match(uint16_t dport, unsigned *owner_out);
int net_waiter_match_kind(uint16_t dport, unsigned kind, unsigned *owner_out);
int net_waiter_expire(uint64_t now, int *sock_out, unsigned *owner_out);
void net_waiter_clear(int sock_id);

#endif /* NET_SOCK_H */
