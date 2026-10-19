# MoonlightOS Network Architecture

## Overview

MoonlightOS implements a microkernel network architecture with strict separation between kernel mechanism and userspace policy. The network subsystem provides UDP-based networking with capability-based security, IOMMU isolation, and fail-closed behavior.

## Architecture Principles

1. **Kernel Mechanism Only**: The kernel only handles device discovery, IRQ routing, and capability management. No protocol logic exists in the kernel.
2. **Userspace Policy**: All network protocols (ARP, IP, UDP, ICMP, DNS, DHCP) are implemented in userspace.
3. **Capability-Based Security**: All DMA operations and data transfers use capability grants with QX-gated IPC.
4. **Fail-Closed Design**: Untrusted packets are dropped silently; validation failures never propagate.
5. **Bounded Resources**: All queues and buffers have fixed sizes; no dynamic allocation.

## Components

### Kernel Side (`kernel/`)

#### Device Discovery (`kernel/device.c`)
- Scans virtio-mmio transports during boot
- Identifies virtio-net devices
- Records device MMIO base addresses

#### IRQ Routing (`kernel/irq.c`)
- Network IRQ is assigned to thread 6 (`T_NET`)
- IRQ bit: `NET_IRQ_BIT` (bit 6 in PLIC)
- Enables PLIC interrupt binding for virtio-net
- Routes notifications to userspace via IPC

**IRQ Flow:**
```
virtio-net device → PLIC → kernel IRQ handler → IPC to net service (thread 6)
```

#### No Protocol Logic
The kernel explicitly does NOT implement:
- Virtqueue programming
- Packet parsing
- Socket management
- Protocol state machines

### Userspace Side (`userspace/`)

#### Network Service (`userspace/net/v2_main.c`)
- Entry point for V2 net ELF
- Runs in thread 6 (T_NET)
- Implements RPC interface for socket operations
- Manages socket table and waiter table
- Handles blocking receive with timeouts
- Uses QX-gated IPC for cross-qube communication

**RPC Tags:**
- `S_OPEN (8)`: Open a socket
- `S_SEND (9)`: Send data (via T_FWD to firewall)
- `S_TRYRECV (10)`: Non-blocking receive
- `S_RECV (11)`: Blocking receive with timeout
- `S_CLOSE (12)`: Close a socket
- `S_OK (12)`: Success response
- `S_DATA (13)`: Data payload reply
- `S_EMPTY (14)`: No data available
- `S_ERR (15)`: Error response
- `S_TIMEOUT (17)`: Timeout response

#### Protocol Stack (`userspace/net/stack.c`)
- UDP send frame builder
- UDP receive queue (4-slot circular buffer)
- Packet classification (ARP, ICMP, UDP, IPv4, IPv6)
- Socket demultiplexing by port

**Queue Behavior:**
- Depth: 4 slots
- Bounded: Queue-full drops new packets
- Fair-share: Each socket gets 1 slot from the queue
- Non-head removal: Supports removing matching datagrams from any position

#### Socket Table (`userspace/net/sock.c`)
- Max 8 sockets (`NET_SOCK_MAX`)
- UDP only (TCP explicitly rejected in Phase 1)
- Port uniqueness enforced
- Per-socket ownership tracking
- One waiter per socket

**Waiter Table:**
- Indexed by socket ID
- Absolute deadline (now + timeout)
- Wrap-safe timeout comparison
- Cleared on socket close

#### ARP Cache (`userspace/net/arp_cache.c`)
- 8-entry ARP table
- 60-second expiry (600,000,000 ticks at 10 MHz)
- QEMU SLIRP defaults:
  - Local MAC: `52:54:00:12:34:56`
  - Local IP: `10.0.2.15`
  - Gateway: `10.0.2.2`
  - DNS: `10.0.2.2`
  - Subnet: `255.255.255.0`

#### DNS Client (`userspace/net/dns.c`)
- Standard DNS query/parse
- Uses rdtime for TXID randomization
- Supports A record queries
- Fail-closed on malformed responses

#### DHCP Client (`userspace/net/dhcp.c`)
- IPv4 address acquisition
- Updates runtime IP configuration
- Single-threaded with DHCP (no races with packet builders)

#### Virtio-net Driver (`userspace/drivers/virtio_net.c`)
- CHERI compartment with IOMMU isolation
- Virtqueue programming (TX/RX)
- DMA buffer validation via IOMMU
- Completion processing (bounded drain)

**Driver Statistics:**
- TX/RX completions
- IOMMU validation failures
- Queue-full drops
- Pending drain count

## Data Flow

### RX Path (Packet Reception)

```
1. virtio-net device receives packet
2. Device raises IRQ → PLIC → kernel
3. Kernel routes to T_NET (thread 6)
4. Driver (virtio_net.c) copies packet to shared frame
5. Driver validates DMA via IOMMU
6. Driver GRANTs frame to net service
7. net service (v2_main.c) receives via IPC
8. net_stack_rx() classifies packet:
   - ARP → arp_cache.c (update table, maybe reply)
   - ICMP → stack.c (maybe reply)
   - UDP → stack.c (enqueue, demux to socket)
9. If matching socket with waiter:
   - net_wake_reply() sends S_DATA via ASEND
   - Waiter cleared, timeout cancelled
10. If no waiter: packet queued for later recv
```

### TX Path (Packet Transmission)

```
1. Application calls network service RPC (S_SEND)
2. net service validates socket and owner
3. net service builds frame via net_stack_udp_send()
4. net service forwards to firewall via T_FWD
5. Firewall (qube 4) validates and forwards to driver
6. Driver validates DMA via IOMMU
7. Driver programs virtqueue TX descriptor
8. Device transmits packet
9. Device raises completion IRQ
10. Driver drains TX completions, updates stats
```

### Socket Operations

**Open (S_OPEN):**
- Validates port uniqueness
- Allocates socket slot
- Sets owner ID
- Arms waiter if blocking recv requested

**Send (S_SEND):**
- Validates socket and owner
- Builds UDP frame with stack.c
- Forwards to firewall via T_FWD
- Returns S_OK or S_ERR

**Receive (S_RECV / S_TRYRECV):**
- Validates socket and owner
- Checks UDP queue for matching datagram
- If data available: return immediately
- If blocking (S_RECV): arm waiter, loop with timeout
- On timeout: send S_TIMEOUT via ASEND
- On data arrival: send S_DATA via ASEND

**Close (S_CLOSE):**
- Validates socket and owner
- Clears waiter (cancels timeout)
- Marks socket unused
- Returns S_OK

## Security Model

### Capability-Based Isolation
- All DMA buffers use capability grants
- IOMMU validates all device memory accesses
- Kernel-stamped sender IDs prevent spoofing
- QX-gated IPC for cross-qube communication

### Fail-Closed Behavior
- Invalid packets dropped silently
- Validation failures never propagated
- Socket operations fail fast on ownership mismatch
- Queue-full drops new packets rather than overflow

### QX Gating
- Cross-qube IPC requires explicit QX capability
- Firewall (qube 4) validates all forwarded traffic
- Dead/deaf owners cannot wedge the network service (ASEND non-blocking)

## Current Limitations

### Phase 1 Scope
- **UDP only**: TCP sockets are explicitly rejected
- **No retries**: Lost packets are not retransmitted
- **Bounded queues**: Fixed 4-slot UDP queue, 8-slot socket table
- **No connection tracking**: Stateless UDP datagram model
- **QEMU-only**: Hardcoded SLIRP gateway assumptions

### Intentional Gaps
- `net_sock_send()` is a stub (always returns -1)
- TCP socket opening rejected with error
- No congestion control
- No IP fragmentation handling

## Performance Characteristics

### Bounded Operations
- All loops have fixed iteration limits
- No dynamic memory allocation
- Bounded drain in driver (NET_MAX_DRAIN)
- Fixed-size tables (ARP: 8, sockets: 8, UDP queue: 4)

### Latency
- Single-threaded network service
- No kernel packet processing overhead
- IOMMU validation adds minimal overhead
- Virtio-zero-copy via capability grants

### Throughput
- Limited by QEMU virtio-net performance
- No batch processing (single packet per iteration)
- Queue depth limits burst handling

## Verification

### Host Tests (`tests/test_net_stack.c`)
- ARP cache behavior
- UDP frame construction
- Socket demultiplexing
- Waiter timeout handling
- Fair-share enforcement
- Truncation behavior

### QEMU Smoke Test
- Network service boot
- IPC marker: "[net] send tcb=1 -> 4"
- Firewall forwarding
- ARP resolution
- UDP echo (if available)

### Kernel Build
- No network code in kernel
- Capability system gates for IPC
- IRQ routing verified

## Troubleshooting

### No Network Connectivity
1. Check virtio-net device discovery in kernel logs
2. Verify IRQ routing (T_NET = thread 6)
3. Check firewall (qube 4) is running
4. Verify QEMU networking configuration (`-netdev user`)

### Packets Dropped
1. Check UDP queue depth (should be ≤ 4)
2. Verify socket table not full (≤ 8)
3. Check IOMMU validation in driver stats
4. Verify QX capability grants

### Timeouts Not Firing
1. Check waiter deadline calculation (wrap-safe compare)
2. Verify rdtime() is monotonic
3. Check waiter clear on socket close
4. Verify ASEND non-blocking behavior

### ARP Failures
1. Check ARP cache table (8 entries)
2. Verify local IP configuration (DHCP vs defaults)
3. Check QEMU SLIRP gateway (10.0.2.2)
4. Verify MAC address matches QEMU expectation

## Future Work

### Phase 2+
- TCP implementation
- Connection tracking
- Congestion control
- IP fragmentation/reassembly
- IPv6 full support
- Dynamic queue sizing
- Performance monitoring hooks
- Network statistics API

## References

- Design specs: `docs/superpowers/specs/2026-*-net-*.md`
- Implementation plans: `docs/superpowers/plans/2026-*-net-*.md`
- V2 ABI: `kernel/kboot.c` (ecalls 0..7)
- Virtio spec: https://docs.oasis-open.org/virtio/virtio/v1.3/
