/*
 * stack_state.h - UDP/TCP queue state, slot copies and parked ACK storage.
 *
 * Verbatim split from stack.c; included only by stack.c (and host tests
 * that include stack.c directly). Not standalone: shares queue state
 * and helpers defined in earlier unity headers.
 */
#ifndef STACK_STATE_H
#define STACK_STATE_H

#define NET_UDP_QDEPTH 4u
#define NET_UDP_MAX_PAYLOAD (ETH_FRAME_MAX - ETH_HDR_LEN - IP_MIN - UDP_HDR_LEN)

struct udp_slot
{
    uint32_t src_ip;
    uint16_t src_port;
    uint16_t dst_port;
    unsigned long len;
    uint8_t payload[ETH_FRAME_MAX - ETH_HDR_LEN - IP_MIN - UDP_HDR_LEN];
};

static int net_stack_up;
static struct udp_slot s_q[NET_UDP_QDEPTH];
static unsigned s_qhead;
static unsigned s_qcount;

/* ---- TCP RX demux (seam Task 3, spec Sec 4) ----
 * Single-TCB shape: a segment enters the stream queue only when it is
 * addressed to the bound socket (dport demux + TCB holder), the TCB is
 * ESTABLISHED, no control flag the seam owns is set (SYN/RST/FIN), and
 * the peer (sport/sip) matches the open. Anything else returns
 * NET_CLASS_TCP without queueing: silent drop, same as the UDP carve.
 * In-order PSH/ACK (seq == rcv_nxt, payload <= TCP_RX_SEG_MAX 1460)
 * enqueues, advances rcv_nxt, and parks a pure ACK (seq = snd_nxt,
 * ack = new rcv_nxt). A segment wider than one 536-byte slot is spooled
 * across consecutive slots in order (peers may ignore our advertised
 * MSS), so the queue stays a byte stream. OOO, duplicate, oversize, and
 * queue-full arrivals queue a piggyback FIN's payload (stack advances
 * past it; the seam completes the close), drop anything else's payload
 * but still park the duplicate ACK (current rcv_nxt), prompting the
 * peer's retransmit. No reassembly buffer: a dropped segment stalls
 * until the peer retransmits. snd_nxt advances on TX only (RFC 793: RX
 * advances rcv_nxt; the Task 2 send seam owns snd_nxt); pure ACKs (no
 * payload) are accepted with no queue change. */
#define NET_TCP_QDEPTH 16u
_Static_assert((unsigned long)NET_TCP_QDEPTH * TCP_MSS_DEFAULT >= TCP_RX_WINDOW,
               "advertised window must fit the receive queue");

struct tcp_slot
{
    uint32_t src_ip;
    uint16_t src_port;
    uint16_t dst_port;
    unsigned long len;
    uint8_t payload[TCP_MSS_DEFAULT];
};

static struct tcp_slot s_tq[NET_TCP_QDEPTH];
static unsigned s_tqhead;
static unsigned s_tqcount;

/* Parked pure ACK for the last ESTABLISHED data decision (in-order ACK
 * or duplicate ACK; v2_main transmits then clears, exactly once). The
 * builder mirrors the tcp.h pure-ACK bytes (IP id 0x12/0x34, TTL 64,
 * window TCP_RX_WINDOW). net_stack_rx has no frame out-param, so the frame parks
 * here like the net_sock_tcp_tx seam. */
/* Per-dport parked ACKs (back-to-back arrivals for different ports must
 * not clobber each other; Ref: RFC 793 duplicate-ACK duty). 4 slots
 * are enough for the concurrent sockets; same-dport parks overwrite. */
#define NET_TCP_ACK_SLOTS 4u
struct tcp_ack_slot
{
    uint16_t dport;
    unsigned long len;
    uint8_t frame[ETH_HDR_LEN + IP_MIN + TCP_HDR_MIN];
    int used;
};
static struct tcp_ack_slot s_tack[NET_TCP_ACK_SLOTS];

/* Byte-loop slot copy: struct assignment lowers to memcpy, which the
 * freestanding net ELF (-nostdlib) cannot link. Field-wise scalars plus
 * a payload byte loop (the established libc-free pattern). */
static void udp_slot_copy(struct udp_slot *d, const struct udp_slot *s)
{
    unsigned i;
    d->src_ip = s->src_ip;
    d->src_port = s->src_port;
    d->dst_port = s->dst_port;
    d->len = s->len;
    for (i = 0; i < (unsigned)sizeof(d->payload); i++) /* bound: 1472 */
        d->payload[i] = s->payload[i];
}


#endif /* STACK_STATE_H */
