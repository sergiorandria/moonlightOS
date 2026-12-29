# TCP Implementation Design - MoonlightOS

## Overview

This document describes the TCP implementation for MoonlightOS Phase 2. The implementation follows the microkernel architecture with kernel mechanism (discovery, IRQ routing) and userspace policy (TCP protocol, state machine, retransmission).

## Scope

This is a **minimal TCP implementation** for Phase 2, focusing on:
- Basic TCP socket API (connect, listen, accept, close)
- Connection state machine
- Basic data transfer
- Simple retransmission
- Flow control (window management)

**Out of scope for Phase 2:**
- TCP options (window scaling, timestamps, SACK not negotiated; a
  well-formed MSS option on SYN-ACK is honored, unknown well-formed
  options are skipped, malformed options refuse the segment)
- Advanced congestion control (Reno, Cubic, BBR)
- TCP fast open
- TCP keepalive
- IPv6 (IPv4 only)
- IP fragmentation/reassembly and IP options processing (fragments are
  refused at the RX gate; IP options are skipped by IHL, never acted on)

## Architecture

### Kernel Side (Mechanism Only)
- No TCP-specific kernel code
- Uses existing network infrastructure (virtio-net driver, IRQ routing)
- Kernel provides: device discovery, MMIO mapping, IRQ routing

### Userspace Side (Policy)
- TCP protocol implementation in `userspace/net/sock.c` (socket API + TCP state machine)
- TCP header parsing and utilities in `userspace/net/tcp.h`
- Network stack (IP, ARP, UDP) in `userspace/net/stack.c`
- ARP cache in `userspace/net/arp_cache.c`
- Network service RPC in `userspace/net/v2_main.c`

## TCP State Machine

### States

```
CLOSED → LISTEN → SYN_RCVD → ESTABLISHED → FIN_WAIT_1 → FIN_WAIT_2 → TIME_WAIT → CLOSED
CLOSED → SYN_SENT → ESTABLISHED → FIN_WAIT_1 → FIN_WAIT_2 → TIME_WAIT → CLOSED
CLOSED → SYN_SENT → ESTABLISHED → CLOSE_WAIT → LAST_ACK → CLOSED
```

### State Descriptions

| State | Description |
|-------|-------------|
| CLOSED | No connection |
| LISTEN | Passive open, waiting for SYN |
| SYN_SENT | Active open, SYN sent, waiting for SYN-ACK |
| SYN_RCVD | SYN received, sent SYN-ACK, waiting for ACK |
| ESTABLISHED | Connection open, data transfer |
| FIN_WAIT_1 | Application closed, FIN sent, waiting for ACK |
| FIN_WAIT_2 | FIN ACKed, waiting for peer FIN |
| CLOSING | FIN sent, received peer FIN simultaneously |
| TIME_WAIT | Both sides closed, waiting for 2*MSL |
| CLOSE_WAIT | Received peer FIN, sent ACK, waiting for app close |
| LAST_ACK | App closed, FIN sent, waiting for final ACK |

### State Transitions

**Passive Open (Server):**
1. CLOSED → LISTEN: `tcp_sock_listen()`
2. LISTEN → SYN_RCVD: Receive SYN, send SYN-ACK
3. SYN_RCVD → ESTABLISHED: Receive ACK
4. ESTABLISHED → CLOSE_WAIT: Receive FIN, send ACK
5. CLOSE_WAIT → LAST_ACK: App closes, send FIN
6. LAST_ACK → CLOSED: Receive ACK

**Active Open (Client):**
1. CLOSED → SYN_SENT: `tcp_sock_connect()`, send SYN
2. SYN_SENT → ESTABLISHED: Receive SYN-ACK, send ACK
3. ESTABLISHED → FIN_WAIT_1: App closes, send FIN
4. FIN_WAIT_1 → FIN_WAIT_2: Receive ACK
5. FIN_WAIT_2 → TIME_WAIT: Receive FIN, send ACK
6. TIME_WAIT → CLOSED: 2*MSL timeout

## TCP Header Format

```
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|          Source Port          |       Destination Port        |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                        Sequence Number                        |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                    Acknowledgment Number                      |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|  Data |           |U|A|P|R|S|F|                               |
| Offset| Reserved  |R|C|S|S|Y|I|            Window             |
|       |           |G|K|H|T|N|N|                               |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|           Checksum            |         Urgent Pointer          |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                    Options                    |    Padding    |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```

### Header Fields

- **Source Port (16 bits)**: Source port number
- **Destination Port (16 bits)**: Destination port number
- **Sequence Number (32 bits)**: Sequence number of first data byte
- **Acknowledgment Number (32 bits)**: Next expected sequence number
- **Data Offset (4 bits)**: TCP header length in 32-bit words
- **Reserved (3 bits)**: Must be zero
- **Flags (9 bits)**:
  - URG: Urgent pointer field valid
  - ACK: Acknowledgment field valid
  - PSH: Push function
  - RST: Reset connection
  - SYN: Synchronize sequence numbers
  - FIN: No more data from sender
- **Window (16 bits)**: Receive window size
- **Checksum (16 bits)**: Checksum (pseudo-header + header + data)
- **Urgent Pointer (16 bits)**: Urgent data pointer (if URG set)
- **Options (variable)**: TCP options (not used in Phase 2)

## TCP Socket API

### Socket Types

```c
#define NET_SOCK_TYPE_UDP  0u
#define NET_SOCK_TYPE_TCP  1u
```

### Socket State

```c
typedef struct {
    uint8_t type;          /* NET_SOCK_TYPE_TCP or NET_SOCK_TYPE_UDP */
    uint8_t state;         /* TCP state (CLOSED, LISTEN, etc.) */
    uint16_t local_port;   /* Local port */
    uint16_t remote_port;  /* Remote port (0 if not connected) */
    uint32_t local_ip;     /* Local IP (0 if bound to any) */
    uint32_t remote_ip;    /* Remote IP (0 if not connected) */
    uint32_t seq;          /* Current sequence number */
    uint32_t ack;          /* Current acknowledgment number */
    uint32_t window;       /* Receive window size */
    uint64_t last_active;  /* Last activity timestamp (rdtime) */
} tcp_sock_t;
```

### API Functions

#### `tcp_sock_listen(uint16_t port)`
- Create listening socket on specified port
- Transition: CLOSED → LISTEN
- Returns: socket ID or negative error code

#### `tcp_sock_connect(uint32_t remote_ip, uint16_t remote_port)`
- Active open to remote host
- Transition: CLOSED → SYN_SENT → ESTABLISHED
- Returns: socket ID or negative error code

#### `tcp_sock_accept(uint16_t listen_port)`
- Accept incoming connection on listening socket
- Transition: SYN_RCVD → ESTABLISHED
- Returns: new socket ID or negative error code

#### `tcp_sock_close(uint16_t sock_id)`
- Close connection gracefully
- Transition: ESTABLISHED → FIN_WAIT_1 → FIN_WAIT_2 → TIME_WAIT → CLOSED
- Returns: 0 on success, negative error code

#### `tcp_sock_send(uint16_t sock_id, const uint8_t *data, uint32_t len)`
- Send data on established connection
- Returns: bytes sent or negative error code

#### `tcp_sock_recv(uint16_t sock_id, uint8_t *data, uint32_t len)`
- Receive data from connection
- Blocks until data available
- Returns: bytes received or negative error code

## Connection Tracking Table

### Table Structure

```c
#define NET_TCP_MAX_CONN 16

typedef struct {
    uint8_t in_use;        /* Slot in use */
    uint8_t state;         /* TCP state */
    uint16_t local_port;   /* Local port */
    uint16_t remote_port;  /* Remote port */
    uint32_t local_ip;     /* Local IP */
    uint32_t remote_ip;    /* Remote IP */
    uint32_t seq;          /* Current sequence number */
    uint32_t ack;          /* Current acknowledgment number */
    uint32_t window;       /* Receive window size */
    uint64_t last_active;  /* Last activity timestamp */
} tcp_conn_t;

static tcp_conn_t s_tcp_conns[NET_TCP_MAX_CONN];
```

### Lookup Functions

- `tcp_conn_find_by_ports(uint16_t local_port, uint16_t remote_port)`
- `tcp_conn_find_by_id(uint16_t conn_id)`
- `tcp_conn_alloc(void)`
- `tcp_conn_free(uint16_t conn_id)`

## Retransmission

### What is implemented (stop-and-wait, single-flight)

- Exactly **one segment is ever outstanding** per connection (the parked
  TX frame). No retransmission queue of segments exists.
- The TX pass arms a retry deadline (`net_sock_tcp_retry_arm`, caller
  spacing); the service loop polls due retries each pass.
- A peer ACK that covers `snd_nxt` disarms (`net_sock_tcp_ack_cover_w`):
  future ACKs (past `snd_nxt`) are rejected `-2`, stale ACKs (before
  `snd_una`) change nothing, partial ACKs advance `snd_una`/`snd_wnd`.
- Retries per segment are bounded (`retry_count` cap in the retry poll);
  on exhaustion the segment is dropped, never silently kept.

- RTT estimation per RFC 6298 (SRTT/RTTVAR EWMA, RTO = SRTT+4*RTTVAR
  clamped to [spacing/10, spacing*30], Karn: retransmitted segments
  never sample), exponential backoff (RTO doubled per retry, same cap).
- Fast retransmit in stop-and-wait shape: 3 duplicate ACKs make the one
  outstanding segment due immediately at the next retry poll.

### What is NOT implemented

- No fast recovery, no SACK-based loss recovery, no congestion window
  (the single outstanding segment is the congestion model).

## Flow Control

### Window Management

- **Initial window**: 16KB (16384 bytes)
- **Window scaling**: Not implemented in Phase 2
- **Window update**: Send window size in every ACK

### Data Flow

```
Sender:
  - Cannot send more than receiver's window
  - Track send window: (peer_seq + peer_window) - local_seq

Receiver:
  - Advertise available buffer space in window field
  - Update window as data is consumed by application
```

## Error Handling

### Error Codes

```c
#define NET_ERR_TCP_CONN_REFUSED -10
#define NET_ERR_TCP_CONN_RESET   -11
#define NET_ERR_TCP_CONN_TIMEOUT -12
#define NET_ERR_TCP_NOT_CONN     -13
#define NET_ERR_TCP_NO_MEM       -14
#define NET_ERR_TCP_INVALID      -15
```

### Error Conditions

- **Connection refused**: RST received
- **Connection reset**: RST received in ESTABLISHED
- **Connection timeout**: Retransmission timeout
- **Not connected**: Operation on closed socket
- **No memory**: Cannot allocate connection slot
- **Invalid**: Invalid parameters

## Integration with Existing Stack

### Changes to `sock.c`

- Add TCP socket type
- Add TCP-specific socket state
- Add TCP socket operations

### Changes to `stack.c`

- Add TCP packet processing
- Add TCP demultiplexing
- Add TCP header validation

### Changes to `v2_main.c`

- Add TCP RPC handlers
- Add TCP operation dispatch

## Testing Strategy

### Unit Tests

- TCP state machine transitions
- TCP header parsing
- TCP checksum calculation
- Connection lookup

### Integration Tests

- Active open (connect)
- Passive open (listen/accept)
- Data transfer
- Graceful close
- Connection refused
- Connection reset

### Performance Tests

- Throughput (bytes/second)
- Latency (round-trip time)
- Connection establishment time

## Phase 2 Limitations

### Known Limitations (verified against the code)

1. **Options**: Window scaling, timestamps, SACK are not negotiated
   (skipped when well-formed). The peer MSS from SYN-ACK is honored and
   caps segment size; a zero or malformed MSS option refuses the SYN-ACK.
2. **Retransmission**: single-flight stop-and-wait only (one outstanding
   segment, bounded retries, no RTT estimation, no backoff computation).
3. **No congestion control**: No slow start, congestion avoidance.
4. **No fast retransmit**: No triple duplicate ACK detection.
5. **Receive queueing**: in-order only. A gap segment is dropped with a
   duplicate ACK; a straddling retransmit is overlap-trimmed to its new
   suffix. The advertised window is a static 8 KiB (`TCP_RX_WINDOW`);
   it does not shrink as the global 16-slot queue fills — overruns drop
   the newest segment (duplicate ACK) for peer retransmission.
6. **Send window**: enforced via `snd_una`/`snd_wnd` — sends that would
   exceed the peer's advertised window fail closed (`-1`).
7. **RST**: sequence-validated inside the receive window (RFC 5961);
   off-window RSTs are ignored with the connection held.
8. **IPv4 only**: No IPv6 support. IP fragments and IP options are not
   processed (fragments refused at `ip_rx_ok`; options skipped by IHL).
9. **Connection limit**: `NET_TCP_MAX` concurrent TCP connections
   (4), `NET_SOCK_MAX` sockets total (8).
10. **TIME_WAIT**: present (linger `NET_TCP_TIME_WAIT_TICKS`), duplicating
    the re-ACK path covered by `test_tcp`.

### Future Work (Phase 3+)

- TCP options (window scaling, timestamps, SACK)
- Advanced congestion control (Reno, Cubic, BBR)
- RTT estimation (Karn's algorithm)
- Fast retransmit and fast recovery
- TCP keepalive
- IPv6 support
- Multiple connection threads
- Dynamic connection limits

## Security Considerations

### Security Properties

- **Fail-closed**: Invalid packets dropped
- **No privilege escalation**: Network process unprivileged
- **Capability-based**: Frame grants via capabilities
- **No DoS amplification**: Rate-limited retransmissions

### Attack Mitigations

- **SYN flood**: Limit half-open connections
- **RST injection**: Validate RST sequence numbers
- **Data injection**: Validate sequence numbers
- **Memory exhaustion**: Fixed connection limit

## References

- RFC 793: Transmission Control Protocol
- RFC 1122: Requirements for Internet Hosts
- RFC 2581: TCP Congestion Control
- RFC 6298: TCP Retransmission Timer
