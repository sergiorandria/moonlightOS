# Net Blocking S_RECV Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Blocking `S_RECV` with server-side timeouts plus per-socket queue carve, closing parked notes N1/N2/N3.

**Architecture:** Queue slots gain a `dport` tag with selective drain in host-testable `stack.c`; waiter register/match/expire lives as pure tick-parameterized logic in `sock.c`; only Task 3 touches freestanding `v2_main.c`, wiring tags, deadlines, and owner-liveness into the existing loop.

**Tech Stack:** C (host `gcc` for tests, freestanding rv64 for `v2_main.c`), rdtime ticks, IPC rendezvous replies.

**Spec:** `docs/superpowers/specs/2026-10-08-net-blocking-recv-design.md`

## Global Constraints

- Tag `S_RECV=16`, replies reuse `S_DATA=13`; new `S_TIMEOUT=17` (above `S_ERR=15`).
- One waiter per socket; `timeout_ticks==0` is a single no-wait check, never parks.
- Deadline compare is `(now - start) > timeout` unsigned (wrap-safe); tick source is rdtime.
- Owner liveness re-checked before every reply SEND (dead owner → clear waiter, drop, continue).
- Test command: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`.
- Target gates: `make -C userspace` (net ELF) + `make -C kernel` clean; no new threads/endpoints.

## Review Focus

- A datagram arriving for socket A must never be visible to socket B's TRYRECV or waiter, even when A's slot logic runs first.
- A waiter expiry followed by a late RX must not produce a second reply (exactly-once).
- `S_RECV` from a non-owner (wrong tid) must error, never register.
- `S_CLOSE` with an armed waiter must disarm it so no later reply SENDs to a freed socket.
- Timeout 0 must behave exactly like `S_TRYRECV` (single check, no waiter left armed).

---
### Task 1: Per-socket queue carve in stack

**Files:**
- Modify: `userspace/net/stack.h`, `userspace/net/stack.c`, `tests/test_net_stack.c`
- Test: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`

**Interfaces:**
- Consumes: Phase-1 queue (`struct udp_slot`, 4 slots) — adds `uint16_t dst_port` set at enqueue from the UDP header.
- Produces: `int net_udp_recv_from(uint16_t dport, uint8_t *buf, unsigned long cap, uint32_t *src_ip, uint16_t *src_port, int *trunc)` (first-match removal, same trunc/empty contract as `net_udp_recv`); `void net_udp_drop_if(int (*drop)(uint16_t dport))` (v2_main passes unbound predicate); existing `net_udp_recv` kept, reimplemented as unfiltered drain.

- [ ] **Step 1: Write the failing test**

Add: enqueue two datagrams (dports 53 and 7 via crafted frames through `net_stack_rx`); `recv_from(7)` returns only port-7 payload; `recv_from(53)` then returns port-53 payload; `drop_if(unbound-7)` removes only port 7; empty-after-drop reads `-(NET_ERR_EMPTY)`.

- [ ] **Step 2: Run test to verify it fails**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`
Expected: FAIL (symbols undefined).

- [ ] **Step 3: Implement carve in `stack.c`/`stack.h`**

Tag `dst_port` at enqueue; linear scan + compact on selective removal; `drop_if` compacts survivors.

- [ ] **Step 4: Run test to verify it passes**

Run same command as Step 2.
Expected: `PASS: test_net_stack`.

- [ ] **Step 5: Commit**

```bash
git add userspace/net/stack.h userspace/net/stack.c tests/test_net_stack.c
git commit -m "feat: net per-socket queue carve by dst port"
```

### Task 2: Waiter core in sock

**Files:**
- Modify: `userspace/net/sock.h`, `userspace/net/sock.c`, `tests/test_net_stack.c`
- Test: same test command as Task 1.

**Interfaces:**
- Consumes: Task 1 (nothing directly — waiters reference sock_ids; queue reads stay in v2_main).
- Produces: `struct net_waiter {int armed; int sock_id; unsigned owner; uint64_t deadline;}` (one per socket slot, `NET_SOCK_MAX` array); `int net_waiter_arm(int sock_id, unsigned owner, uint64_t now, uint64_t timeout)` (0 armed / -1 bad-sock-or-owner); `int net_waiter_match(uint16_t dport, unsigned *owner_out)` (armed waiter whose socket binds dport, else -1); `int net_waiter_expire(uint64_t now, int *sock_out, unsigned *owner_out)` (first expired waiter, disarms, else -1); `void net_waiter_clear(int sock_id)`; timeout 0 never arms (returns “no-wait” code 1).

- [ ] **Step 1: Write the failing test**

Add with fake ticks: arm sock0 owner5 t=100 timeout 50; match(dport-of-sock0) hits owner5; match(other) misses; expire at t=149 misses, at t=151 hits once then misses again; replace-arm resets deadline; clear disarms; arm with wrong owner fails; timeout-0 returns no-wait code without arming.

- [ ] **Step 2: Run test to verify it fails**

Run same test command.
Expected: FAIL (symbols undefined).

- [ ] **Step 3: Implement waiter table in `sock.c`/`sock.h`**

Deadline stored as absolute `now+timeout` with unsigned compare; libc-free, stdint-only.

- [ ] **Step 4: Run test to verify it passes**

Run same test command.
Expected: `PASS: test_net_stack`.

- [ ] **Step 5: Commit**

```bash
git add userspace/net/sock.h userspace/net/sock.c tests/test_net_stack.c
git commit -m "feat: net waiter table with tick expiry"
```

### Task 3: Loop wiring (S_RECV, demux, deadlines, liveness)

**Files:**
- Modify: `userspace/net/v2_main.c`
- Test: target gates + host suite (no new host asserts possible for the loop).

**Interfaces:**
- Consumes: Tasks 1-2 (selective recv, drop-if, waiter API) + existing dispatch/pend/queue.
- Produces: `S_RECV` handling, per-iteration waiter match + expiry with `S_DATA`/`S_TIMEOUT` replies, loopback drain gated by `net_sock_demux` (unbound drop), `pend_valid` ~2s expiry, owner-liveness check before reply SENDs.

- [ ] **Step 1: Write the change checklist (no failing host test exists for the loop)**

Record in the commit message: S_RECV owner-check + immediate-hit fast path; waiter armed otherwise; per-pass match against new RX then expiry sweep; S_CLOSE disarms; loopback echo reads only bound sockets’ slots (unbound dropped via `net_udp_drop_if` + demux predicate); pend deadline ~2s; liveness re-check before each reply SEND; `rx ok` once-invariant preserved.

- [ ] **Step 2: Implement wiring in `v2_main.c`**

Migrate TRYRECV + waiter wakeups to `net_udp_recv_from` with the socket’s bound port; S_CLOSE calls `net_waiter_clear`.

- [ ] **Step 3: Run gates**

Run: `gcc -Wall -Wextra -Werror -o /tmp/test_net_stack tests/test_net_stack.c && /tmp/test_net_stack`
Expected: `PASS: test_net_stack`.
Run: `make -C userspace` (net ELF) and `make -C kernel`
Expected: both build clean.

- [ ] **Step 4: Commit**

```bash
git add userspace/net/v2_main.c
git commit -m "feat: net blocking S_RECV with waiter deadlines"
```
