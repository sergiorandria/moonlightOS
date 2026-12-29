/*
 * tcp_defs.h - TCP constants and connection states.
 *
 * Verbatim split from tcp.h; included only by that header. Not
 * standalone: shares protocol constants, parsers and the TCB model
 * defined in earlier unity headers.
 */
#ifndef TCP_DEFS_H
#define TCP_DEFS_H

#define TCP_HDR_MIN 20u
#define TCP_FIN 0x01u
#define TCP_SYN 0x02u
#define TCP_RST 0x04u
#define TCP_PSH 0x08u
#define TCP_ACK 0x10u
#define TCP_OPT_EOL 0u
#define TCP_OPT_NOP 1u
#define TCP_OPT_MSS 2u
#define TCP_MSS_DEFAULT 536u
#define TCP_RX_SEG_MAX 1460u /* largest in-order RX payload spooled (1500B MTU) */
/* Advertised receive window, in bytes. The data queue is NET_TCP_QDEPTH
 * (16) MSS-sized slots, so 8 KiB fits without overstating it. EVERY ACK
 * advertises this value: the queue holds 16 segments now, and an ACK left
 * at the old 2048 capped a transfer after about 10 KB (a 24 KB page
 * stalled there). The queue is global across sockets, so this is a
 * per-connection bound the static assert ties to total queue bytes; the
 * advertised value does not shrink as the queue fills (overrun segments
 * drop with a duplicate ACK and are recovered by retransmit). */
#define TCP_RX_WINDOW 0x2000u
#define TCP_SYN_HDR_OPT 4u /* MSS kind+len+value */

#define NET_TCP_CLOSED 0
#define NET_TCP_SYN_SENT 1
#define NET_TCP_ESTABLISHED 2
#define NET_TCP_FIN_WAIT 3   /* active close: our FIN sent, peer ACK pending */
#define NET_TCP_CLOSE_WAIT 4 /* passive close: peer FIN seen+ACKed, our FIN pending */
#define NET_TCP_LAST_ACK 5   /* passive close: our FIN sent, peer ACK pending */
#define NET_TCP_TIME_WAIT 6  /* linger (RFC 793 section 3.5): both closes park here for 2MSL */
/* 2MSL linger in the caller's rdtime tick domain: 60 s at 10 MHz.
 * The model is timebase-agnostic (host tests drive it with synthetic
 * ticks); production overrides per-connection via timewait_ticks
 * (60 * hz, set by the net service at SYN). Entry stamps now + this
 * (or the override); RST skips it. */
#define NET_TCP_TIME_WAIT_TICKS 600000000UL
#define NET_TCP_TIME_WAIT_SEC 60UL

#endif /* TCP_DEFS_H */
