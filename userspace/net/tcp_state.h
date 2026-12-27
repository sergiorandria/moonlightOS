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
    uint32_t rcv_nxt;
    uint16_t lport;
    uint16_t rport;
    uint32_t rip;
    uint64_t retry_deadline; /* rdtime ticks; 0 = unarmed (TX pass arms it) */
    uint64_t timewait_ticks; /* TIME_WAIT linger in caller's ticks (0 = model default) */
    unsigned retry_count;    /* bounded retransmits used (cap owned by retry loop) */
};

#endif /* TCP_STATE_H */
