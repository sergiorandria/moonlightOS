/*
 * sock_state.h - socket/TCB tables, bound-entry helpers and waiter storage.
 *
 * Verbatim split from sock.c; included only by sock.c (and host tests
 * that include sock.c directly). Not standalone: shares socket/TCB
 * tables and helpers defined in earlier unity headers.
 */
#ifndef SOCK_STATE_H
#define SOCK_STATE_H

/* 1-slot fair-share: each open socket owns one slot carved from the
 * 4-slot datagram queue, so the 5th concurrent open fails. */
#define NET_SOCK_FAIR_MAX 4

static net_sock_t net_socks[NET_SOCK_MAX];

/* Per-socket TCB table (design Sec 1, RFC 793 one state machine per
 * connection; lwIP multi-PCB shape): each of the NET_TCP_MAX entries
 * binds to its socket id (-1 when free). At most 4 TCP sockets open
 * concurrently under the fair-share bound above, so the array never
 * overflows -- no LRU, no steal. S_CLOSE frees only its entry; RST
 * aborts only its entry. Port uniqueness stays table-wide across kinds
 * (checked in net_sock_open). The boot SYN proof (v2_main net_boot_tcp)
 * and the S_OPEN/S_SEND RPC legs drive a per-entry bind (same MSS 536
 * via tcp.h, same rdtime ISS source at the caller). */
static struct net_tcp_conn net_tcbs[NET_TCP_MAX];
static int net_tcb_sock[NET_TCP_MAX] = {-1, -1, -1, -1}; /* bound socket id, -1 when free */

/* Per-entry TX slots (Task 2, design Sec 2, RFC 793 one state machine
 * per connection: the shared slot let a second entry's send clobber the
 * first entry's parked frame, so resends emitted the wrong bytes).
 * Each entry parks its last emitted segment (the SYN leg writes the
 * caller's buffer, never a slot) in its own 1514B slot (payload <= 536,
 * same wire bound as before). The wire TX path copies an entry's frame
 * out via net_sock_tcp_tx_for; net_sock_tcp_tx keeps the legacy shape
 * (first bound entry's frame) for single-entry callers. */
static uint8_t net_tcp_tx[NET_TCP_MAX][1514];
static unsigned long net_tcp_tx_len[NET_TCP_MAX];

/* Bounded retransmit cap (design Sec 2, RFC 793 section 3.7): expiries 1-4
 * resend the parked frame verbatim, the 5th RST-aborts. The spacing lives
 * with the caller (v2_main passes NET_IRQ_TIMEOUT_TICKS, ~2s DTB-scaled); the
 * poll below only counts expiries against this cap. */
#define NET_TCP_RETRY_MAX 5u

/* Slot holding socket id, or -1 when unbound. */
static int tcb_slot_for(int id)
{
    int i;
    for (i = 0; i < NET_TCP_MAX; i++) /* bound: 4 */
    {
        if (net_tcb_sock[i] == id)
            return i;
    }
    return -1;
}

/* Table slot for a bound TCB pointer, or -1 (defensive: net_sock_tcp
 * only returns in-table entries, so this never fires on the seam). */
static int tcb_slot_of(const struct net_tcp_conn *c)
{
    if (!c || c < net_tcbs || c >= net_tcbs + NET_TCP_MAX)
        return -1;
    return (int)(c - net_tcbs);
}

/* Bound TCB for a socket, or 0 when the socket is unused, non-TCP, or
 * has no entry. Callers drive the RFC 793 handshake (net_tcp_syn /
 * net_tcp_input) or the sock wrappers on the returned TCB. */
struct net_tcp_conn *net_sock_tcp(int id)
{
    int slot;
    if (id < 0 || id >= NET_SOCK_MAX || !net_socks[id].used)
        return 0;
    if (net_socks[id].kind != NET_SOCK_TCP)
        return 0;
    slot = tcb_slot_for(id);
    if (slot < 0)
        return 0;
    return &net_tcbs[slot];
}

/* First bound socket id in table order, or -1 when no TCP entry is
 * live (no open TCP socket holds an entry). */
int net_sock_tcp_bound(void)
{
    int i;
    for (i = 0; i < NET_TCP_MAX; i++) /* bound: 4 */
    {
        int sid = net_tcb_sock[i];
        if (sid < 0 || sid >= NET_SOCK_MAX)
            continue;
        if (!net_socks[sid].used)
            continue;
        if (net_socks[sid].kind != NET_SOCK_TCP)
            continue;
        return sid;
    }
    return -1;
}

/* One waiter per socket slot, indexed by sock_id. Absolute deadline
 * (now+timeout); expiry uses wrap-safe unsigned compare. */
static struct net_waiter net_waiters[NET_SOCK_MAX];

void net_waiter_clear(int sock_id)
{
    if (sock_id < 0 || sock_id >= NET_SOCK_MAX)
        return;
    net_waiters[sock_id].armed = 0;
    net_waiters[sock_id].sock_id = 0;
    net_waiters[sock_id].owner = 0;
    net_waiters[sock_id].deadline = 0;
}

#endif /* SOCK_STATE_H */
