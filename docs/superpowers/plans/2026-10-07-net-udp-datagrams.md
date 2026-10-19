# Net UDP Datagrams Phase 1 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** RX frames from the wire plus an ARP table plus UDP encode/decode behind a minimal datagram interface in the tid-6 net server.

**Architecture:** Pure codec and table logic lives in host-testable userspace/net files with no MMIO; only Task 4 touches the freestanding `v2_main.c` TX/RX queue wiring, reusing its existing two-DMA-frame layout and ISR/V2_WAIT completion pattern.

**Tech Stack:** C (host `gcc` for tests, freestanding rv64 for `v2_main.c`), virtio-net split queues, QEMU SLIRP wire.

**Spec:** `docs/superpowers/specs/2026-10-07-net-udp-datagrams-design.md`

## Global Constraints

- No new threads, endpoints, or qube policy (NTHREADS=11 is full); single-threaded net service loop stays.
- Canonical addresses in `userspace/net/stack.h`: self MAC `52:54:00:12:34:56`, self IP `10.0.2.15`, gateway `10.0.2.2` (must match the gratuitous ARP bytes in `v2_main.c:404-419`).
- MTU 1514B; IP fragments drop; UDP checksums always computed (no zero-checksum transmit).
- Error codes in `stack.h`: `NET_ERR_EMPTY 1`, `NET_ERR_TRUNC 2`, returned negated.
- Test command: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`.
- Target gate: net ELF still builds (`make -C userspace` covers it) and `make -C kernel` stays green.

## Review Focus

- Odd-length UDP payloads must pad the pseudo-header checksum correctly; a person sending `ping`-like 13-byte payloads reasonably expects matching checksums on the wire.
- Stale ARP entries must actually expire (60s ticks), otherwise the first learned MAC sticks forever after a gateway change.
- A send to an unresolvable IP must emit exactly one ARP request and drop the datagram, not wedge the pending slot forever.
- Oversized RX frames (>1514B used length) must drop before any copy, not truncate into the queue.
- `net_udp_recv` with `cap==0` on a queued datagram must report truncation explicitly rather than returning 0 (indistinguishable from empty).

---
### Task 1: Checksums + frame codec helpers

**Files:**
- Create: `userspace/net/cksum.h`
- Modify: `tests/test_net_stack.c`
- Test: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`

**Interfaces:**
- Consumes: `eth.h/ip.h/udp.h/arp.h` parse views (offsets, `ETH_HDR_LEN`, `UDP_HDR_LEN`).
- Produces: `uint16_t net_ip_checksum(const uint8_t *hdr, unsigned hlen)`; `uint16_t net_udp_checksum(uint32_t src_ip, uint32_t dst_ip, const uint8_t *udp, unsigned ulen)` (pseudo-header, odd-length pad); both pure, host-testable.

- [ ] **Step 1: Write the failing test**

Add to `tests/test_net_stack.c`: IPv4 header checksum vector (header with checksum field zeroed -> known value `0x...`), UDP checksum vector with odd-length (13B) payload, and even-length vector. Use RFC-style fixed vectors with exact expected hex.

- [ ] **Step 2: Run test to verify it fails**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`
Expected: FAIL (helpers not defined; link error names `net_ip_checksum`).

- [ ] **Step 3: Implement `net_ip_checksum` + `net_udp_checksum` in `userspace/net/cksum.h`**

One's-complement sum, network byte order, odd trailing byte padded as high-order octet per RFC 768.

- [ ] **Step 4: Run test to verify it passes**

Run same command as Step 2.
Expected: `PASS: test_net_stack`.

- [ ] **Step 5: Commit**

```bash
git add userspace/net/cksum.h tests/test_net_stack.c
git commit -m "feat: net checksum helpers with RFC vectors"
```

### Task 2: ARP table

**Files:**
- Create: `userspace/net/arp_cache.h`, `userspace/net/arp_cache.c`
- Modify: `tests/test_net_stack.c`
- Test: same test command as Task 1.

**Interfaces:**
- Consumes: `cksum.h` (nothing yet), `arp.h` views, canonical MAC/IP constants (define them here in `arp_cache.h`: `NET_MAC_SELF[6]`, `NET_IP_SELF`, `NET_IP_GW` — later tasks include this header instead of redefining).
- Produces: `void net_arp_init(void)` (seeds gateway); `int net_arp_lookup(uint32_t ip, uint8_t *mac_out)` (0 hit / -1 miss); `void net_arp_learn(const uint8_t *frame, unsigned long len)` (replies learn, requests for self learn+flag reply-needed via `int net_arp_need_reply(uint32_t *sender_ip, uint8_t *sender_mac)`); `int net_arp_build_request(uint32_t target_ip, uint8_t *frame_out)`; `int net_arp_build_reply(const uint8_t *req, unsigned long reqlen, uint8_t *frame_out)`; `void net_arp_tick(uint64_t now_ticks)` (60s expiry); 8 entries, oldest-evicted.

- [ ] **Step 1: Write the failing test**

Add: seeded gateway lookup hits; learn from reply bytes then lookup hits; request-for-self sets need_reply and built reply byte-matches vector; expiry after 60s ticks misses; unknown IP misses.

- [ ] **Step 2: Run test to verify it fails**

Run same test command.
Expected: FAIL (symbols undefined).

- [ ] **Step 3: Implement table in `arp_cache.c`**

Fixed 8-entry array `{ip, mac[6], last_seen, valid}`; request parse uses `arp.h` offsets; reply build swaps sha/spa/tha/tpa with our MAC/IP.

- [ ] **Step 4: Run test to verify it passes**

Run same test command.
Expected: `PASS: test_net_stack` (old classify tests still green).

- [ ] **Step 5: Commit**

```bash
git add userspace/net/arp_cache.h userspace/net/arp_cache.c tests/test_net_stack.c
git commit -m "feat: net ARP table with expiry"
```

### Task 3: UDP send builder + RX queue + dispatch

**Files:**
- Modify: `userspace/net/stack.h`, `userspace/net/stack.c`, `tests/test_net_stack.c`
- Test: same test command as Task 1.

**Interfaces:**
- Consumes: Task 1 `cksum.h`; Task 2 `arp_cache.h` (lookup/learn, canonical addrs).
- Produces: `int net_stack_udp_send(uint32_t dst_ip, uint16_t dst_port, uint16_t src_port, const uint8_t *payload, unsigned long len, uint8_t *frame_out, unsigned long *frame_len)` (0 ok / -1 ARP-miss caller must request+park / -2 too big); `int net_udp_recv(uint8_t *buf, unsigned long cap, uint32_t *src_ip, uint16_t *src_port, int *trunc)` (bytes copied, `*trunc` set; `-(NET_ERR_TRUNC)` when truncated; `-(NET_ERR_EMPTY)` when empty); `net_stack_rx` extended to validate + enqueue UDP (4 slots, drop-newest on overflow, frames >1514B dropped pre-copy).

- [ ] **Step 1: Write the failing test**

Add: built frame byte-vector (eth dst/src, ethertype, IHL/TTL/proto, UDP ports/len, both checksums) for a 13B payload to `10.0.2.2:53` from port `49152`; `net_stack_rx` of that frame then `net_udp_recv` returns payload + src; corrupt-checksum frame drops (queue stays empty); trunc path (`cap < len` -> `-(NET_ERR_TRUNC)`, `*trunc==1`; `cap==0` with queued datagram -> `-(NET_ERR_TRUNC)`); empty queue -> `-(NET_ERR_EMPTY)`; 5th datagram overflows (4 kept); oversized frame (used length >1514B) drops pre-copy (queue stays empty).

- [ ] **Step 2: Run test to verify it fails**

Run same test command.
Expected: FAIL (symbols undefined).

- [ ] **Step 3: Implement builder + queue + dispatch in `stack.c`/`stack.h`**

Builder fills eth/IP/UDP with Task 1 checksums; `net_stack_rx` keeps existing classify returns, adds: ARP frames -> `net_arp_learn` (+ caller-visible reply flag), UDP frames -> length+checksum validate -> enqueue; everything else drops as today.

- [ ] **Step 4: Run test to verify it passes**

Run same test command.
Expected: `PASS: test_net_stack`.

- [ ] **Step 5: Commit**

```bash
git add userspace/net/stack.h userspace/net/stack.c tests/test_net_stack.c
git commit -m "feat: net UDP send/recv queue with validation"
```

### Task 4: Wire RX + live markers in net server

**Files:**
- Modify: `userspace/net/v2_main.c`
- Test: target gate + host suite (no new host asserts possible for MMIO).

**Interfaces:**
- Consumes: Tasks 1-3 (`stack.h` codec/queue/ARP; note `v2_main.c` is freestanding — it may include `stack.h`/`arp_cache.h` parse views only if they stay libc-free; otherwise duplicate the two RX field offsets with a comment citing the headers).
- Produces: RX buffers posted on queue 0, RX completion in the service loop, `NET: rx ok` on first valid UDP; pending-send ARP park/drop per spec.

- [ ] **Step 1: Write the change checklist (no failing host test exists for MMIO)**

Record in the commit message the checklist: RX descriptors posted with 1514B buffers; used-ring RX completion observed alongside TX poll; ISR ack + `V2_WAIT` unchanged; `NET: rx ok` prints once on first validated UDP; pending ARP-parked datagram sent or dropped exactly once.

- [ ] **Step 2: Implement RX wiring in `v2_main.c`**

Post RX buffers after the existing queue setup; in the service loop, on RX completion copy frame bytes and call `net_stack_rx`; on `NET_CLASS_UDP` print `NET: rx ok` once; UDP sends resolve via ARP lookup, else emit built request and park one datagram until reply/timeout.

- [ ] **Step 3: Run gates**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`
Expected: `PASS: test_net_stack`.
Run: `make -C userspace` (net ELF builds) and `make -C kernel`
Expected: both build clean.

- [ ] **Step 4: Commit**

```bash
git add userspace/net/v2_main.c
git commit -m "feat: net wire RX with rx-ok marker"
```
