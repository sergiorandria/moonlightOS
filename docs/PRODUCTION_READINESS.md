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

> **Status update (2026-10-27).** This file preserves the 2026-10-16 review; rows
> marked **FIXED** were re-verified against the code and the gate. The gate now
> exits non-zero on any host-test, build or QEMU-marker failure (R0.1–R0.7), and
> the Phase 1 isolation/reclaim work is implemented with pins (R1.1–R1.9). The
> kernel/device Critical/High findings K1–K8 and D1/D3 are closed; the remaining
> open findings are D5–D6, V7, and the
> R4.5/R5.3/R5.4 process items.
>
> **Status update (2026-11-05).** K13, S6, N7 and N9 are closed. The inert
> `ipc_priority`/`ipc_flow_control` modules were deleted rather than wired
> (the priority helper rewrote user payload words); `mem_server` now only
> answers the liveness probe instead of forwarding INVOKE ops that act on
> its own VSpace; `rename` is one `renameat2` syscall; `strtok` state is
> per-thread, `strsignal`/`realpath` no longer use process-global buffers,
> the ARP gateway has its own MAC, and RFC 768 zero-checksum datagrams are
> accepted. Pins: `test_ipc_production`, `test_net_stack`,
> `test_libc`, `host-x86_64-demo`.
>
> **Status update (2026-11-06).** V5/R5.1 is closed: the model bounds now
> match the C headers (`max_threads` 11, `max_ipc_q` 32, `max_frames` 128,
> `max_slots` 64), `init_dstate` installs `min max_frames max_slots` roots
> exactly like `v2_caps_init`, and the gate's `[2a/4]` text check fails on
> any drift between the eleven Isabelle constants and their `#define`s.
> Both capacities have since grown (`NTHREADS` 20, `V2_FRAMES_MAX` 256); the
> same check keeps the model and the C headers equal at the current values.
> This does **not** prove full refinement; it removes the constant drift
> that made the "refined C implementation" wording false.
>
> **Status update (2026-11-06).** K9 is closed: the S-mode trap stack is
> page-aligned in its own `NOLOAD` section, and the page immediately below
> it is reserved by the linker and left unmapped in `l0_k`, so an overflow
> faults instead of corrupting adjacent `.bss`. The QEMU gate asserts
> `K9: trap guard unmapped`. The `.trap_stack` output section is `NOLOAD`
> specifically to keep the ELF at 360 KB (a PROGBITS section after the
> NOBITS `.bss` padded the file to 688 KB).
>
> **Status update (2026-12-14).** D5 and D6 below are closed: the display
> server — not the kernel — assigns BAR0/BAR2 and programs the VBE mode,
> fail-closed before any LFB write (D5); the kernel maps exactly the
> display function's one ECAM config page, the VBE page, and 469 LFB
> pages into tid 10 only, with no S-mode alias (D6). The V7 instances
> found in `docs/BUILD.md` (initrd order, `Services:` marker),
> `userspace/STAGING.md` (`net` shipped since initrd 6; capacities are
> 20, not 11) and this file were corrected the same day; V7 stays open
> as a standing docs-truth rule, enforced per change by CONTRIBUTING.
> R5.4 closed 2026-12-14: CI runners are pinned to `ubuntu-24.04`
> (no floating `ubuntu-latest`), clang/lld are installed from
> `apt.llvm.org` `llvm-toolchain-noble-23` and put first on `PATH`,
> QEMU comes from the pinned runner image, and all four versions are
> printed in the log. §1e2 now compares against the same LLVM major as
> the dev reference; minor-version drift within 23 is still visible in
> the log rather than silently assumed away.
>
> **Status update (2026-11-04).** R4.2 is closed: `ps`, `mem`, `ipc` and
> `dmesg` no longer print fabricated tables. The kernel exposes one
> read-only, versioned snapshot through `V2_INV_SYSINFO` (init-only), the
> shell renders it, and the ABI is pinned in `tests/test_abi_sync.c` with an
> end-to-end `SYSINFO: ok` QEMU marker. The console now mirrors its active
> TTY stream to the UART, UART0 RX is wired into the GUI input path, and the
> GUI accepts three-word `SCROLL`/`CURSOR` render RPCs (the display-scroll
> defect: they were dropped while four-word `PUTS`/`FILL` worked).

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

- **P1 — Duplicated parallel copies (fixed).** The original dead copies
  (`kernel/kernel.h`, `kernel/arch/`, `userspace/sh/shell.c`) and the last
  second PLIC implementation (`userspace/drivers/plic.c`) are gone; the kernel
  `irq.c` is the only live PLIC owner.
- **P2 — Claims not enforced.** Comments/docs assert properties the code lacks
  (`vm.c:117-140` "Exclusivity asserted at boot"; `kernel/user.c:10-12` "share no writable
  memory"; `V2_C.thy:15` "matches `V2_IPC_Q`").
- **P3 — Facades of correctness (fixed).** `true`/`false`/`printf` have real
  semantics, "Services … up" is conditional, and `ps`/`mem`/`ipc`/`dmesg` now
  read the real kernel snapshot (`V2_INV_SYSINFO`) or say "unavailable" in the
  host-sim build instead of inventing tables (R4.2).
- **P4 — Real work parked behind "not built."** `vfs_server`, `sched_server`,
  `qrexec_server`, `firewall`, `adminvm` are compiled on demand but never shipped.
  In the shell, `ls/cat/write/rm` operate on the VFS; `kill`/`nice` fail with an
  explicit "unsupported by the V2 UABI" message instead of pretending success.
- **P5 — A gate that cannot fail (fixed).** The 2026-10-16 gate wrapped host tests in
  `cmd || echo "FAIL"` and let broken builds reach `exit 0`; `tools/verify.sh` now
  aggregates failures and exits non-zero (R0.1–R0.7).

---

## Findings

### A. Kernel core

| ID | Sev | Finding | Evidence |
|----|-----|---------|----------|
| K1 | **Critical** | **FIXED 2026-10-27 (R1.1).** Threads shared one writable `.udata` megapage, so any service could read/write another's stack. Stacks now live in the boot-built per-thread windows (`stack_layout.h`); `vm.c` maps only tid `t`'s registered pages into `l0_stack[t]`, and `.udata` is mapped into no thread. Pins: `test_stack_isolation`; QEMU `XREAD: tid=0 stack base ok`, `XREAD: ustack layout ok`, and the cross-thread fault markers. | `kernel/vm.c`, `kernel/stack_layout.h`, `kernel/linker.ld`; `tests/test_stack_isolation.c` |
| K2 | **Critical** | **FIXED 2026-10-27 (R1.2).** Every driver mapped the same 8 virtio transports. `vm_wire_device_leaves()` now installs only the discovered transport page for its owner (net→tid 6, blk→9, rng→8), and the GUI's fixed LFB/ECAM leaves exist only in tid 10's tables. Pins: `test_dev_leaves`; QEMU `DEVMMIO: owner pages distinct` (an ALIAS marker fails the gate). | `kernel/vm.c`, `kernel/dev_leaves.h`; `tests/test_dev_leaves.c` |
| K3 | **High** | **FIXED 2026-10-27 (R1.4).** The IOMMU API was declared but implemented nowhere, and cryptblk programmed raw physical addresses. `kernel/dma_window.{h,c}` now validates/translates descriptors inside a kernel-owned window; cryptblk submits them with `V2_INV_DMA_SUBMIT` and never supplies a device address. Pin: `test_dma_window` (plus the QEMU DMA round-trip). | `kernel/dma_window.{h,c}`, `userspace/cryptblk/v2_main.c`; `tests/test_dma_window.c` |
| K4 | **High** | **FIXED 2026-10-27 (R1.8).** `V2_INV_ELF_CHECK` dereferenced an unvalidated user pointer. `v2_elf_check_args()` validates the phdr pointer/count in the caller's VSpace before `v2_elf_ok()` reads it; failures are `V2_ERR_INVALID`. Pin: `test_elf` (bad pointer/count vectors). | `kernel/syscall_proc.c`, `kernel/elf.h`; `tests/test_elf.c` |
| K5 | **High** | **FIXED 2026-10-27 (R1.7).** `FORK` mapped no child stack and resumed at `parent+8`, skipping an instruction. The child gets its own stack via `u_sp[child]` and resumes at the parent's post-`ecall` `sepc` verbatim. Pin: `test_fork_resume` (child stack + exact resume PC). | `kernel/syscall_proc.c`; `tests/test_fork_resume.c` |
| K6 | **High** | **FIXED 2026-10-27 (R1.5).** Fatal faults only parked the offender, leaking its frames/caps until slot reuse. The fault path now calls `v2_tid_reclaim()` (the same teardown QDESTROY uses), leaving the slot `T_DEAD`/reusable; `sys_park(1)` also exits to `T_DEAD`, and SPAWN/FORK reuse reclaim the previous life. Pin: `test_qube_destroy_auth` drives reclaim directly (frames + caps + routes + PLIC). | `kernel/syscall.c`, `kernel/syscall_qube.c`, `kernel/syscall_ipc.c`; `tests/test_qube_destroy_auth.c` |
| K7 | **High** | **FIXED 2026-10-27 (R1.6).** SPAWN's reuse snapshot read only `caps.vm`, then wiped `caps.caps`, so a cap-only frame leaked. Both SPAWN and FORK now snapshot mappings and non-root caps, and teardown shared frames only on the dying slot's side. Pin: `test_spawn_reuse` (cap-only frame reclaimed; root cap not). | `kernel/syscall_proc.c`; `tests/test_spawn_reuse.c` |
| K8 | **High** | **FIXED 2026-10-27 (R2.5).** Deadlock detection was linked but inert: `ipc_deadlock_check()` had no caller and `halt_no_runnable` parked forever. The scheduler now runs a cycle-only scan from `sched_tick` and, on the all-blocked halt path, breaks a detected cycle before parking: the first blocked sender whose newest queued message can be withdrawn is released with `V2_ERR_DEADLOCK` (the message is removed with `v2_q_drop_last`, so the peer queue stays consistent), its wait edge ends, and the cycle state clears. Thread teardown also drops its wait edges, and boot initializes the graph. Pin: `test_ipc_production` spies on the resolver (exactly one wake, right endpoint/sender, fallback to the next member, no effects without a cycle) and pins that the cycle-only check ignores a long acyclic wait; an inert breaker fails the test. | `kernel/ipc_deadlock.c/.h`, `kernel/ipc.h`, `kernel/sched.c`, `kernel/syscall_qube.c`, `kernel/kboot.c`; `tests/test_ipc_production.c` |
| K9 | **Med** | **FIXED 2026-11-06.** The 4 KB `trap_stack` is page-aligned in its own `NOLOAD` section (sched.c), and the linker reserves `_trap_guard`, one page directly below it. `pagetable_init()` clears that page's kernel-image leaf before arming `satp`, so a downward overflow takes a fault instead of silently overwriting `.bss`; a layout drift prints `K9: trap guard layout BAD` instead of clearing an arbitrary entry. Pin: the QEMU gate requires `K9: trap guard unmapped`. | `kernel/linker.ld`, `kernel/sched.c`, `kernel/vm.c`; `tools/verify.sh` |
| K10 | **Med** | **FIXED 2026-10-27.** `V2_INV_ELF_MAP` narrowed the entry point through `(int)`, sign-extending VAs ≥ `0x80000000`; it now returns the `uint64_t` entry unchanged. Pin: `test_spawn_reuse` asks for `0x80800010`; the cast fails the assertion. | `kernel/syscall_proc.c`; `tests/test_spawn_reuse.c` |
| K11 | **Med** | **FIXED 2026-10-27.** Monitoring accepted subsystem ids up to the 16-entry capacity while only the 10 enum ids exist, and the report indexed a 10-name table with 10..15. Every entry point now validates against `KERNEL_SUBSYS_MAX`, the report loop is enum-bounded, and a static assert ties the name table to it. Pin: `test_ipc_production` records id 10, asserts it is not counted, and prints; the old code is an ASan stack-buffer-overflow. | `kernel/kernel_monitor.c`; `tests/test_ipc_production.c` |
| K12 | **Med** | **FIXED 2026-10-27.** `v2_real_write/read` had no `len` bound despite a comment asserting `len <= V2_WORD_BYTES`, so an overlong length walked past the 4 KB frame. Both directions now go through `v2_frame_copy_bytes()`, which refuses more than one frame (and a null pointer). Pin: `test_frame_copy` exercises the bound, the exact-frame limit and null pointers; an unguarded loop copies past the buffer. | `kernel/frame_copy.h`, `kernel/vm.c`; `tests/test_frame_copy.c` |
| K13 | **Med** | **FIXED 2026-11-05.** Both modules were linked but never consulted on the SEND/RECV path, and `ipc_priority_set_meta` overwrote bits 60-63 of user word 0. They were deleted (`kernel/Makefile`, `sched_tick` call, and the host test links) instead of adding unused policy to the hot path; the queue ABI and deadlock policy remain. Pin: `test_ipc_production` builds against the surviving `ipc_deadlock.c` + `kernel_monitor.c` only. | deleted `kernel/ipc_priority.{c,h}`, `kernel/ipc_flow_control.{c,h}`; `tests/test_ipc_production.c`, `tools/verify.sh` |
| K14 | **Med** | **FIXED 2026-10-27 (R4.3).** The stale parallel header `kernel/kernel.h` (conflicting `uctx_t`, phantom API) was removed; `kinternal.h` is the single TCB definition. | — |
| K15 | **High** | **FIXED 2026-12-25.** No service supervision: a faulted boot service stayed dead and dependents parked forever. Stateless services (mem tid 2, console 3, tty 4, net 6, gui 10) now respawn from their initrd image on fatal fault or deliberate exit, budget 5 per tid (`kernel/supervise.h`, `elf_loader_respawn`); vault/cryptblk (key material) and plain PARK (deliberate fail-closed wedge) are never respawned. Pin: `test_supervise`. | `kernel/supervise.h`, `kernel/elf_loader.c`, `kernel/syscall.c`, `kernel/syscall_ipc.c`; `tests/test_supervise.c` |
| K16 | **High** | **FIXED 2026-12-25.** rdtime frequency hardcoded to QEMU's 10 MHz (`TICK_DELTA` + every service deadline); DTB was saved and never parsed. `kernel/timebase.c` parses `timebase-frequency` from the DTB pre-MMU (bounded FDT walk, 10 MHz fallback); scheduler tick = 100 ms of rdtime at any hz; services scale budgets via `V2_INV_TIMEBASE` (22) + `u_tick_hz()`. Pins: QEMU `TIMEBASE: 10000000 Hz` (QEMU virt DTB), net/vault/cryptblk timeouts derive from the cached hz. | `kernel/timebase.c`, `kernel/kinternal.h`, `kernel/syscall_info.c`, `userspace/include/services/v2_uabi.h` |
| K18 | **Med** | **FIXED 2026-12-25.** Genuine deadlock parked the hart in `wfi` forever, indistinguishable from idle. Non-idle halt now arms a 5 s timer; `sched_tick`'s halt guard retries deadlock-break per expiry and cold-resets via SRST (`v2_machine_reset`) after 3 strikes. Idle park unchanged. | `kernel/sched.c`, `kernel/power.c` |
| K19 | **Med** | **FIXED 2026-12-25.** No kernel log ring: fault/deadlock history existed only on the live serial console and `dmesg` said unavailable. `sbi_putchar` now retains every byte in an 8 KiB ring (`kernel/console.c`); `V2_INV_KLOG` (23, tid1) drains it and shell `dmesg` prints it (host-sim fallback kept). QEMU-verified live. | `kernel/console.c`, `kernel/syscall_info.c`, `userspace/sh/shell_core.h` |
| K17 | **High** | **FIXED (workflow) 2026-12-25.** `cheri.yml` searched the cheribuild *clone* (`/tmp/cheribuild`) for clang, but cheribuild installs under `~/cheri/output` by default — the check could never pass and runs piled up to the 360-min cap. Explicit `--source-root/--output-root /tmp/cheri-work`, `find` there, `timeout-minutes: 330`, concurrency cancel-in-progress. Second layer found 2026-12-25: `sdk/bin/clang` is a symlink to `clang-17`, so `find -type f` matched nothing after a successful build; finds now accept symlinks and prefer the known path. **Completed 2026-12-26:** run 51848199689 green end-to-end (LLVM build 4582 s, CHERI clang 17.0.0 `7e12287`, check + kernel build + artifact verify). Caveat: the kernel compiles with CHERI clang under stock `-march=rv64imac` flags; purecap codegen/boot on CHERI hardware is still unexercised (the `__CHERI_PURE_CAPABILITY__` MMIO path in `kernel/irq.c` remains a placeholder cast). | `.github/workflows/cheri.yml` |

### B. Kernel device/driver

| ID | Sev | Finding | Evidence |
|----|-----|---------|----------|
| D1 | **High** | **FIXED 2026-10-27 (R1.3).** Teardown leaked MMIO authority and IRQ ownership. `v2_tid_reclaim()` now clears the tid's device leaves, calls `irq_release_tid()` (unbind each route the tid owns), and disables the PLIC line; a rejected QDESTROY revokes nothing. Pin: `test_qube_destroy_auth` asserts each dying tid's route/line/leaves are released and the survivor's are untouched. | `kernel/syscall_qube.c`, `kernel/irq.c`, `kernel/dev_leaves.h`; `tests/test_qube_destroy_auth.c` |
| D2 | **High** | **FIXED 2026-11-04 (R4.3).** The second PLIC claim/complete copy (`userspace/drivers/plic.c`) is gone from the tree and from the `drivers` compile list; `kernel/irq.c` is the only live owner. The host `test_irq` suite drives the kernel model. | `userspace/drivers/`, `userspace/Makefile` (DRIVERS); `tests/test_irq.c` |
| D3 | **High** | **FIXED 2026-10-27 (R4.3).** The unbuilt, divergent `kernel/arch/` tree (stale `NTHREADS`) was removed; `kernel/Makefile` builds only the live `SRC_C`/`SRC_S` set. | — |
| D4 | **Med** | **FIXED 2026-10-27.** `irq_bind()` accepted any kind/tid pair and a zero wake badge, and discovery discarded failures. Wake routes now require a live owner and non-zero badge; production discovery uses `irq_bind_service()`, which derives the owner from the class (NET→6, BLK→9, INPUT→10, STUB→none); `device.c` reports rejected binds. Pin: `test_irq` (class mapping, unknown kind, zero badge, out-of-range tid); a NET arm returning tid 0 fails. | `kernel/irq.c`, `kernel/irq.h`, `kernel/blk_hal.h`, `kernel/device.c`; `tests/test_irq.c` |
| D5 | **Med** | **FIXED (S4a).** The display server assigns BAR0/BAR2 and programs the VBE mode in userspace, fail-closed before any LFB write; the kernel holds no PCI enumeration or pixel code. | `userspace/gui/gui_hw.c` (`gui_bind_display`), `kernel/device.c` header, `kernel/vm.c:140-144` |
| D6 | **Med** | **FIXED (S4a).** Only the display function's ECAM config page (bus 0, dev 1, fn 0) and the VBE page are mapped, plus exactly 469 LFB pages (800×600×32) — all tid‑10‑only, no S-mode alias. | `kernel/vm.c:150-165` (`l0_guiecam`, `GUI_LFB_PAGES`) |
| D7 | **Med** | **FIXED 2026-10-27.** The kernel's virtio-mmio handshake now offers `VIRTIO_F_VERSION_1` (bit 32) instead of zero features and refuses a device that does not offer it; `v2_dma_negotiate_features` is host-tested and the old zero-features policy fails `test_dma_window`. | `kernel/dma_window.c`, `kernel/dma_window.h`; `tests/test_dma_window.c` |

### C. Userspace services

| ID | Sev | Finding | Evidence |
|----|-----|---------|----------|
| S1 | **Critical** | **FIXED 2026-10-27 (R3.1).** The FDE root key was publicly derivable: cryptblk requested a 4-word seed but the vault replied 1 word (`R_OK`), so 3 seed words stayed as the request constants (`0x9e4b,0,0`) and the KEK was a fixed function of the plaintext on-disk salt. The vault now reseeds its production DRBG from the virtio-rng sample and replies with four fresh words; cryptblk accepts the reply only when it is exactly 4 words from vault qube 6 (truncation/foreign qube fail closed) and expands all 32 bytes into the seed. Pins: `tests/test_fde_seed.c` (short reply rejected; two reseeds derive different KEKs) and the QEMU marker `CRYPT: seed 4w`. | `userspace/vault/v2_main.c` RANDOM arm, `userspace/cryptblk/v2_main.c` `crypt_get_seed`, `userspace/include/services/seed_handoff.h`; pins `tools/verify.sh` |
| S2 | **High** | **FIXED 2026-10-27 (R3.8).** The ANSI parser incremented `ansi_param_count` once per `;`, unbounded, then the SGR (`m`) loop read `ansi_params[count]` past the 8-entry array. The count is now capped at the last usable slot (`CONSOLE_ANSI_MAX_PARAMS - 1`), the terminating command's parameter count is clamped to the array capacity, and excess parameters are dropped (terminal-safe). Pin: `test_service_bounds` feeds a 5000-parameter CSI; reverting the cap makes UBSan report `index 8 out of bounds for 'uint32_t [8]'`. | `userspace/console/console.c`, `userspace/console/console.h`; `tests/test_service_bounds.c` |
| S3 | **High** | **FIXED 2026-10-27 (R3.8).** Console/TTY copied and iterated the sender's `len`/`max_len` without checking it against the concrete 16/24-byte payload, so a peer could read past the 32-byte inline message (TTY write, boot log, console input, app write) or overflow the 16-byte read-response `data[]`. `ipc_payload_len(len, capacity)` now clamps every receive-side length to `sizeof(msg->data)` (console TTY_WRITE/boot log; tty input/app write/immediate reads/deferred-reader store). Pins: scripted IPC with `len=64`/`max_len=64`; without the clamps ASan reports a console stack read overflow, a tty input read overflow, and a read-response stack write overflow. | `userspace/include/services/ipc_protocol.h`, `userspace/console/console.c`, `userspace/tty/tty.c`; `tests/test_service_bounds.c` |
| S4 | **High** | **FIXED 2026-11-04 (R4.1, R4.2).** `true`/`false` return 0/1, `printf` is a real formatter, and `ps`/`mem`/`ipc` read a real init-only kernel snapshot (`V2_INV_SYSINFO`) instead of fabricated tables. `dmesg` reports that the kernel log ring is unavailable rather than inventing timestamps. Layout is pinned by `tests/test_abi_sync.c`; the QEMU gate requires `SYSINFO: ok`. | `kernel/syscall_info.c`, `kernel/sysinfo.h`, `userspace/include/services/sysinfo.h`, `userspace/sh/shell_tty.c`, `userspace/sh/shell_core.h`; pins `tests/test_abi_sync.c`, `tools/verify.sh` |
| S5 | **High** | **FIXED 2026-10-27 (R0.3).** The gate now covers the shipping engine: `test_moonsh_busybox` includes `shell_core.h` and `test_shell_feed` ports the feed KATs; the dead `userspace/sh/shell.c` is gone. | `tools/verify.sh:240-241,423-424`; `tests/test_moonsh_busybox.c`, `tests/test_shell_feed.c` |
| S6 | **Med** | **FIXED 2026-11-05.** `mem_server` no longer forwards ALLOC/MAP/UNMAP. `V2_INVOKE` always acts on the calling thread (`cur`), so a forwarded request would mutate mem_server's own VSpace, never the requester's; the arms also skipped caller/ownership checks. The shipped service and its in-kernel spawn fallback now answer `MSG_PING` and refuse everything else with `-1`. A real memory service needs explicit capability transfer, which this ABI does not expose. | `userspace/mem_server/v2_main.c`, `kernel/user.c`; QEMU `MEM-SRV` / `LIVE: tid=2 ok` |
| S7 | **Med** | **FIXED 2026-10-27.** `vault key_release` waited for cryptblk's ack while holding the VMK frame and grant; expiry now falls through to the same wipe/unmap/revoke path (the four VMK words are zeroed before the caps are dropped), so a lost ack cannot wedge the service holding key material. | `userspace/vault/v2_main.c:547-575` |
| S8 | **Med** | **FIXED 2026-10-27.** `ipc_send_sync` now matches replies on the low-level `sender_tcb` plus the echoed `msg_id` (0 is accepted for services that do not echo, as are zero-word replies); non-matching traffic is kept in a bounded 16-entry per-owner stash that `ipc_recv` drains instead of being discarded. `ipc_recv` also returns the length-bounded byte count rather than a fixed 32. `ipc_check_flow_control` was `return 0`; it now reports the one overflow event userspace can observe without a new ABI — a SEND/ASEND that returned `V2_ERR_OVERFLOW` — as a read-to-clear latch. The kernel's own 50%-queue notify bit is still unreadable without blocking; that is a deliberate ABI omission (no user-visible flow-control interface), not a helper stub. Pins: `test_ipc_helpers` (matching, zero-id compat, stash drain/eviction, overflow latch and clear), `test_vfs_ipc`. | `userspace/lib/ipc_helpers.c`, `userspace/include/services/ipc_helpers.h`; `tests/test_ipc_helpers.c` |
| S9 | **Med** | **FIXED 2026-11-08 (R4.4).** The unshipped services (`vfs_server`, `sched_server`, `qrexec_server`, `firewall`, `net`, `adminvm`) are now explicitly labelled staged in `userspace/STAGING.md` and in each source header; none is in `make -C userspace all` or `mkinitrd.sh`, and `vfs_server`/`sched_server` keep their host tests. `adminvm` no longer auto-approves: with no GETC in the V2 UABI it sends `T_DECIDE` byte 0 (deny), matching the fail-closed rule. | `userspace/STAGING.md`, `userspace/adminvm/v2_main.c`, staged service headers |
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
| N7 | **Med** | **FIXED 2026-11-05.** `rename()` is one `renameat2` syscall (`LX_SYS_renameat2` 276, translated to x86_64 316 on the host backend) instead of open/truncate/copy/unlink. The old path truncated the destination before the copy completed, so a failure left a partial file and readers could observe it. Pin: `host-x86_64-demo` renames a file, asserts the source is gone and the destination still has its 11 bytes. On the rv64 target the kernel has no Linux-ABI syscall layer, so `rename` returns `ENOSYS` rather than pretending to be atomic. | `userspace/libc/src/stdio.c`, `userspace/abi/linux_abi.h`, `userspace/libc/src/host_x86_64.c`; `userspace/example/linux_demo.c` |
| N8 | **Med** | **FIXED 2026-10-27 (R3.2).** `realloc` mishandled aligned allocations: it read a header out of alignment slack, and `posix_memalign` could return an address inside the raw header (`a == raw` for 16-byte alignment, `raw+8` for 8). The aligned registry now records the raw base and alignment; `realloc` translates to the raw base, copies only the usable capacity, and rebuilds with the same alignment; aligned addresses start at or after the payload, and the allocation reserves header + alignment slack. Pin: aligned grow/shrink keeps 64/16/8 alignment and contents. | `userspace/libc/src/stdlib.c`; `tests/test_libc.c` |
| N9 | **Med** | **FIXED 2026-11-05.** `strtok` uses a per-thread pointer cell in the existing errno slot table, `strsignal` returns static const strings (no shared buffer), and `realpath(NULL)` returns a caller-owned `malloc` block. `NET_MAC_GW` (52:55:0a:00:02:02) seeds the ARP gateway instead of our own MAC, and RX accepts a zero UDP checksum per RFC 768 (the TX path maps a computed zero to 0xFFFF). Pins: `test_net_stack` (distinct gateway MAC, zero-checksum datagram delivered), `test_libc` (`strsignal`), `host-x86_64-demo`. | `userspace/libc/src/errno.c`, `string.c`, `stdlib.c`, `userspace/net/arp_cache.c`, `stack.c`; `tests/test_net_stack.c` |

### E. Verification / build / docs

| ID | Sev | Finding | Evidence |
|----|-----|---------|----------|
| V1 | **Critical** | **FIXED 2026-10-27 (R0.1).** `run_test` records every failure in `FAILED`; the script exits non-zero before the summary. A deliberately failing test turns the gate red. | `tools/verify.sh:16-33` |
| V2 | **Critical** | **FIXED 2026-10-27 (R0.2, R0.7).** Kernel artifacts are deleted before the build; a failed build cannot leave a stale `moonlight.elf` for QEMU, and the build failure is fatal. | `tools/verify.sh` kernel stage |
| V3 | **High** | **FIXED 2026-10-27 (R0.4).** QEMU markers are exact-line (`grep -qxF`), and "Services: … up" prints only when every spawn succeeded (otherwise `Services: INCOMPLETE`). | `tools/verify.sh:686-772`, `kernel/kboot.c:184-186` |
| V4 | **High** | **FIXED 2026-10-27 (R0.3).** The module budget derives `SRC_C`/`SRC_S` from `kernel/Makefile` (fail closed if extraction is empty), so no linked TU escapes the cap or the analysis pass. | `tools/verify.sh:290-347` |
| V5 | **High** | **FIXED 2026-11-06 (R5.1).** The four drifts are corrected (`max_threads` 11, `max_ipc_q` 32, `max_frames` 128, `max_slots` 64 — the values bridged at that date; `NTHREADS` is now 20 and `V2_FRAMES_MAX` 256, under the same check) and `init_dstate` installs `min max_frames max_slots` roots, matching `v2_caps_init`. `tools/verify.sh` `[2a/4]` parses eleven Isabelle `max_*`/`c_max_*` constants and their C macros and fails on any mismatch, so the "refined C implementation" claim is now gated. Scope: bounds only — not a full refinement proof. | `kernel/isabelle/V2_A.thy`, `V2_C.thy`, `V2_D.thy`, `Qubes_A.thy`, `Qubes_B.thy`; `tools/verify.sh` |
| V6 | **High** | **FIXED 2026-10-27 (R0.6).** `kernel/Makefile` depends on `initrd_data.c`, regenerating it from current ELFs before the kernel build; §1e2 regenerates and fails if the committed blob differs. | `kernel/Makefile`, `tools/verify.sh:100-125` |
| V7 | **High** | Docs drift — **instances corrected 2026-12-14** (`BUILD.md` initrd order + `Services:` marker, `STAGING.md` net/capacities, D5/D6 below); remains open as the standing docs-truth rule: every marker/path a doc names must exist, checked per change. | `docs/BUILD.md`, `userspace/STAGING.md`, `CONTRIBUTING.md` ("docs in the same commit") |
| V8 | **Med** | **FIXED 2026-10-27 (R0.3).** The ungated real tests (tcp, elf, frames, qube_destroy_auth, …) are in §1f with sanitizer pins, the v1-rot tests are gone, and the committed x86-64 `test_v2ipc` binary is no longer in the tree. | `tools/verify.sh:234-280,407-428` |

---

## Requirements

### Phase 0 — Trustworthy gate (keystone)
- **R0.1** `verify.sh` MUST exit non-zero if any host test fails.
- **R0.2** `verify.sh` MUST exit non-zero if the kernel build or Isabelle build fails.
- **R0.3** `verify.sh` MUST gate the shipping shell engine (`shell_core.h`) and the 11 ungated real tests; it MUST NOT rely on the dead `shell.c`.
- **R0.4** QEMU markers MUST be exact-line anchored, and "Services … up" MUST print only if every spawn succeeded.
- **R0.5** The gate MUST prove at least one live IPC round-trip per IPC-serving service. Delivered: mem_server (2), console (3), tty (4), vault (8) and cryptblk (9) answer a boot MSG_PING with MSG_PONG. gui (10) is pinned by the boot compositor demo: thread 0 creates two windows, sends two fills and two text runs, then COMPOSE, blocking for every `R_OK` reply, so `GUI: composed ok` can only print after seven live round-trips. cryptblk's pin is a positive assertion as of Task 1.10 (it no longer parks); the boot seed fetch answers a stray ping and keeps waiting for the vault reply, so the marker is deterministic.
- **R0.6** `initrd_data.c` MUST be regenerated from the current ELFs before the kernel build, and the gate MUST fail if it is stale.
- **R0.7** The gate MUST delete kernel build artifacts before building (no stale-ELF pass).

### Phase 1 — Isolation & memory safety
- **R1.1** Each thread MUST have a private stack; no shared writable region between threads. (K1) — **Satisfied 2026-10-27:** boot registers per-thread windows (`stack_layout.h`), `l0_stack[t]` maps only tid `t`, and `.udata` is mapped into no thread. `test_stack_isolation` plus the QEMU `XREAD` markers pin it.
- **R1.2** Each device owner MUST map only its own device's registers. (K2) — **Satisfied 2026-10-27:** `vm_wire_device_leaves()` installs only the discovered transport page for net/blk/rng and the fixed LFB/ECAM pages only in the GUI's tables; `test_dev_leaves` + `DEVMMIO: owner pages distinct` pin it.
- **R1.3** Thread teardown MUST clear device leaves, unbind IRQ routes, and disable the PLIC line. (D1) — **Satisfied 2026-10-27:** `v2_tid_reclaim()` is the single teardown used by QDESTROY and the fatal-fault path; it calls `vm_clear_device_leaves()` and `irq_release_tid()`. `test_qube_destroy_auth` asserts routes, enables and leaves for dying tids, and preservation for survivors.
- **R1.4** No driver may program a device with an arbitrary physical address; implement a validated/bounce window, or document the limitation and delete the IOMMU claims. (K3) — **Satisfied 2026-10-27:** `dma_window.{h,c}` validates descriptors and computes device addresses in a kernel-owned window; cryptblk submits via `V2_INV_DMA_SUBMIT`. `test_dma_window` pins the translation/bounds.
- **R1.5** Fatal faults MUST reclaim the thread's frames and caps. (K6) — **Satisfied 2026-10-27:** the fault path calls `v2_tid_reclaim()` and leaves the slot `T_DEAD`; `test_qube_destroy_auth` drives the shared teardown (mappings, cap-only frames, routes, PLIC).
- **R1.6** `SPAWN` slot reuse MUST reclaim cap-referenced frames. (K7) — **Satisfied 2026-10-27:** SPAWN/FORK snapshot mappings and non-root caps before wiping; `test_spawn_reuse` pins the cap-only frame and the root-cap exemption.
- **R1.7** `FORK` MUST map the child stack and resume at the correct `sepc`. (K5) — **Satisfied 2026-10-27:** the child gets `u_sp[child]` and the parent's post-`ecall` `sepc` verbatim; `test_fork_resume` pins both.
- **R1.8** `V2_INV_ELF_CHECK` MUST validate the user pointer before dereference. (K4) — **Satisfied 2026-10-27:** `v2_elf_check_args()` range-checks the phdr pointer/count before `v2_elf_ok()`; `test_elf` pins the rejection vectors.
- **R1.9** The shipped boot MUST place each service in the qube its boot handoff requires (or the handoffs MUST use the shipped qube assignment), so cryptblk reaches its service loop; once it does, the gate's `LIVE: tid=9 ok` inverse pin MUST be promoted to a positive assertion. (S10) — **Satisfied 2026-10-18 (Task 1.10):** `qube_of[8]=6`/`qube_of[9]=7` with QX granted to tids 1/8/9 (`kernel/kboot.c`); the pin is positive and a `CRYPT: rw ok` functional pin was added to close the message-ordering hole.

### Phase 2 — Security model
- **R2.1** A QX capability MUST be mintable so cross-qube IPC is possible. — **Satisfied 2026-10-29:** `qube_grant_qx()` in kboot.c grants QX capabilities to authorized threads (tids 1/8/9 for vault/cryptblk cross-qube IPC).
- **R2.2** The qube gate MUST apply to queued sends, not only handoff. — **Satisfied 2026-10-29:** Lines 267-272 in syscall_ipc.c check qube policy for queued delivery (qube_raw_ok on sender with QX check).
- **R2.3** A denied message MUST be dropped so the endpoint recovers. — **Satisfied 2026-10-29:** When a queued send is denied, v2_q_take_send() dequeues it before returning (syscall_ipc.c:264-274), preventing queue fill from denied messages.
- **R2.4** `sys_notify` MUST enforce qube policy. — **Satisfied 2026-10-29:** sys_notify() now checks qube_raw_ok() with QX requirement (syscall_ipc.c:398-404), returning V2_ERR_INVALID and logging "QUB: notify denied" on violation.
- **R2.5** Circular waits MUST be detected and broken from `sched_tick`. (K8) — **Satisfied 2026-10-27:** `sched_tick` runs a cycle-only scan and `halt_no_runnable` breaks a cycle before parking. The breaker withdraws one blocked sender's newest queued message, wakes it with `V2_ERR_DEADLOCK`, ends its wait edge and clears the cycle; teardown clears dead edges. Spy pins cover victim choice, fallback, message withdrawal and the acyclic-timeout distinction.
- **R2.6** IPC backpressure bits MUST not collide with the user notify namespace. — **Satisfied 2026-12-14:** backpressure moved off bit 0 (= `NET_IRQ_BIT`) onto `V2_NOTIFY_FLOW` (`1UL << 62`, `kernel/ipc.h`), which no IRQ route raises and `sys_notify()` masks out of user input via `v2_notify_user_bits()`, so a user signal can neither forge flow control nor be mistaken for it. The badge is return-only: the send/recv queue thresholds latch it for the next `V2_WAIT`, which clears it. `V2_NOTIFY_MSG` now names the bit-4 pending-message badge. Pins: `test_v2ipc` (mask drops the badge, keeps user bits), `test_irq` (badge disjoint from every `platform.h` route and scheduler wake), plus `_Static_assert`s in `syscall_ipc.c` that fail the kernel build if either namespace moves.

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
- **R4.1** `true`/`false`/`printf` MUST have correct semantics. (S4) — **Satisfied 2026-10-27:** `cmd_true`/`cmd_false` return 0/1 and `cmd_printf` is a real formatter; gate coverage is in `test_moonsh_busybox`.
- **R4.2** `ps/mem/ipc/dmesg`/`/proc` MUST reflect real state or report "unavailable"; the ISA string MUST be correct. (S4) — **Satisfied 2026-11-04:** `ps`/`mem`/`ipc` read `V2_INV_SYSINFO` (init-only; kernel snapshot of thread state/PC/qube, cap and frame usage, frame pool, IPC queue depths, uptime), `dmesg` reports that no kernel log ring exists, and the host-sim shell reports "introspection unavailable" instead of fabricating rows. ABI pinned by `tests/test_abi_sync.c`; end-to-end pin `SYSINFO: ok` in `tools/verify.sh`. `/proc` carries the RISC-V ISA string.
- **R4.3** Dead duplicates removed: `kernel/kernel.h`, `kernel/arch/`, `kernel/core/`, `userspace/sh/shell.c`, the 4 v1-rot tests, committed binaries, and `userspace/drivers/plic.c`. (P1) — **Satisfied 2026-11-04:** all named paths are absent and nothing in the build references them.
- **R4.4** Unshipped services MUST be either wired into the OS or moved to a clearly-labelled staging area; AdminVM MUST NOT auto-approve. (S9) — **Satisfied 2026-11-08:** `userspace/STAGING.md` labels the staged set, and `adminvm` denies (`T_DECIDE` byte 0) because the V2 UABI has no GETC.
- **R4.5** Docs MUST be regenerated from `verify.sh`; stale status/"COMPLETE" docs removed; non-existent paths fixed. (V7)

### Phase 5 — Process hardening
- **R5.1** Isabelle model constants MUST be bridged to the C headers in CI, or the "refined C implementation" claim retracted. (V5) — **Satisfied 2026-11-06:** `tools/verify.sh` `[2a/4]` checks eleven model constants against their `#define`s.
- **R5.2** CI MUST run sanitizers/static analysis on host tests and the kernel. — **Satisfied 2026-10-27:** §1h runs ASan/UBSan host pins for the hardening suites and §1i runs `clang --analyze` over every `SRC_C` TU.
- **R5.3** A `CONTRIBUTING`-style quality bar MUST codify the global constraints. — **Satisfied 2026-11-09:** `CONTRIBUTING.md` states the gate/definition-of-done and deliberate-fault rule, commit discipline, kernel flags and TU budgets, capacity review, user-pointer checks, test requirements, initrd regeneration, the Isabelle constant bridge, and the docs-truth rule.
- **R5.4** CI MUST build the shipped userspace ELFs on a reproducible (pinned) toolchain so §1e2's initrd-staleness check is meaningful across hosts; it currently assumes byte-identical ELFs from a deterministic local clang+lld. — **Satisfied 2026-12-14:** the workflow pins `ubuntu-24.04`, installs `clang-23`/`lld-23` from `apt.llvm.org` `llvm-toolchain-noble-23`, prepends `/usr/lib/llvm-23/bin` to `PATH`, and logs clang/lld/gcc/QEMU versions; QEMU is fixed by the runner image. Remaining caveat: minor LLVM 23 releases can still change emitted bytes, so §1e2 failures are diagnosed against that log rather than assumed to be a stale blob.

---

## How much the current verification proves (updated 2026-10-27)

The 2026-10-16 assessment was a smoke + format checker with advisory tests. That is
no longer the state:

- §1 host tests are aggregated by `run_test`; any failure makes the gate exit non-zero.
- The kernel is cleaned before building and a build failure is fatal; §1e2 regenerates
  `initrd_data.c` from the current ELFs and fails if the committed blob is stale.
- The QEMU stage uses exact-line markers for spawn, service liveness (`LIVE: tid=N ok`),
  per-device MMIO distinctness, cross-thread stack faults, the FDE seed, and the cryptblk
  round-trip. "Services: … up" prints only when every spawn succeeded.
- §1h runs ASan/UBSan pins for the hardening suites and §1i runs `clang --analyze` over
  every kernel `SRC_C` TU.
- What the gate still does **not** prove: full refinement from the Isabelle model
  to C (only the bounds are bridged), the standing ABI/docs-truth work (V7),
  and byte-identical userspace ELFs across LLVM 23 minor releases (R5.4 is
  pinned by major version; the CI log exposes any minor drift). D5–D6 device
  policy/MMIO narrowing is closed since S4a (see rows above).
