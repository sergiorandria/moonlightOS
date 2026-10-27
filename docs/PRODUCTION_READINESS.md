# MoonlightOS — Production-Readiness Review & Requirements

**Date:** 2026-10-16
**Branch:** dev
**Scope:** `kernel/` (~25k LOC), `userspace/` (~63k LOC), `tests/` (~12.6k LOC), `tools/`, `docs/`.
The vendored `qemu/` tree is out of scope.
**Method:** five independent subsystem reviews (kernel core; kernel devices; userspace
services; net + libc; verification/build/docs). The highest-severity claims below were
independently reproduced against the source by the author; citations are `file:line`.

This document is the **spec** for the remediation plan in
`docs/superpowers/plans/2026-10-16-production-hardening.md`. Requirement IDs (`R#.#`)
are referenced by that plan.

---

## Verdict

Not all of the codebase is low quality — substantial, non-trivial components are genuinely
good. But the **system** is not production-ready, and the failures are systematic, not
random. The recurring signature is **claims outrunning enforcement**: comments and docs
assert safety properties the code never implements, real modules sit unbuilt behind stubs,
and the verification harness cannot fail.

Order-of-magnitude assessment: **Early prototype with production-grade documentation habits.**

## Severity legend

- **Critical** — security or memory-safety failure reachable by untrusted input, or a
  verification gate that reports success when the system is broken.
- **High** — breaks a core guarantee (isolation, liveness, correctness) or ships a facade.
- **Medium** — robustness/debt that will produce production incidents.
- **Low** — maintainability.

## What is genuinely solid (do not discard)

- Crypto primitives: ChaCha20-Poly1305 (`userspace/crypt/aead.h`), Argon2id
  (`userspace/crypt/kdf_production.h`), DRBG. Host tests (`test_aead`, `test_crypt`,
  `test_argon2id`) pass.
- GUI + virtio-input driver (`userspace/gui/`) — spec-faithful ring setup.
- Console ANSI renderer (`userspace/console/console.c`) and TTY line discipline
  (`userspace/tty/tty.c`) — real implementations, needing only hardening.
- VFS namespace engine (`userspace/vfs_server/server.c`) — careful, per-caller validation.
- Kernel mechanism: Sv39 paging, fail-closed syscall argument validation, a capability
  core, and non-vacuous Isabelle proofs (no `sorry`/axiomatization; mutant-killing theorems).

## Systemic patterns

- **P1 — Duplicated parallel copies, one dead.** `kernel/kernel.h` (self-labelled
  "ASPIRATIONAL", conflicting `uctx_t`) vs the live `kernel/kinternal.h`;
  `kernel/arch/riscv/riscv_hal.c` duplicates `vm.c`/`irq.c`/`console.c` and is in no
  Makefile; `userspace/sh/shell.c` (dead) vs the shipping `shell_core.h`.
- **P2 — Claims not enforced.** Comments/docs assert properties the code lacks
  (`vm.c:117-140` "Exclusivity asserted at boot"; `kernel/user.c:10-12` "share no writable
  memory"; `V2_C.thy:15` "matches `V2_IPC_Q`").
- **P3 — Facades of correctness.** Fabricated `/proc` (`shell_vfs.h:358-405`),
  `true`/`false`/`printf` mapped to help/echo (`shell_core.h:1809,1826`), auto-approving
  AdminVM, unconditional "Services … up".
- **P4 — Real work parked behind "not built."** `vfs_server`, `sched_server`,
  `qrexec_server`, `firewall`, `adminvm` are compiled on demand but never shipped; the
  shell's `ls/cat/write/rm/kill/nice` all print "TODO in this build".
- **P5 — A gate that cannot fail.** 33 of 35 host tests are wrapped `cmd || echo "FAIL"`,
  which returns 0 under `set -e`; broken builds reach `exit 0`.

---

## Findings

### A. Kernel core

| ID | Sev | Finding | Evidence |
|----|-----|---------|----------|
| K1 | **Critical** | Every thread maps the same writable 2 MB `.udata` page in a loop over all threads; service stacks live there, so any service can read/write another's stack (e.g. `gui`/`net` → `vault`). Contradicts `kernel/user.c:10-12`. | `kernel/vm.c:113-114` |
| K2 | **Critical** | Per-device MMIO isolation absent: net/blk/rng/kbd/mouse all map the *same* 8 virtio transports; a driver can seize another's device. | `kernel/vm.c:82-99,121-146` |
| K3 | **High** | No DMA confinement: `iommu_*` declared in `userspace/abi/iommu.h`, defined nowhere; cryptblk programs the device with raw physical addresses. | `cryptblk/v2_main.c:821-842` |
| K4 | **High** | `V2_INV_ELF_CHECK` dereferences an unvalidated user pointer in S-mode. | `kernel/syscall_proc.c:41` |
| K5 | **High** | `FORK` maps no child stack and sets `sepc = parent+8`, skipping an instruction; reachable from the shell. | `kernel/vm.c:379-401`, `kernel/syscall_proc.c:256-257` |
| K6 | **High** | Fault/park never reclaims frames/caps; slot reuse keys only on `T_DEAD`. ~10 parked threads exhaust the 128-frame pool → DoS. | `kernel/syscall.c:261`, `kernel/syscall_proc.c:98` |
| K7 | **High** | `SPAWN` slot reuse snapshots `caps.vm` only, then wipes `caps.caps` → cap-only frames leak. | `kernel/syscall_proc.c:122-134` |
| K8 | **High** | **FIXED 2026-10-27 (R2.5).** Deadlock detection was linked but inert: `ipc_deadlock_check()` had no caller and `halt_no_runnable` parked forever. The scheduler now runs a cycle-only scan from `sched_tick` and, on the all-blocked halt path, breaks a detected cycle before parking: the first blocked sender whose newest queued message can be withdrawn is released with `V2_ERR_DEADLOCK` (the message is removed with `v2_q_drop_last`, so the peer queue stays consistent), its wait edge ends, and the cycle state clears. Thread teardown also drops its wait edges, and boot initializes the graph. Pin: `test_ipc_production` spies on the resolver (exactly one wake, right endpoint/sender, fallback to the next member, no effects without a cycle) and pins that the cycle-only check ignores a long acyclic wait; an inert breaker fails the test. | `kernel/ipc_deadlock.c/.h`, `kernel/ipc.h`, `kernel/sched.c`, `kernel/syscall_qube.c`, `kernel/kboot.c`; `tests/test_ipc_production.c` |
| K9 | **Med** | 4 KB `trap_stack` with no guard page carries the whole syscall/spawn path. | `kernel/sched.c:49` |
| K10 | **Med** | `V2_INV_ELF_MAP` truncates the returned entry point to `int` (user VAs are ≥ `0x80000000`). | `kernel/syscall_proc.c:67` |
| K11 | **Med** | `kernel_monitor_print_summary` loops to 16 over a 10-entry name table (OOB read once subsys ≥ 10 used). | `kernel/kernel_monitor.c:217-222` |
| K12 | **Med** | `v2_real_write/read` have no `len` bound despite a comment asserting one. | `kernel/vm.c:275-293` |
| K13 | **Med** | IPC policy modules (`ipc_priority`, `ipc_flow_control`) are linked but inert; `ipc_priority` writes priority into user payload words. | `kernel/ipc_priority.c:104-118`, `ipc_flow_control.c:19-50` |
| K14 | **Med** | `kernel.h` is a stale parallel header (conflicting `uctx_t`, phantom API). | `kernel/kernel.h:7-12,57-67` |

### B. Kernel device/driver

| ID | Sev | Finding | Evidence |
|----|-----|---------|----------|
| D1 | **High** | Teardown/reboot leaks MMIO authority and IRQ ownership: QDESTROY clears only the frame window; there is no `irq_unbind`; a reused tid inherits the old device leaf + enabled PLIC line. | `kernel/syscall_qube.c:245-253` |
| D2 | **High** | Two/three competing PLIC owners (kernel `irq.c` and `userspace/drivers/plic.c`) on one claim/complete protocol. | `userspace/drivers/plic.c:20,164-223` |
| D3 | **High** | `kernel/arch/` is unbuilt, divergent dead code that cannot link with the live kernel (`NTHREADS 10` vs 11). | `kernel/arch/riscv/riscv_hal.c:69` |
| D4 | **Med** | `irq_bind` validates neither kind↔owner nor badges; failed binds are discarded. | `kernel/irq.c:101-104`, `kernel/device.c:82,149,155` |
| D5 | **Med** | Kernel programs PCI BARs and the Bochs VBE mode (device *policy* in the kernel). | `kernel/device.c:234-246` |
| D6 | **Med** | GUI maps the entire PCI ECAM (all functions) and a 2 MB LFB window. | `kernel/vm.c:103-106` |
| D7 | **Med** | cryptblk does not negotiate `VIRTIO_F_VERSION_1`. | `userspace/cryptblk/v2_main.c:799-805` |

### C. Userspace services

| ID | Sev | Finding | Evidence |
|----|-----|---------|----------|
| S1 | **Critical** | **FIXED 2026-10-27 (R3.1).** The FDE root key was publicly derivable: cryptblk requested a 4-word seed but the vault replied 1 word (`R_OK`), so 3 seed words stayed as the request constants (`0x9e4b,0,0`) and the KEK was a fixed function of the plaintext on-disk salt. The vault now reseeds its production DRBG from the virtio-rng sample and replies with four fresh words; cryptblk accepts the reply only when it is exactly 4 words from vault qube 6 (truncation/foreign qube fail closed) and expands all 32 bytes into the seed. Pins: `tests/test_fde_seed.c` (short reply rejected; two reseeds derive different KEKs) and the QEMU marker `CRYPT: seed 4w`. | `userspace/vault/v2_main.c` RANDOM arm, `userspace/cryptblk/v2_main.c` `crypt_get_seed`, `userspace/include/services/seed_handoff.h`; pins `tools/verify.sh` |
| S2 | **High** | **FIXED 2026-10-27 (R3.8).** The ANSI parser incremented `ansi_param_count` once per `;`, unbounded, then the SGR (`m`) loop read `ansi_params[count]` past the 8-entry array. The count is now capped at the last usable slot (`CONSOLE_ANSI_MAX_PARAMS - 1`), the terminating command's parameter count is clamped to the array capacity, and excess parameters are dropped (terminal-safe). Pin: `test_service_bounds` feeds a 5000-parameter CSI; reverting the cap makes UBSan report `index 8 out of bounds for 'uint32_t [8]'`. | `userspace/console/console.c`, `userspace/console/console.h`; `tests/test_service_bounds.c` |
| S3 | **High** | **FIXED 2026-10-27 (R3.8).** Console/TTY copied and iterated the sender's `len`/`max_len` without checking it against the concrete 16/24-byte payload, so a peer could read past the 32-byte inline message (TTY write, boot log, console input, app write) or overflow the 16-byte read-response `data[]`. `ipc_payload_len(len, capacity)` now clamps every receive-side length to `sizeof(msg->data)` (console TTY_WRITE/boot log; tty input/app write/immediate reads/deferred-reader store). Pins: scripted IPC with `len=64`/`max_len=64`; without the clamps ASan reports a console stack read overflow, a tty input read overflow, and a read-response stack write overflow. | `userspace/include/services/ipc_protocol.h`, `userspace/console/console.c`, `userspace/tty/tty.c`; `tests/test_service_bounds.c` |
| S4 | **High** | Shipping shell maps `true`/`false`→`cmd_help` and `printf`→`cmd_echo`; fabricated `ps/mem/ipc/dmesg` and `/proc` (incl. wrong ISA string). | `shell_core.h:1809,1826`, `shell_vfs.h:374` |
| S5 | **High** | The gate tests the **dead** `shell.c`; the shipping engine `shell_core.h` has zero gate coverage. | `tools/verify.sh:14,55` |
| S6 | **Med** | `mem_server` forwards MAP/UNMAP with no ownership/caller validation. | `mem_server/v2_main.c:127-135` |
| S7 | **Med** | `vault key_release` can block forever holding the VMK frame + grant (blocking `u_recv` despite a "tick-bounded" claim). | `vault/v2_main.c:598-619` |
| S8 | **Med** | `ipc_helpers` reply matching ignores `msg_id` and permanently discards non-matching traffic; `ipc_check_flow_control` is `return 0`. | `lib/ipc_helpers.c:63-64,95-101,197-200` |
| S9 | **Med** | `vfs_server`/`sched_server`/`qrexec`/`firewall`/`adminvm` are not built/spawned; AdminVM auto-approves. | `userspace/Makefile:56`, `mkinitrd.sh:34-46` |
| S10 | **High** | **FIXED 2026-10-18 (Task 1.10 / R1.9); pin promoted to positive.** cryptblk (tid 9) did not reach its service loop in the shipped boot, making it a **dead service behind a green gate**: `crypt_get_seed` accepts only a seed reply stamped from qube 6, and vault's RANDOM arm accepts only a request stamped from qube 7, but the shipped boot placed every service in qube 0, so vault replied `R_DENY` and cryptblk parked before it could receive. The boot now assigns vault qube 6 and cryptblk qube 7 (`qube_of[]`, `kernel/kboot.c`) and grants QX to the cross-qube pair, cryptblk's boot seed fetch answers the liveness ping and keeps waiting for the vault reply, and the gate asserts `LIVE: tid=9 ok` plus a `CRYPT: rw ok` round-trip. | `userspace/cryptblk/v2_main.c:383`, `userspace/vault/v2_main.c:713`, `kernel/kboot.c:126-132`; pins `tools/verify.sh` (live cryptblk + rw round-trip) |

### D. Network stack + libc

| ID | Sev | Finding | Evidence |
|----|-----|---------|----------|
| N1 | **Critical** | **FIXED 2026-10-27 (R3.2).** `malloc` integer overflow for huge `n` returned an undersized block (heap overflow), and the K&R free list had no locking despite real threads. `malloc` now rejects sizes whose header arithmetic wraps (and `sbrk` byte counts beyond `INTPTR_MAX`), and every free-list/aligned-registry mutation runs under an atomic spinlock (critical sections allocate nothing, so it cannot self-deadlock). Pins: `malloc(SIZE_MAX…)` returns NULL/ENOMEM and a four-thread malloc/free/realloc stress (removing the lock segfaults it). | `userspace/libc/src/stdlib.c`; `tests/test_libc.c` |
| N2 | **High** | **FIXED 2026-10-27 (R3.6).** The socket-seam TCP checksum was computed over the Ethernet wire length (from `len`) while IP total length was used in the demux path. Ethernet pads short frames to 60 bytes, and wire length changes the pseudo-header length, so every padded frame — bare ACKs are 14+20+20 = 54 on the wire — failed the seam checksum and was silently dropped (the TIME_WAIT duplicate-ACK path also misread padding as payload). `tcp_seg_len()` derives the segment length from the IP total-length field (validated against the TCP header); both the `tcp.h` input leg and `net_sock_tw_ack` checksum and payload arithmetic use it. Pin: a 60-byte-padded duplicate FIN-ACK re-ACKs; reverting both sites to wire length makes the test fail. | `userspace/net/tcp.h`, `userspace/net/sock.c`; `tests/test_tcp.c` |
| N3 | **High** | **FIXED 2026-10-27 (R3.3).** `errno` was one global while the libc provides real threads. `errno` is now the standard macro over `__errno_location()`, which maps the calling thread's id to a bounded cell (64 slots, atomic lock, no allocation); pthread exit paths release the cell so a reused tid starts at 0 and dead threads do not fill the table. Pin: four host threads see distinct cells, keep their own values across a yield, and do not disturb main's errno. | `userspace/libc/include/errno.h`, `userspace/libc/src/errno.c`, `userspace/libc/src/pthread.c`; `tests/test_libc.c` |
| N4 | **High** | **FIXED 2026-10-27 (R3.4).** Detached threads never released their slot, so the 16-entry table permanently returned EAGAIN once filled; mmap'd stacks were never unmapped. `ml_reap()` now runs on create/detach, `wait4(WNOHANG)`-reaps each exited detached clone child, `munmap`s its stack (user-supplied `stackaddr` stacks are not owned and are left alone), and clears the slot. Host-sim creates request host detach for `PTHREAD_CREATE_DETACHED`, explicit detach does the same, and `ml_reap()` clears exited host slots. Join/tryjoin unmap and clear too. The host `pthread_join` path also had an unbalanced lock that deadlocked the second join; the redundant mirror block is gone. Pin: 16 detached threads exit, then the 17th create succeeds and joins; HEAD fails with EAGAIN at that create. | `userspace/libc/src/pthread.c`; `tests/test_pthread_detach.c` |
| N5 | **High** | **FIXED 2026-10-27 (R3.5).** `__ml_num` discarded `prec` (`(void)prec`) and ignored the `#` flag, so `%.4d`, `%.0d`, `%#x`, `%#o` and their width/zero-pad interactions produced wrong output. The integer emitter now applies precision as a minimum digit count (with `%.0d` of 0 printing nothing), raises octal precision for `#` so the first digit is 0, emits `0x`/`0X` for nonzero hex, and disables the `0` flag whenever a precision is given. Pins in `test_libc`: `0042`, `[]`, `[     ]`, `%08.3d` → spaces, `%+05d` → `+0042`, `%#08x` → `0x00002a`, `%#8.4x` → `  0x002a`, `%.3x %#.3o %#.2o`. Before the fix eight of these assertions fail. | `userspace/libc/src/stdio.c`; `tests/test_libc.c` |
| N6 | **Med** | **FIXED 2026-10-27 (R3.7).** The UDP builder wrote `IP_TTL_DEFAULT` into the IP flags byte (offset 20) and a hardcoded 64 into the TTL byte (offset 22). `ip_put_meta()` now emits total length (16-17), flags/fragment (20-21 = 0x4000, DF), TTL (22) and protocol (23) at their correct offsets; the UDP builder uses it. Pin: a helper vector with TTL 42 asserts byte 20 = 0x40, byte 22 = 42; the old layout fails at byte 20. | `userspace/net/ip.h`, `userspace/net/stack.c`; `tests/test_net_stack.c` |
| N7 | **Med** | `rename` is copy-then-truncate (not atomic; partial destination on failure). | `userspace/libc/src/stdio.c:1488-1506` |
| N8 | **Med** | **FIXED 2026-10-27 (R3.2).** `realloc` mishandled aligned allocations: it read a header out of alignment slack, and `posix_memalign` could return an address inside the raw header (`a == raw` for 16-byte alignment, `raw+8` for 8). The aligned registry now records the raw base and alignment; `realloc` translates to the raw base, copies only the usable capacity, and rebuilds with the same alignment; aligned addresses start at or after the payload, and the allocation reserves header + alignment slack. Pin: aligned grow/shrink keeps 64/16/8 alignment and contents. | `userspace/libc/src/stdlib.c`; `tests/test_libc.c` |
| N9 | **Med** | `strtok`/`strsignal`/`realpath` use globals under threads; ARP seeds the gateway with our own MAC; UDP zero-checksum rejected. | `libc/src/string.c:197`, `net/arp_cache.c:122`, `net/stack.c:427` |

### E. Verification / build / docs

| ID | Sev | Finding | Evidence |
|----|-----|---------|----------|
| V1 | **Critical** | 33 of 35 host tests cannot fail the gate (`cmd && run \|\| echo "FAIL"` returns 0); kernel/Isabelle failures also reach `exit 0`. | `tools/verify.sh:12-57,241-260` |
| V2 | **Critical** | A failed kernel build leaves the stale `moonlight.elf`, which the QEMU stage then boots and passes. | `tools/verify.sh:59,136-143,153` |
| V3 | **High** | The QEMU smoke proves strings appeared: `grep -q "NP"` is unanchored; "Services … up" prints unconditionally; "[spawn] X ELF ok" proves load, not run. | `tools/verify.sh:211`, `kernel/kboot.c:133` |
| V4 | **High** | The "production gate" is a line-count check that omits 6 linked kernel TUs. | `tools/verify.sh:60-67` |
| V5 | **High** | Isabelle model constants drifted from C (threads 8 vs 11; queue 16 vs 32; frames 8 vs 128; slots 16 vs 64) and there is no refinement link. | `V2_A.thy:15-16`, `V2_C.thy:15`, `V2_D.thy:19-23` vs `kernel/caps.h:57-64`, `ipc.h:21` |
| V6 | **High** | `initrd_data.c` is tracked but regenerated by no Makefile → stale-payload risk. | `tools/mkinitrd.sh` unreferenced |
| V7 | **High** | Docs drift: `ARCHITECTURE.md` lists ~60 markers that no longer exist; `BUILD.md` initrd order is wrong; `TCP_DESIGN.md`/`PHASE2_PRODUCTION_PLAN.md` cite non-existent `net/tcp.c`. | `docs/ARCHITECTURE.md:411-431`, `docs/BUILD.md:39`, `docs/TCP_DESIGN.md:31` |
| V8 | **Med** | 11 real tests are ungated (`test_tcp`, `test_elf`, `test_frames`, `test_qube_destroy_auth`, …); 4 ungated tests include the deleted `kernel/include/` (unbuildable rot); a committed x86-64 binary `test_v2ipc` sits in the tree. | — |

---

## Requirements

### Phase 0 — Trustworthy gate (keystone)
- **R0.1** `verify.sh` MUST exit non-zero if any host test fails.
- **R0.2** `verify.sh` MUST exit non-zero if the kernel build or Isabelle build fails.
- **R0.3** `verify.sh` MUST gate the shipping shell engine (`shell_core.h`) and the 11 ungated real tests; it MUST NOT rely on the dead `shell.c`.
- **R0.4** QEMU markers MUST be exact-line anchored, and "Services … up" MUST print only if every spawn succeeded.
- **R0.5** The gate MUST prove at least one live IPC round-trip per IPC-serving service. Delivered: mem_server (2), console (3), tty (4), vault (8) and cryptblk (9) answer a boot MSG_PING with MSG_PONG. gui (10) is excluded by design — it is a driver with no receive loop, covered by its `GUI:` readiness markers. cryptblk's pin is a positive assertion as of Task 1.10 (it no longer parks); the boot seed fetch answers a stray ping and keeps waiting for the vault reply, so the marker is deterministic.
- **R0.6** `initrd_data.c` MUST be regenerated from the current ELFs before the kernel build, and the gate MUST fail if it is stale.
- **R0.7** The gate MUST delete kernel build artifacts before building (no stale-ELF pass).

### Phase 1 — Isolation & memory safety
- **R1.1** Each thread MUST have a private stack; no shared writable region between threads. (K1)
- **R1.2** Each device owner MUST map only its own device's registers. (K2)
- **R1.3** Thread teardown MUST clear device leaves, unbind IRQ routes, and disable the PLIC line. (D1)
- **R1.4** No driver may program a device with an arbitrary physical address; implement a validated/bounce window, or document the limitation and delete the IOMMU claims. (K3)
- **R1.5** Fatal faults MUST reclaim the thread's frames and caps. (K6)
- **R1.6** `SPAWN` slot reuse MUST reclaim cap-referenced frames. (K7)
- **R1.7** `FORK` MUST map the child stack and resume at the correct `sepc`. (K5)
- **R1.8** `V2_INV_ELF_CHECK` MUST validate the user pointer before dereference. (K4)
- **R1.9** The shipped boot MUST place each service in the qube its boot handoff requires (or the handoffs MUST use the shipped qube assignment), so cryptblk reaches its service loop; once it does, the gate's `LIVE: tid=9 ok` inverse pin MUST be promoted to a positive assertion. (S10) — **Satisfied 2026-10-18 (Task 1.10):** `qube_of[8]=6`/`qube_of[9]=7` with QX granted to tids 1/8/9 (`kernel/kboot.c`); the pin is positive and a `CRYPT: rw ok` functional pin was added to close the message-ordering hole.

### Phase 2 — Security model
- **R2.1** A QX capability MUST be mintable so cross-qube IPC is possible.
- **R2.2** The qube gate MUST apply to queued sends, not only handoff.
- **R2.3** A denied message MUST be dropped so the endpoint recovers.
- **R2.4** `sys_notify` MUST enforce qube policy.
- **R2.5** Circular waits MUST be detected and broken from `sched_tick`. (K8) — **Satisfied 2026-10-27:** `sched_tick` runs a cycle-only scan and `halt_no_runnable` breaks a cycle before parking. The breaker withdraws one blocked sender's newest queued message, wakes it with `V2_ERR_DEADLOCK`, ends its wait edge and clears the cycle; teardown clears dead edges. Spy pins cover victim choice, fallback, message withdrawal and the acyclic-timeout distinction.
- **R2.6** IPC backpressure bits MUST not collide with the user notify namespace.

### Phase 3 — Correctness bugs
- **R3.1** The FDE KEK MUST derive from fresh CSPRNG bytes; cryptblk MUST fail closed unless the full seed arrives. (S1) — **Satisfied 2026-10-27:** vault answers RANDOM_REQ with four freshly generated DRBG words (qube 7 requester only), cryptblk rejects any reply that is not exactly four words from vault qube 6, and `test_fde_seed` pins the short-reply rejection plus boot-to-boot KEK divergence.
- **R3.2** `malloc` MUST reject overflowing sizes; the allocator MUST be thread-safe; `realloc` MUST handle aligned blocks. (N1, N8) — **Satisfied 2026-10-27:** overflow and unexpressible `sbrk` sizes fail with ENOMEM; free-list and aligned-registry mutations are serialized by an atomic spinlock (a four-thread stress without the lock segfaults); aligned `realloc` translates to the raw base, preserves the alignment, and copies only usable bytes.
- **R3.3** `errno` MUST be thread-local. (N3) — **Satisfied 2026-10-27:** `errno` expands to `*__errno_location()`; cells are keyed by thread id in a locked bounded table and released on pthread exit. A four-thread host pin (global variant fails) proves distinct cells and isolation from main.
- **R3.4** Detached threads MUST be reaped; stacks unmapped. (N4) — **Satisfied 2026-10-27:** `ml_reap()` wait4s exited detached clone children (WNOHANG), unmaps their mmap'd stacks, and clears slots; host-sim creates/detaches request host detach and reaping clears exited slots; join/tryjoin also unmap and clear. Pin: 16 detached threads exit and a 17th create/join succeeds (HEAD: EAGAIN).
- **R3.5** `vsnprintf` MUST honour integer precision and `#`. (N5) — **Satisfied 2026-10-27:** the integer emitter applies precision as a minimum digit count (`%.0d` of 0 emits nothing), `#` forces a leading octal 0 or nonzero hex `0x`/`0X`, and an explicit precision disables the `0` flag. Pins cover `%08.3d`, `%+05d`, `%#08x`, `%#8.4x`, and octal/hex precision; the pre-fix emitter fails eight assertions.
- **R3.6** The socket-seam TCP checksum MUST use IP total length. (N2) — **Satisfied 2026-10-27:** `tcp_seg_len()` validates and returns `IP total length - IP header length`; the `tcp.h` input leg and `net_sock_tw_ack` checksum and payload length use it, so Ethernet padding cannot enter the pseudo-header. Pin: padded (60-byte wire) duplicate FIN-ACK re-ACKs; the wire-length variant drops it.
- **R3.7** The UDP builder MUST place TTL in the TTL byte. (N6) — **Satisfied 2026-10-27:** `ip_put_meta()` writes total length, DF flags, TTL and protocol at offsets 16/20/22/23; the UDP builder no longer writes the TTL into the flags byte or hardcodes 64. Pin: `ip_put_meta(..., 42)` asserts byte 20 = 0x40 and byte 22 = 42 (the old layout fails).
- **R3.8** IPC message lengths MUST be bounded on every receive side (console, tty). (S2, S3) — **Satisfied 2026-10-27:** `ipc_payload_len()` clamps every untrusted payload length to the concrete struct's `data[]` capacity (console TTY_WRITE and boot log; tty console input, app write, immediate and deferred reads); the ANSI parameter count is capped at `ansi_params[8]`. `tests/test_service_bounds.c` drives both real main loops with `len=64` against 16/24-byte payloads and a 5000-parameter CSI; the pre-fix variants are ASan/UBSan failures.

### Phase 4 — Honesty & integration
- **R4.1** `true`/`false`/`printf` MUST have correct semantics. (S4)
- **R4.2** `ps/mem/ipc/dmesg`/`/proc` MUST reflect real state or report "unavailable"; the ISA string MUST be correct. (S4)
- **R4.3** Dead duplicates removed: `kernel/kernel.h`, `kernel/arch/`, `kernel/core/`, `userspace/sh/shell.c`, the 4 v1-rot tests, committed binaries. (P1)
- **R4.4** Unshipped services MUST be either wired into the OS or moved to a clearly-labelled staging area; AdminVM MUST NOT auto-approve. (S9)
- **R4.5** Docs MUST be regenerated from `verify.sh`; stale status/"COMPLETE" docs removed; non-existent paths fixed. (V7)

### Phase 5 — Process hardening
- **R5.1** Isabelle model constants MUST be bridged to the C headers in CI, or the "refined C implementation" claim retracted. (V5)
- **R5.2** CI MUST run sanitizers/static analysis on host tests and the kernel.
- **R5.3** A `CONTRIBUTING`-style quality bar MUST codify the global constraints.
- **R5.4** CI MUST build the shipped userspace ELFs on a reproducible (pinned) toolchain so §1e2's initrd-staleness check is meaningful across hosts; it currently assumes byte-identical ELFs from a deterministic local clang+lld.

---

## How much the current verification proves

Bluntly: very little, and less than the docs claim. Of 35 wired host tests, 2 can abort
the script. The kernel build is best-effort (`|| echo`, `| tail`, `exit 0`). The QEMU smoke
proves a booted binary printed some strings, one of which (`NP`) is a substring match and
one of which ("Services … up") is unconditional; the only functional liveness evidence is
a single `send tcb=1 -> 4` line. The Isabelle session proves real theorems about a model
whose constants differ from the kernel by 2–16×, with no refinement link. The "production
gate" counts lines. Net: a smoke + format checker with advisory tests.
