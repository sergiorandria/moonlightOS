# Code Simplification Review

Scope: the shipped kernel (`kernel/`) and the freestanding V2 userspace
(`userspace/`), reviewed for duplicated structure and hardcoded ABI values.
Host-sim libc (`userspace/libc/`) and the frozen v1 ABI headers
(`userspace/abi/`) are out of scope.

Method: read the TUs that define ABI-facing code, counted every copy of each
defining fact (syscall number, window bound, descriptor layout, console
prototype), then removed copies until each fact had exactly one home. Every
change was measured (`llvm-size` .text before/after, same flags) and checked
against the host suites plus the QEMU gate, because in a microkernel a
"simplification" that shifts a syscall number or a page bound does not fail to
build — it executes the wrong thing.

## 1. What the duplication actually was

| Fact | Copies before | Copies after |
|---|---|---|
| Raw ecall stubs (`ecall3`/`ecall4`/`recv`) | 9 compartments, ~60 identical lines each | 1 header (`services/v2_uabi.h`), inlined |
| V2 syscall numbers (`V2_PUTC`…`V2_POWER`) | 6 userspace files + kernel + `moonlight.h` | 1 header + kernel + `moonlight.h` (pinned by KAT) |
| `V2_INV_*` sub-ops | 4 userspace files | 1 header |
| `v2_dma_desc_t` layout | 4 userspace files | 1 header |
| Frame-window base `0x80800000` | 10 files (kernel ×4, userspace ×6) | 1 kernel macro, 1 userspace macro |
| Frame-window range check | 4 literal range pairs in the kernel | `v2_u_range_ok()` |
| `kputs`/`kputdec`/`kputhex` prototypes | 4 files, incl. 2 in-function `extern`s | `kernel/klog.h` |
| Virtio transport scan loop | 4 loops in `device.c` | `virtio_find()` |
| Device-leaf slot policy | 2 bodies (virtio + non-virtio) | 1 (`dev_leaf_fill_pa`) |

The important one is the first row. Nine freestanding compartments carried
the same stub set — the `ecall` inline asm, the syscall-number macros, the
`u_recv` four-register protocol comment, `u_puts`, `u_reply` — and a tenth
(`vfs_server`) has its own `ecall4` with `7` written into it. `lib/moonlight.c`
keeps its copy legitimately: that one *is* the library's ecall layer.
That is a port/adapter layer copied per component instead of being a layer.
It also meant ten independent chances to get a syscall number wrong, and a
wrong number is not a compile error — `putc(6)` becomes `V2_WAIT`.

## 2. What changed

### 2.1 `userspace/include/services/v2_uabi.h` (new)

One home for the userspace half of the ABI:

- syscall numbers (`V2_YIELD`…`V2_POWER`) and `V2_INV_*` sub-ops, guarded with
  `#ifndef` so a TU that already got them from a kernel header keeps one value;
- the frame window: `ML_U_FRAME_BASE`, `ML_U_FRAME_END`, `ML_U_FRAME_VA(vpn)`;
- the DMA descriptor (`v2_dma_desc_t`, directions, the `a3` vpn1 shift);
- `static inline` `u_ecall0/3/4`, `u_putc`, `u_puts`, `u_send`, `u_recv`,
  `u_invoke`, `u_yield`, `u_wait`, `u_park`, `u_reply`.

Design constraints that shaped it:

- **Static inline, not a library.** Compartments link `-nostdlib` with their
  own `start.S`; there is no CRT to hang a library on. Inlining also
  guarantees the emitted code is the same ecall sequence the hand-written
  copies produced. Measured: `mem_server.elf` `.text` is byte-for-byte the
  same size (192 B) after conversion.
- **Host fallback.** The host test suites compile some of these TUs with gcc;
  `#if defined(__riscv)` keeps the asm on target and returns `-1` elsewhere,
  which is what `virtio_input.c` was already doing by hand.
- **NULL-tolerant `u_recv` outputs.** A render loop that only needs the word
  count can pass NULL instead of carrying a second RECV asm block
  (`gui_render_recv` was exactly that duplication).

### 2.2 Compartments converted

`mem_server`, `vault`, `cryptblk`, `gui_hw`, `virtio_input`: local defines,
local ecall blocks, local `u_recv` protocol comments and the local
frame-base arithmetic all deleted. `gui.elf` links four TUs and previously had
two syscall layers in one binary (`gui_hw.c`'s own, and `lib/moonlight.c`).

### 2.3 `kernel/ipc.h`

`V2_U_END` stays the single literal (it is both the end of the image area and
the frame-window base, and §1e3 of the gate parses it). `V2_U_FRAME_BASE`
aliases it, `V2_U_FRAME_END` is named once, and `v2_u_range_ok()` replaces the
four copies of `v2_range_ok(ua, n, 0x80800000, 0x82000000)` in
`v2_send_range_ok`, `v2_recv_range_ok`, `dma_window.c` and `syscall_info.c`.
Every syscall that touches caller memory now names its accepted window through
one predicate.

### 2.4 `kernel/klog.h` (new)

The console/boot-log prototypes had four homes, including two `extern`
declarations inside functions in `ipc_monitor.c` and `ipc_deadlock.c`, and a
self-declaration inside `console.c`'s own implementation. They live in one
dependency-free header now; `kinternal.h` includes it, so existing includers
are unaffected.

### 2.5 `kernel/device.c`

Four open-coded transport scans became `virtio_find(dev_id, skip)` over
`virtio_transport(idx)`. The `skip` argument expresses the one real
irregularity (virtio-input reports keyboard and mouse under the same device
id) instead of a second bespoke loop, and the scan policy — modern identity,
`IRQ = 1 + transport index`, `VIRTIO_IRQ_NOT_FOUND` on miss — is now written
once for net, rng and both input devices.

### 2.6 `kernel/dev_leaves.h`

`dev_leaf_fill()` and `dev_leaf_fill_pa()` had identical bodies differing only
in where the PA came from. There is one slot policy now
(`dev_leaf_fill_pa`, "slot 0 is the only valid entry"), and `dev_leaf_fill`
computes the PA and delegates.

### 2.7 `tests/test_abi_sync.c`

The KAT now includes `services/v2_uabi.h` *before* `kernel/kinternal.h` and
pins the window geometry and descriptor layout. The include order is
deliberate: the two headers define the same `V2_*` names, so a divergent value
is a macro redefinition with a different body, which `-Werror` turns into a
build failure instead of a silently wrong syscall number.

### 2.8 Service topology: one catalog, derived tables

Three files described the same delivery topology, all in bare integers:

- `kernel/services.h` named the catalog (`T_VAULT`, `QUBE_VAULT`, …);
- `kboot.c` re-stated the isolation as `qube_of[8] = 6; qube_of[9] = 7;`;
- the broker carried `svc_of_qube[] = {0,2,3,4,5,6,8,9}` (qube -> tid) and
  `rpc_svc[] = {0,6,6,5,0,4,0,6,6,7}` (rpc -> qube), repeated all nine RPC ids,
  and two of those ids were defined a third time in `firewall`.

Renumbering a tid, or moving a service to another qube, left those tables
stale -- and a stale routing table does not fail to build. It delivers the call
to the wrong compartment.

`kernel/services.h` now also owns the placement, as one list both sides read:

```c
#define V2_BOOT_ISOLATED(X) \
    X(T_VAULT, QUBE_VAULT)  \
    X(T_CRYPTBLK, QUBE_CRYPT)
```

`kboot.c` expands it into `qube_of[]`. That deleted the seven literal
assignments outright rather than naming them: `qube_init` already zeroes every
entry, so the four `= 0` lines were restating the default.
`tests/test_topology.c` expands the same list to assert that each isolated
service owns the qube it is placed in -- the one fact that spans both files and
that no compiler can see.

`userspace/include/services/topology.h` (new) is the userspace side: the RPC
ids in one home (shared with the firewall) and both tables written in catalog
names with designated initializers, so only the rows that exist are written and
every other label reads as "no route":

```c
static const unsigned long ml_svc_of_qube[V2_QUBES_MAX] = {
    [QUBE_NET] = T_NET, ... };
static const unsigned long ml_rpc_qube[ML_RPC_MAX + 1] = {
    [RPC_NET_SEND] = QUBE_NET, ... };
_Static_assert(sizeof(ml_svc_of_qube) / sizeof(ml_svc_of_qube[0]) ==
                   (size_t)V2_QUBES_MAX,
               "topology: service table must cover every qube label");
```

Extending the catalog without extending a table is now a build failure instead
of an out-of-bounds read. The lookups (`ml_svc_tid`, `ml_rpc_qube_of`) carry
their own bounds and return 0 for "no service" / "no route", so the broker's
fail-closed path is one comparison instead of two hand-written range checks,
and its `svc` variable is now named `qube` -- it always held a qube label, and
the misleading name is what made the two-level table hard to review.

`firewall` takes its RPC ids and qube/tid names from the same header (its
`QREXEC_QUBE`/`ADMIN_QUBE`/`NET_QUBE`/`NET_TID`/`RPC_*` defines and its duplicate
ecall block are gone), so the two ends of `RPC_NET_SEND` cannot disagree.
`qrexec_server` likewise uses `services/v2_uabi.h` instead of its own port
layer. In `userspace/Makefile`, `-I include` moved into `CFLAGS_V2` so shipped
and staged compartments include these headers the same way.

## 3. Measurements

`.text` in bytes, `-O2`, identical flags, HEAD vs. this change:

| Artifact | HEAD | after | Δ |
|---|---|---|---|
| `kernel/build/moonlight.elf` | 46,010 | 45,898 | −112 |
| `userspace/build/mem_server.elf` | 192 | 192 | 0 |
| `userspace/build/vault.elf` | 10,386 | 10,362 | −24 |
| `userspace/build/cryptblk.elf` | 24,722 | 24,692 | −30 |
| `userspace/build/gui.elf` | 10,612 | 10,610 | −2 |
| `userspace/build/qrexec.elf` | 4,746 | 4,756 | +10 |
| `userspace/build/firewall.elf` | 2,766 | 2,766 | 0 |

The conversions removed code rather than moving it: the deleted lines were
inlined duplicates, so collapsing them also removed the redundant call sites.
First pass: 472 deletions, 112 insertions across 15 files plus two new headers.
Topology pass: `firewall` dropped its ~70-line ecall block and four topology
defines, the broker dropped both routing tables, its nine RPC defines and its
own port layer, and two files were added (`services/topology.h`,
`test_topology.c`). `qrexec.elf` gains 10 bytes because the routing lookups now
bound the label they index where the old code indexed a constant table
directly; `firewall.elf` is byte-identical in size with ~70 lines fewer.

Checks: kernel and userspace build clean under `-Wall -Wextra -Werror`;
`test_abi_sync`, `test_dev_leaves`, `test_dma_window`, `test_irq`,
`test_gui`, `test_virtio_input`, `test_fde_seed`, `test_ipc_helpers`,
`test_shell_readline`, `test_moonsh_busybox` pass individually.

Full gate: `tools/verify.sh` exits 0 with **zero failing checks** — including
§1e2 (initrd regenerated from the new ELFs), §1e3 (all 15 user ELFs fit the
32-page window) and all 42 QEMU boot-smoke assertions (`v2 smoke: FAIL`
count = 0). The gate reports PARTIAL rather than PASS only because the CHERI
toolchain is not installed on this host; that skip predates this change and is
an environment limitation, not a result of it.

## 4. Findings (ranked; 4.1 has since landed in §2.8)

### 4.1 Service topology — resolved, see §2.8

The three restatements (catalog, `kboot` assignments, broker arrays) are now
one catalog plus derived tables, and `tests/test_topology.c` fails the gate if
a placement and its route disagree. Verified by construction: temporarily
moving `T_VAULT` to `QUBE_ADMIN` in the placement list makes the test report
`FAIL boot placement T_VAULT owns QUBE_ADMIN` rather than passing silently.

The *label allocator* was the remaining hole, and it is now closed. `QCREATE`
did `qube_of[child] = (uint8_t)qube_next++` from `qube_next = 1`, so the sixth
fresh qube received label 6 -- the vault's qube -- and qube equality is exactly
what grants mutual trust (`qube_raw_ok`). It now takes `v2_qube_label_next()`
(services.h), which walks past every label `V2_BOOT_ISOLATED` claims and stops
at `V2_QUBES_MAX`, returning 0 when nothing is free. (The `>= V2_QUBES_MAX`
overflow check was already present; it is now subsumed by "no label free"
rather than being the only bound.) The label is resolved before any state is
touched, so a refusal leaves the child slot and the counter untouched.

`test_topology` walks the allocator and asserts the boot-placed labels never
appear in the allocation order, checked against the placement list directly
rather than through `v2_qube_label_claimed()` -- otherwise a broken predicate
would make a broken allocator look correct. Both were verified by mutation:
dropping the skip fails three checks, moving `T_VAULT` to `QUBE_ADMIN` fails
two.

### 4.2 The staged compartments still carry their own port layer

`adminvm`, `firewall`, `qrexec_server`, `net` and `vfs_server` each still have
a private ecall block (and `vfs_server` also hardcodes `7` for `V2_INVOKE` and
re-derives `0x80800000 + vpn*4096`). Converting them is the same mechanical
edit as §2.2 — include `services/v2_uabi.h`, delete the block — roughly 400
lines. Blocked for the same reason as 4.1; they are also not in the build yet
(`userspace/STAGING.md`), so the conversion should land with them.

### 4.3 INVOKE dispatch is an if/else chain that parses `op` twice

`syscall.c` calls `syscall_*_handles(op)` then `syscall_*_invoke(op, …)` for
six families. A table of `{handles, invoke}` rows would parse once and make a
new family one line. Not done: the gain is ~10 lines, the trap path is the
last place to take churn risk, and the two-call shape is explicit enough that
a table is a matter of taste rather than a defect.

### 4.4 `userspace/lib/ipc_helpers.c` defines `memset`

An IPC helper library defining a libc symbol. It works today because no
compartment that links `ipc_helpers.c` also links `libc`, and stays harmless
only as long as that remains true. Moving it into the libc (or a
freestanding-support TU) would make the invariant structural instead of
coincidental.

### 4.5 Remaining magic numbers

512 (Sv39 entries per leaf table) in `dev_leaves.h`, and `4096` where
`PAGE_SIZE` exists in `elf.h`. Low value, high review noise; left alone.

### 4.6 Deliberate literals

`kernel/user.c` (the boot self-test) and the test suites spell ABI values as
literals on purpose: their job is to disagree with the production header when
it drifts. `test_abi_sync.c` now compares header-to-header *and* keeps the
literal pins.

## 5. Rules this leaves behind

- A new compartment includes `services/v2_uabi.h` and never restates a syscall
  number, a window bound or the DMA descriptor.
- A new syscall that touches caller memory uses `v2_u_range_ok()`.
- A new virtio class adds a `virtio_find()` call; it does not add a scan loop.
- A new device adds a row to the `v2_dev_leaves` catalog and calls
  `dev_leaf_install`; the slot policy stays in `dev_leaf_fill_pa`.
- A new kernel log caller includes `klog.h`; it does not re-declare `kputs`.
