/*
 * v2_main_proto.h - protocol syscalls, socket RPC tags and frame-window constants.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the net
 * server's single-TU build. Not standalone: it relies on types,
 * constants and helpers defined above the include site in v2_main.c.
 */
#ifndef NET_V2_MAIN_PROTO_H
#define NET_V2_MAIN_PROTO_H

#define V2_PUTC 1
#define V2_SEND 3
#define V2_RECV 4
#define V2_INVOKE 7
#define V2_ASEND 8 /* fire-and-forget SEND: queue + return, never blocks (sys_asend) */

#define V2_YIELD 0
#define V2_PARK 2
#define V2_WAIT 6

#define V2_INV_GRANT 2
/* GRANT dst sentinel: the kernel picks the first free slot in the receiver's
 * table and returns it (mirrors kernel/kinternal.h). */
#define V2_GRANT_ANY 0xFFFFU
#define V2_INV_MAP 3
#define V2_INV_UNMAP 4
#define V2_INV_REVOKE 5
#define V2_INV_PT_FREE 19
#define V2_INV_PT_ALLOC 6
#define V2_INV_TIMEBASE 22 /* (): rdtime Hz (DTB-derived in kernel) */
/* V2_INV_DMA_SUBMIT (17) replaces the retired V2_INV_FRAME_PA (16): declared
 * with the R1.4 DMA-window constants below (no raw PA reaches this driver). */
#define T_FWD 6
#define T_DONE 7

/* Net socket RPC tags on ep 6 (spec Sec 2, above T_DONE):
 *   S_OPEN    [S_OPEN, kind, port, 0]  -> [S_OK, id, 0, 0] / [S_ERR, 0,0,0]
 *     (kind TCP binds one entry of the 4-entry per-socket TCB table, CLOSED until the SYN leg arms it;
 *     a second TCP open while the TCB is live answers S_ERR, never
 *     aliasing it)
 *   S_SEND    [S_SEND, sock, ip, port] -> [S_OK, 0,0,0] (routing phase only)
 *     then a literal [T_FWD, slot, len, h] payload announcement from the
 *     same sender ("announced like T_FWD": same MAP/verify discipline).
 *     The payload phase emits via net_stack_udp_send for UDP, or one
 *     in-order segment via the send seam for TCP when ESTABLISHED;
 *     a TCP payload on CLOSED/SYN_SENT answers S_ERR, never a frame.
 *   S_TRYRECV [S_TRYRECV, sock, 0, 0]  -> [S_DATA, len, slot, 0] (+ payload
 *     granted into the kernel-chosen slot, reported in word 2) / [S_EMPTY,
 *     0,0,0]. The
 *     dequeue is kind-aware: UDP sockets read the datagram carve, TCP
 *     sockets the stream queue demuxed by stack.c (cross-kind traffic
 *     stays invisible).
 *   S_RECV [S_RECV, sock, timeout_ticks, 0] -> immediate hit answers S_DATA
 *     at once (waiter never activates, either queue); a miss with timeout
 *     0 answers S_EMPTY (single no-wait check, never parks); a miss with
 *     timeout > 0 arms that socket's waiter and answers later -- S_DATA on
 *     arrival via fire-and-forget ASEND, S_TIMEOUT [S_TIMEOUT, sock, 0, 0]
 *     on rdtime expiry (waiter cleared exactly once, no double reply).
 *   S_CLOSE   [S_CLOSE, sock, 0, 0]    -> [S_OK, sock, 0, 0] / [S_ERR, 0,0,0]
 *     (also discards that socket's queued stream bytes, same drop-if).
 *   S_ABORT   [S_ABORT, sock, 0, 0]    -> [S_OK, sock, 0, 0] / [S_ERR, 0,0,0]
 *     (abortive close: park one header-only RST|ACK for a live TCP entry,
 *     transmit it, then release the entry and drop its queues. A caller
 *     whose protocol is already complete at the application layer - the
 *     browser after the tunnel's authenticated empty terminator - does not
 *     need the FIN handshake, and skipping it means the graceful close's
 *     2MSL TIME_WAIT does not hold a port and one of the four TCB slots
 *     between fetches.)
 * QX gate: the kernel rendezvous already required sender QX cross-qube
 * (same gate as T_FWD; a denied take fails the u_recv itself). The server
 * additionally honors only these known tags with full takes (n >= 4).
 * Unknown tags, short takes, and unowned sockets are silent drops, never
 * replies: a noise sender is owed nothing, and every u_send here blocks
 * until the peer RECVs, so replying to noise could wedge the server.
 * Every honored request gets exactly one reply; the requester is always
 * RECV-waiting per the client protocol. */
#define S_OPEN 8
#define S_SEND 9
#define S_TRYRECV 10
#define S_CLOSE 11
#define S_OK 12
#define S_DATA 13
#define S_EMPTY 14
#define S_ERR 15
#define S_RECV 16
#define S_TIMEOUT 17

/* Read-only link/address report (no frames, no state change):
 *   S_STATUS [S_STATUS, 0, 0, 0] -> [S_OK|S_ERR, ip, gw, dns]
 * A user-facing `net` applet renders these; S_ERR means the address state
 * is not initialised. Nothing is granted, so any same-qube client may ask. */
#define S_STATUS 18

/* One ICMP echo round-trip, executed by the NIC owner (the shell has no
 * device access, so it cannot build the frame itself):
 *   S_PING [S_PING, ip, seq, 0] -> [S_OK, rtt_ms, 0, 0] / [S_ERR, code, 0, 0]
 * The server picks the next hop from its ARP table (a peer with no entry of
 * its own is routed via the gateway), transmits one echo request, and pumps
 * its own RX ring for the reply with
 * the same ~2 s rdtime deadline as the boot probes. It never parks and
 * never drops the request silently: exactly one reply per honored call. */
#define S_PING 19

/* Client-driven active open (a real connect, so a client can use the socket):
 *   S_CONNECT [S_CONNECT, sock, ip, port] -> [S_OK, 0,0,0] / [S_ERR, code, 0,0]
 * The server resolves the next hop, emits the SYN through the socket's bind and
 * pumps its own RX ring until the SYN-ACK completes the handshake (~2 s
 * deadline), so S_OK means ESTABLISHED and S_SEND can follow immediately.
 * codes: 1 no next hop, 2 build/TX failure, 3 timeout, 4 refused (RST). */
#define S_CONNECT 20

/* Abortive close (see the tag block above): release a socket now with one
 * RST|ACK when it has a live TCP connection, skipping the FIN handshake.
 * codes: none - S_OK means the entry is free, S_ERR means the id is not
 * this sender's socket. */
#define S_ABORT 21

#define FW_QUBE 4

/* Cap-table capacity, mirrored from kernel/caps.h: a payload announcement
 * names the slot its grant landed in, and that index is bounded by this. */
#define NET_CAP_SLOTS 64
/* Scratch vpn for MAP-of-granted-frame traffic. It must sit ABOVE both the
 * ELF image and the two DMA frames: this ELF's loadable image is ~16 pages
 * (text 40 KB + rodata/data/bss), TX lives at vpn 16 and RX at vpn 17, so 18
 * is the first free page. The old value (8) predated the stack/socket code
 * and would have mapped over .text. net_main re-checks the image bound at
 * run time (`NET: image overflow`) so image growth fails closed instead of
 * silently corrupting the scratch map. */
#define NET_SCRATCH_MAP_VPN 22

/* Frame-window base (kernel/ipc.h V2_U_FRAME_BASE): vpn N maps VA
 * base + N*4096. */
#define NET_U_FRAME_BASE 0x80800000UL
#define NET_SCRATCH_VA (NET_U_FRAME_BASE + (NET_SCRATCH_MAP_VPN * 4096UL))

/* Wire bound: max Ethernet frame, matches fw.h FW_PKT_MAX. */
#define NET_PKT_MAX 1514UL

#endif /* NET_V2_MAIN_PROTO_H */
