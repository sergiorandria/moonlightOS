/*
 * tcp_state.h - per-connection TCB state.
 *
 * Verbatim split from tcp.h; included only by that header. Not
 * standalone: shares protocol constants, parsers and the TCB model
 * defined in earlier unity headers.
 */
#ifndef TCP_STATE_H
#define TCP_STATE_H

struct net_tcp_conn
{
    int state;
    uint32_t iss;
    uint32_t irs;
    uint32_t snd_nxt;
    uint32_t snd_una; /* oldest unacknowledged seq (peer cumulative ACK edge) */
    uint32_t rcv_nxt;
    uint16_t snd_wnd;   /* peer advertised window (SYN-ACK/ACK field) */
    uint16_t peer_mss;  /* peer MSS option; TCP_MSS_DEFAULT until learned */
    uint16_t lport;
    uint16_t rport;
    uint32_t rip;
    uint64_t retry_deadline; /* rdtime ticks; 0 = unarmed (TX pass arms it) */
    uint64_t timewait_ticks; /* TIME_WAIT linger in caller's ticks (0 = model default) */
    unsigned retry_count;    /* bounded retransmits used (cap owned by retry loop) */
    uint64_t seg_sent;       /* rdtime the parked segment was last (re)sent; 0 = unarmed */
    uint64_t srtt;           /* EWMA smoothed RTT in rdtime ticks; 0 = no sample yet */
    uint64_t rttvar;         /* EWMA RTT variation in ticks (RFC 6298) */
    uint64_t rto;            /* SRTT+4*RTTVAR clamped, backed off per retry; 0 = caller spacing */
    unsigned dupacks;        /* consecutive duplicate ACKs for the parked segment */
};

/* Send segment cap: the peer's advertised MSS clamped to our 536-byte
 * slot geometry. peer_mss == 0 means no usable MSS was learned (a zero
 * MSS option is refused at the SYN-ACK leg), so sends fail closed. */
static inline unsigned tcp_eff_mss(const struct net_tcp_conn *c)
{
    if (!c || c->peer_mss == 0u)
        return 0u;
    return c->peer_mss < TCP_MSS_DEFAULT ? (unsigned)c->peer_mss : (unsigned)TCP_MSS_DEFAULT;
}

#endif /* TCP_STATE_H */
