# Net TCP Socket-API Seam Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Unify the socket-API seam so TCP sockets are first-class table entries bound to the single-TCB handshake, with in-order data delivery over existing tags.

**Architecture:** All work stays on net ep 6 in the existing server thread; table (`sock.c`) accepts TCP, handshake (`tcp.h`) arms the one TCB per socket, RX (`stack.c`) demuxes by dport and wakes existing waiters. No new threads/endpoints.

**Tech Stack:** Freestanding C99 (riscv64 clang, `-Werror`), host gcc vectors, RFC 793 + lwIP single-TCB shape.

**Spec:** `docs/superpowers/specs/2026-10-09-net-tcp-sock-seam-design.md`

## Global Constraints
- No new threads/endpoints (NTHREADS=11 full).
- TDD with host vectors; every task red-green before commit.
- Path-scoped commits (only the task's files).
- Bounded loops with `/* bound: N */` comments; `.clang-format` kept.
- 32-byte IPC preserved; tags `S_OPEN=8 S_SEND=9 S_TRYRECV=10 S_CLOSE=11 S_OK=12 S_DATA=13 S_EMPTY=14 S_ERR=15 S_RECV=16` unchanged.
- TCP payload per segment capped at `TCP_MSS_DEFAULT` 536, total frame <= 1514.

## Review Focus
- Second concurrent TCP open while one TCB is live fails closed with `S_ERR`, never aliases the TCB.
- `S_SEND` on CLOSED/SYN_SENT TCP socket answers `S_ERR`, never emits a frame.
- RST or bad-ack SYN-ACK returns the socket to CLOSED with no waiter left armed.
- OOO/duplicate TCP segment drops with duplicate-ACK and never delivers twice.
- Dead waiter owner on wakeup clears the waiter and drops, never wedges the loop.

---

### Task 1: Socket table accepts TCP

**Files:**
- Modify: `userspace/net/sock.h`
- Modify: `userspace/net/sock.c`
- Test: `tests/test_net_stack.c`

**Interfaces:**
- Consumes: existing `net_sock_t` (`kind, used, port, owner`), `NET_SOCK_MAX 8`, `NET_SOCK_FAIR_MAX 4`.
- Produces: `int net_sock_open(unsigned kind, uint16_t port, unsigned owner)` accepting `NET_SOCK_UDP` and `NET_SOCK_TCP`; unchanged `net_sock_close/demux/owned`, waiter clear-on-close.

- [ ] **Step 1: Write the failing test** in `tests/test_net_stack.c`: open TCP port 8080 owner 1 succeeds; duplicate TCP port rejected; 5th concurrent open rejected; close clears waiter.
- [ ] **Step 2: Run test to verify it fails**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack -v`
Expected: FAIL on TCP open (returns -1).

- [ ] **Step 3: Implement** `net_sock_open` TCP accept in `userspace/net/sock.c` (kind check `UDP|TCP`, rest of table logic unchanged).
- [ ] **Step 4: Run tests to verify green**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`
Expected: PASS, existing UDP vectors still pass.

- [ ] **Step 5: Commit**

```bash
git add userspace/net/sock.h userspace/net/sock.c tests/test_net_stack.c
git commit -m "feat(net): accept TCP sockets in table"
```

### Task 2: Handshake bind + send seam

**Files:**
- Modify: `userspace/net/sock.c`
- Modify: `userspace/net/v2_main.c:95-125,1104-1161`
- Test: `tests/test_net_stack.c`

**Interfaces:**
- Consumes: Task 1 table; `int net_tcp_syn(struct net_tcp_conn *c, const uint8_t *dmac, uint32_t rip, uint16_t rport, uint16_t lport, uint32_t iss, uint8_t *out, unsigned long *outlen)` and `int net_tcp_input(struct net_tcp_conn *c, const uint8_t *f, unsigned long len, uint8_t *out, unsigned long *outlen)` from `userspace/net/tcp.h`.
- Produces: per-socket TCB bind (one live TCB; second TCP open while bound returns `S_ERR`); `int net_sock_send(int id, const uint8_t *buf, unsigned long len)` delegating UDP to `net_stack_udp_send`, TCP requiring ESTABLISHED + owner else `-1`, payload `len <= 536`.

- [ ] **Step 1: Write the failing test**: SYN->SYN-ACK->ACK canned flow reaches ESTABLISHED and emits pure ACK; RST returns CLOSED; `net_sock_send` on SYN_SENT returns -1; second concurrent TCP open while the TCB is live fails closed.
- [ ] **Step 2: Run test to verify it fails**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack -v`
Expected: FAIL (no bind / send stub returns -1 even when ESTABLISHED).

- [ ] **Step 3: Implement** bind + seam (single-TCB guard, MSS cap, RST path); reuse boot SYN constants (MSS 536, ISS source).
- [ ] **Step 4: Run tests to verify green**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add userspace/net/sock.c userspace/net/v2_main.c tests/test_net_stack.c
git commit -m "feat(net): bind TCB to TCP socket, unify send seam"
```

### Task 3: RX demux + waiter wakeup for TCP

**Files:**
- Modify: `userspace/net/stack.c`
- Modify: `userspace/net/v2_main.c`
- Test: `tests/test_net_stack.c`

**Interfaces:**
- Consumes: Tasks 1-2; `int net_stack_rx(const uint8_t *f, unsigned long len)`; waiter `net_waiter_arm/match/expire/clear`; `S_DATA/S_TIMEOUT` rendezvous.
- Produces: TCP frames demuxed by dport to bound socket (unbound drop, per-socket drop-newest); in-order PSH/ACK advances `rcv_nxt/snd_nxt` and wakes waiter with `S_DATA`; OOO/duplicate drops with duplicate-ACK, no double delivery.

- [ ] **Step 1: Write the failing test**: TCP-A datagram invisible to UDP-B; waiter armed on TCP socket wakes once on in-order RX; fake-tick expiry fires once; post-expiry RX causes no second reply.
- [ ] **Step 2: Run test to verify it fails**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack -v`
Expected: FAIL (TCP RX not demuxed / waiter never wakes).

- [ ] **Step 3: Implement** TCP branch in RX + waiter match on dport; immediate-hit answers `S_DATA` at once, timeout 0 answers `S_EMPTY`.
- [ ] **Step 4: Run tests to verify green**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add userspace/net/stack.c userspace/net/v2_main.c tests/test_net_stack.c
git commit -m "feat(net): demux TCP RX and wake waiters"
```

### Task 4: Rewrite stale test_tcp + full green

**Files:**
- Modify: `tests/test_tcp.c`
- Test: `tests/test_tcp.c`, `tests/test_net_stack.c`

**Interfaces:**
- Consumes: Tasks 1-3 real API (`net_sock_open/close/demux/owned/send`, `net_tcp_syn/input`, waiter calls).
- Produces: `tests/test_tcp.c` covering table + handshake + send-gate + demux with no references to `listen/connect/accept`.

- [ ] **Step 1: Write the failing test**: replace stale `listen/connect/accept` expectations with table/handshake/send-gate/demux assertions.
- [ ] **Step 2: Run test to verify it fails**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_tcp tests/test_tcp.c && /tmp/test_tcp -v`
Expected: FAIL (stale symbols fail to compile).

- [ ] **Step 3: Implement** the rewritten `tests/test_tcp.c` (vectors only, no production change except compile fixes if the compiler names a missing declaration).
- [ ] **Step 4: Run full suite green**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_tcp tests/test_tcp.c && /tmp/test_tcp && gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack && clang -Wall -Wextra -Werror -o /tmp/test_v2ipc tests/test_v2ipc.c && /tmp/test_v2ipc 2>&1 | tail -n 2`
Expected: all PASS.

- [ ] **Step 5: Commit**

```bash
git add tests/test_tcp.c tests/test_net_stack.c
git commit -m "test(net): rewrite tcp vectors to real socket API"
```
