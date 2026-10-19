# Net Socket API + DNS Client Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Expose UDP datagrams to other servers via IPC socket RPC on ep 6, proven by a DNS client resolving a real name.

**Architecture:** Tag-switched RPC extends the existing `net_main` demultiplex (same QX gate as `T_FWD`); socket state lives in the host-testable `sock.c` table with per-socket slots from the 4-slot datagram queue; DNS encode/parse is pure codec in a new `dns.c` with host byte-vectors; only Task 3 touches freestanding `v2_main.c`.

**Tech Stack:** C (host `gcc` for tests, freestanding rv64 for `v2_main.c`), IPC SEND/RECV rendezvous, RFC 1035 DNS over UDP.

**Spec:** `docs/superpowers/specs/2026-10-07-net-sockets-design.md`

## Global Constraints

- Tag numbers: `S_OPEN=8, S_SEND=9, S_TRYRECV=10, S_CLOSE=11, S_OK=12, S_DATA=13, S_EMPTY=14, S_ERR=15` (above `T_FWD=6, T_DONE=7`).
- All calls gated on sender QX (`qube_has_qx` pattern from `T_FWD`); unknown tags/senders drop silently.
- UDP only (`NET_SOCK_TCP` -> error reply); no blocking `S_RECV` in this slice (`S_TRYRECV` + client polling only).
- No retries / TCP fallback / search domains in the DNS client; `TC=1` -> `-ERR_TRUNCATED`.
- Test command: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`.
- Target gates: `make -C userspace` (net ELF) + `make -C kernel` clean; no new threads/endpoints.

## Review Focus

- A second socket binding an already-bound port must get an error reply, not a silent alias that steals datagrams.
- `S_SEND` with an unbound or foreign-owned `sock_id` must error, never send from the wrong port.
- A DNS response with zero answers but `rcode==0` must report no-data explicitly, not block or return garbage.
- A `TC=1` truncated response must surface `-ERR_TRUNCATED`, never a half-parsed A record.
- `S_CLOSE` on a socket with a queued datagram must discard it so the slot returns to the pool.

---
### Task 1: Socket table with port demux

**Files:**
- Modify: `userspace/net/sock.h`, `userspace/net/sock.c`, `tests/test_net_stack.c`
- Test: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`

**Interfaces:**
- Consumes: Phase-1 `stack.h` queue (`net_udp_recv` semantics) for slot carving.
- Produces: extended `net_sock_t {kind, used, port, owner}`; `int net_sock_open(unsigned kind, uint16_t port, unsigned owner)` (id or -1); `int net_sock_close(int id)`; `int net_sock_demux(uint16_t dport)` (owning id or -1); 1-slot fair-share (5th concurrent open fails while slots held).

- [ ] **Step 1: Write the failing test**

Add: open UDP/53 owner=5 -> id>=0; duplicate bind of 53 -> -1; demux(53) hits, demux(9999) misses; close frees (re-open succeeds); 5th concurrent open fails; TCP kind fails. (Existing `net_sock_open(NET_SOCK_UDP, 53) < 0` stub assertion must be updated to the new contract.)

- [ ] **Step 2: Run test to verify it fails**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`
Expected: FAIL (stub returns -1 for open).

- [ ] **Step 3: Implement table in `sock.h`/`sock.c`**

Fixed 8-entry array; `owner` recorded at open; bind conflict -> -1; close clears entry.

- [ ] **Step 4: Run test to verify it passes**

Run same command as Step 2.
Expected: `PASS: test_net_stack`.

- [ ] **Step 5: Commit**

```bash
git add userspace/net/sock.h userspace/net/sock.c tests/test_net_stack.c
git commit -m "feat: net socket table with port demux"
```

### Task 2: Tag dispatch in net server

**Files:**
- Modify: `userspace/net/v2_main.c`
- Test: target gates + host suite (no new host asserts possible for the loop).

**Interfaces:**
- Consumes: Task 1 table; Phase-1 `net_stack_udp_send` + queue + `arp_cache.h`.
- Produces: `S_OPEN/S_SEND/S_TRYRECV/S_CLOSE` handling in `net_main` with `S_OK/S_DATA/S_EMPTY/S_ERR` replies per spec Sec 2.

- [ ] **Step 1: Write the change checklist (no failing host test exists for the loop)**

Record in the commit message: QX gate on every tag; unknown tag/sender drops; `S_SEND` payload via granted frame slot (T_FWD MAP/verify discipline); `S_TRYRECV` drains only the caller's socket slot; `S_CLOSE` frees + discards; `T_FWD` path byte-unchanged.

- [ ] **Step 2: Implement dispatch in `v2_main.c`**

Tag-switch beside the `T_FWD` branch; reply via the T_DONE-style rendezvous SEND.

- [ ] **Step 3: Run gates**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`
Expected: `PASS: test_net_stack`.
Run: `make -C userspace` (net ELF) and `make -C kernel`
Expected: both build clean.

- [ ] **Step 4: Commit**

```bash
git add userspace/net/v2_main.c
git commit -m "feat: net socket RPC dispatch"
```

### Task 3: DNS codec

**Files:**
- Create: `userspace/net/dns.h`, `userspace/net/dns.c`
- Modify: `tests/test_net_stack.c`
- Test: same test command as Task 1.

**Interfaces:**
- Consumes: nothing (pure codec, libc-free for freestanding use).
- Produces: `int net_dns_build_query(const char *name, uint16_t txid, uint8_t *out, unsigned long *out_len)`; `int net_dns_parse_a(const uint8_t *resp, unsigned long len, uint32_t *out_ip)` (0 + IP / `-(NET_ERR_TIMEOUT)` n/a here — `-(NET_ERR_TRUNC)` on TC/short, `-(NET_ERR_EMPTY)` on no-answer; one compression-pointer level).

- [ ] **Step 1: Write the failing test**

Add: query for `example.com` byte-exact (header flags RD, QDCOUNT 1, QNAME labels, QTYPE A/QCLASS IN); canned response -> first A `93.184.216.34`; TC-set response -> trunc error; zero-answer response -> empty error; garbage -> malformed error.

- [ ] **Step 2: Run test to verify it fails**

Run same test command.
Expected: FAIL (symbols undefined).

- [ ] **Step 3: Implement codec in `dns.h`/`dns.c`**

Label-encode QNAME (max 63/label, 255 total); parse skips questions, follows one `0xC0` pointer, reads first A RDATA.

- [ ] **Step 4: Run test to verify it passes**

Run same test command.
Expected: `PASS: test_net_stack`.

- [ ] **Step 5: Commit**

```bash
git add userspace/net/dns.h userspace/net/dns.c tests/test_net_stack.c
git commit -m "feat: net DNS query/parse codec"
```

### Task 4: Boot self-query live proof

**Files:**
- Modify: `userspace/net/v2_main.c`
- Test: target gates + host suite (live proof is QEMU-only).

**Interfaces:**
- Consumes: Tasks 1-3 (table, dispatch, codec) + Phase-1 send/queue.
- Produces: one boot-time `example.com` query after link-up printing the A record or the explicit error code; no new markers otherwise.

- [ ] **Step 1: Write the change checklist**

Record in commit message: query fires once after `NET: tx ok`; ~2s rdtime-bounded `S_TRYRECV` poll internal to the server (self-call, no IPC round-trip); prints `NET: dns <ip>` or `NET: dns err=<code>`; failure never parks the server (falls through to the service loop).

- [ ] **Step 2: Implement self-query in `v2_main.c`**

Open ephemeral socket, build query, `net_stack_udp_send` to gateway:53, poll queue with deadline, parse, print, close.

- [ ] **Step 3: Run gates**

Run host suite + `make -C userspace` + `make -C kernel` (same commands as Task 2 Step 3).
Expected: all green.

- [ ] **Step 4: Commit**

```bash
git add userspace/net/v2_main.c
git commit -m "feat: net boot DNS self-query proof"
```
