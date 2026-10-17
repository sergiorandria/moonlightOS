# MoonlightOS Phase 1 — Isolation & Memory Safety Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make the kernel's isolation claims true — private per-thread stacks, per-device MMIO, real teardown, whole-lifecycle frame accounting, and a software-enforced DMA boundary — and bring `cryptblk` back to life, without weakening the Phase 0 gate.

**Architecture:** Phase 1 executes against `kernel/vm.c`'s page-table wiring, the process lifecycle in `kernel/syscall_proc.c` / `kernel/syscall_qube.c`, the IRQ router in `kernel/irq.c`, and the elf loader. Every task first makes a test fail that fails today, then closes it, and the Phase 0 gate is the arbiter. The DMA item (the largest) splits into a kernel mechanism and a driver conversion so a reviewer can accept one and reject the other.

**Tech Stack:** RISC-V RV64 (`rv64imac`), freestanding C, clang + lld, QEMU `virt` + OpenSBI, Isabelle/HOL, bash test harness.

**Spec:** `docs/PRODUCTION_READINESS.md` (findings `K1–K7`, `D1`, `D3`, `S10`; requirements `R1.1–R1.9`). The plan argues from that spec; executors read both.

**Current-state evidence:** `docs/PHASE1_CURRENT_STATE.md` — a read-only survey with `file:line` for every claim below. Read it before starting.

## Global Constraints

Inherited from the parent plan and unchanged:

- Kernel C is `--target=riscv64-unknown-elf -march=rv64imac -mabi=lp64 -O2 -ffreestanding -nostdlib -fno-builtin -mcmodel=medany -Wall -Wextra -Werror`.
- Every S-mode kernel TU ≤ 500 lines; `kboot.c` ≤ 200. The checked list is derived from `kernel/Makefile` `SRC_C`/`SRC_S` — a new TU must be added there, never hand-listed.
- No new threads/endpoints without a capacity review (`NTHREADS=11`, `V2_CAP_THREADS=11`, `V2_NEP=11` are all full today).
- Never dereference a user pointer in S-mode without an explicit range/alignment check.
- Host-compilable test vectors are mandatory for every kernel-adjacent change (TDD). Ground mechanism changes in the upstream reference (VirtIO 1.x MMIO, RISC-V privileged spec) and cite it in the comment.
- One concern per commit; conventional-commit messages; path-scoped (`git add <file>`), never `git add -A`.
- The single gate is `tools/verify.sh`. It MUST be able to fail. A change is not done until the gate is green *and* a deliberate fault is shown to make it red.
- Docs and comments MUST NOT claim a property the code does not implement. Every comment this phase invalidates must be deleted or corrected in the same commit that invalidates it.

Phase 1 additions:

- `V2_INV_*` numbers 1–16 are all assigned. **New invokes start at 17**, declared in `kernel/kinternal.h` ("Single home") and mirrored in the userspace file that uses them.
- If a change would push a TU past its line budget, split it into a new TU and add it to `SRC_C` — do not raise the cap.
- Adding or moving a VA region requires updating `kernel/linker.ld` **and** the gate's expectations in the same commit.
- `kernel/arch/` and `kernel/core/` are the owner's untracked work-in-progress. They are not compiled (no wildcards in `kernel/Makefile`) and MUST be left untracked and untouched. See the D3 note below.

## Review Focus

The five input classes / failure modes most likely to bite a user or reviewer, each pinned to the task that owns its test:

1. **One U-mode thread reading another thread's memory through a stack VA** → Task 1.1 (host disjointness vector + QEMU cross-thread-read fault marker).
2. **A destroyed thread still receiving its device IRQ, with the PLIC line still enabled** → Task 1.3 (route/PLIC cleared assertion after QDESTROY).
3. **A driver naming a frame it does not own in a device descriptor** → Task 1.4 / 1.5 (negative DMA-submit vector).
4. **Frames never returning to the pool after a thread faults** → Task 1.6 (frame bitmap returns to baseline after N faults).
5. **An attacker-supplied phdr pointer/count in `V2_INV_ELF_CHECK` reading S-mode memory** → Task 1.9 (adversarial-pointer vector).

---

## Task 1.1 — Private per-thread stacks (R1.1, K1)

**Files:**
- Modify: `kernel/linker.ld`, `kernel/vm.c`, `kernel/kboot.c`, `kernel/user.c:8-12`, `kernel/kinternal.h` (VA constant)
- Create: `tests/test_stack_isolation.c`
- Modify: `tools/verify.sh` (gate the new test; add the cross-thread-read marker)

**Interfaces:**
- Produces: `void vm_ustack_register(int tid, const void *base, unsigned long len);` in `kernel/vm.c` — called once per tid from `kboot.c` **before** `pagetable_init()`.
- Produces: `const void *vm_ustack_top(int tid);` returning the registered top, replacing the direct `u_sp[]` writes in `kboot.c`.
- Produces: `UBASE_STACK = 0x81000000` (2 MB region) in `kernel/kinternal.h`, mirrored in `kernel/linker.ld`.

Today every thread's `.udata` megapage is the *same* writable 2 MB page (`kernel/vm.c:114`), and all `ustack_*` arrays sit inside it (`kernel/linker.ld:22`), so any thread can read/write any other's stack.

- [ ] **Step 1: Write the failing host test.** `tests/test_stack_isolation.c` asserts (a) the per-tid stack page ranges from a new pure helper are pairwise disjoint, (b) each lies inside `[UBASE_STACK, UBASE_STACK + 2*1024*1024)`, (c) the registered top of each tid lies inside its own range. Gate it in `tools/verify.sh` §1f with `run_test`.
- [ ] **Step 2: Run it and confirm it fails** (the helper does not exist yet).
- [ ] **Step 3: Separate the section.** In `kernel/linker.ld` add `UBASE_STACK` and a `.ustack` output section, and remove `*(.ustack*)` from the `.udata` section.
- [ ] **Step 4: Map privately.** In `kernel/vm.c` add a per-thread `l0_stack[V2_CAP_THREADS][512]`, wire `l1_t[t][idx(UBASE_STACK)] = pte_table(l0_stack[t])` in `pagetable_init()`, and map **only tid t's own stack pages** into `l0_stack[t]` (every other entry stays invalid). Implement `vm_ustack_register`/`vm_ustack_top` and call them from `kboot.c` before `pagetable_init()`.
- [ ] **Step 5: Delete the false claim.** Correct `kernel/user.c:8-12` — the two threads do **not** share "no writable memory"; after this task they share no *stack*, and whatever shared `.udata` remains must be named accurately rather than denied.
- [ ] **Step 6: Proven red.** In QEMU, add a boot self-test in which tid A reads a VA inside tid B's stack range and assert the gate sees a fault. Gate that assertion (it must be *absent* on a passing boot).
- [ ] **Step 7: Prove green + the fault.** Run `tools/verify.sh` → exit 0 with the new test PASS. Then temporarily map tid B's stack into tid A's table and show the gate turns RED on the cross-thread read marker. Revert.
- [ ] **Step 8: Commit** `fix(vm): give every thread a private stack region` — then a second commit `docs(vm): delete the false shared-memory claim in user.c` if the comment change is separable.

## Task 1.2 — Per-device MMIO mapping (R1.2, K2)

**Files:**
- Modify: `kernel/vm.c:79-147`, `kernel/device.c:28-33`, `kernel/dev_leaves.h`, `kernel/kboot.c`
- Create: `tests/test_dev_leaves.c`
- Modify: `tools/verify.sh`

**Interfaces:**
- Produces: `int dev_transport_index(const char *name);` in `kernel/device.c` returning the discovered transport index (already recoverable as `irq-1`), so `vm.c` can map one page per owner.
- Produces: each owner's leaf maps exactly its own `VIRTIO0_BASE + idx*0x1000` page.

Today every driver's leaf maps all 8 virtio transports (`kernel/vm.c:79-99`), so each driver can reach every device's registers.

- [ ] **Step 1: Write the failing host test.** `tests/test_dev_leaves.c` asserts, for `kernel/dev_leaves.h`'s table, that no two owners' leaves cover the same page and that each covers exactly one transport page.
- [ ] **Step 2: Confirm it fails** against today's descriptors.
- [ ] **Step 3: Narrow the leaves.** Build one leaf page per owner from the discovered transport index; delete the 8-page loops. Update `kernel/dev_leaves.h` to describe the real mapping.
- [ ] **Step 4: Retire the false comments.** Delete the "Exclusivity asserted at boot" claims (`kernel/vm.c:120,126,133,139-140`, `kernel/device.c:48,54`, `kernel/kinternal.h:128`) or replace them with the assertion that now actually exists (the host test). Do not leave a claim that no code emits.
- [ ] **Step 5: Proven red.** Gate the new test; temporarily widen one owner's leaf back to 8 pages and show the gate RED. Revert.
- [ ] **Step 6: Commit** `fix(vm): map only each owner's own device page`.

## Task 1.3 — Teardown revocation: IRQ routes and device leaves (R1.3, D1)

**Files:**
- Modify: `kernel/irq.c`, `kernel/irq.h`, `kernel/syscall_qube.c:224-254`, `kernel/vm.c`
- Modify: `tests/test_qube_destroy_auth.c`
- Modify: `tools/verify.sh`

**Interfaces:**
- Produces: `int irq_unbind(uint32_t irq, int tid);` and `int irq_plic_disable(uint32_t irq);` in `kernel/irq.c` — neither exists today.
- Produces: `void vm_clear_device_leaves(int tid);` in `kernel/vm.c`, called from QDESTROY and from the Task 1.6 fatal-fault path.

Today `QDESTROY` clears frames/PTEs/state and zeroes `qube_of` but leaves `irq_routes[]` bound and the PLIC line enabled; a dead tid still gets `notify` OR'd into its slot (`kernel/irq.c:211-286`).

- [ ] **Step 1: Extend the failing test.** In `tests/test_qube_destroy_auth.c` add vectors asserting that after QDESTROY: the tid's route is unbound (`irq_lookup` returns none), the PLIC enable bit for its IRQ is clear, and its device leaves are cleared.
- [ ] **Step 2: Confirm they fail.**
- [ ] **Step 3: Implement** `irq_unbind` + `irq_plic_disable` (fail closed on unknown irq/tid; do not steal another tid's route) and `vm_clear_device_leaves`; call all three from QDESTROY, and `vm_clear_device_leaves` from the Task 1.6 path.
- [ ] **Step 4: Proven red.** Bind a route, destroy the qube, and show the pre-fix code still delivers the notify; then show the fixed code does not. Gate the assertion.
- [ ] **Step 5: Commit** `fix(irq): unbind routes and disable the PLIC line on teardown`.

## Task 1.4 — DMA: kernel-owned virtio queue and a validated window (R1.4, K3, part 1)

**Files:**
- Create: `kernel/dma_window.c` (new TU — add to `SRC_C`) unless `vm.c` stays under 500 lines
- Modify: `kernel/kinternal.h` (invoke numbers), `kernel/device.c`, `kernel/vm.c`, `kernel/syscall.c` (dispatch)
- Create: `tests/test_dma_window.c`
- Modify: `tools/verify.sh`

**Interfaces:**
- Produces: `V2_INV_DMA_SUBMIT = 17` — `a1` = VA of a caller-owned `v2_dma_desc[]`, `a2` = count, `a3` = 0. The kernel range-checks `a1`, copies the array in, validates every entry against the caller's own VSpace, builds the descriptor ring, programs the queue registers from its own records, and rings the doorbell.
- Produces: `struct v2_dma_desc { uint32_t vpn; uint32_t off; uint32_t len; uint32_t dir; }` (kernel-side in `kernel/kinternal.h`; mirrored userspace).
- Produces: the driver's device MMIO leaf maps **read-only**; a store to it faults to the kernel. The fault address identifies the register, so `QNOTIFY (0x50)` is treated as a kick and every other store is denied — no store-value decoding is required, and none exists in-tree.
- Consumes: Task 1.2's single-page leaf.

Rationale to cite in the code: without an IOMMU, the only software-enforced boundary is that the device sees addresses the kernel chose. Descriptor `addr` fields are ordinary memory in the driver's frame (`userspace/cryptblk/v2_main.c:516-527`), so validation must happen at the kick, not at the store.

- [ ] **Step 1: Write the failing host test.** `tests/test_dma_window.c` asserts: a submit naming a vpn the caller does not own is denied; a submit whose `off+len` exceeds the mapped page is denied; a submit whose entries overlap the ring is denied; a valid submit produces exactly one ring entry per descriptor with kernel-chosen addresses; the device-visible PA set is a subset of the caller's DMA-eligible frames.
- [ ] **Step 2: Confirm it fails.**
- [ ] **Step 3: Register the ownership notion.** Tag frames DMA-eligible at allocation/mapping and clear the tag on UNMAP/REVOKE — the bookkeeping `V2_INV_FRAME_PA` lacks today (`kernel/syscall_mem.c:202-221`).
- [ ] **Step 4: Implement the submit path** and the read-only MMIO leaf + `QNOTIFY` kick handling. Fail closed (park the offending tid) on any mismatch. Keep one outstanding request per queue.
- [ ] **Step 5: Proven red.** Gate the new test; then make the validator accept a foreign vpn and show the gate RED. Revert.
- [ ] **Step 6: Commit** `feat(dma): kernel-owned virtio queue with validated submit`.

## Task 1.5 — DMA: convert cryptblk; retract the IOMMU facade (R1.4, K3, part 2)

**Files:**
- Modify: `userspace/cryptblk/v2_main.c:135-140,496-564,759-856`
- Modify: `userspace/abi/iommu.h` (delete), `docs/NETWORK_ARCHITECTURE.md`, `docs/QUBES_ISOLATION_PLAN.md`, `docs/PRODUCTION.md`
- Modify: `tools/verify.sh` (§1e2 will require the regenerated `kernel/initrd_data.c`)

**Interfaces:**
- Consumes: `V2_INV_DMA_SUBMIT` and the read-only MMIO leaf from Task 1.4.
- Produces: `cryptblk` no longer calls `V2_INV_FRAME_PA` and no longer writes queue registers.

`cryptblk` currently learns raw PAs (`userspace/cryptblk/v2_main.c:822-823`) and programs descriptors pointing straight at its own frames (`:516-527`), then writes `QDESC/QDRV/QDEV/QREADY` and kicks `QNOTIFY` (`:532, 843`).

- [ ] **Step 1: Convert the driver** to address buffers by `(vpn, off)` through `V2_INV_DMA_SUBMIT`, and to poll the kernel-owned used ring instead of driving the device.
- [ ] **Step 2: Delete the facade.** Remove `userspace/abi/iommu.h` and the never-linked callers' includes, and rewrite the "IOMMU-isolated" claims in the three docs to state the real, software-enforced boundary.
- [ ] **Step 3: Proven red.** Show a cryptblk that submits a descriptor naming a frame it does not own is denied by the gate; show the committed driver performs a real read/write round-trip in QEMU.
- [ ] **Step 4: Commit** `refactor(cryptblk): submit DMA through the kernel window` (the regenerated `kernel/initrd_data.c` belongs in this commit) and `docs: retract the unimplemented IOMMU-isolation claims`.
- [ ] **Step 5: Track the follow-ons.** Task 1.11 records the vault and gui conversions.

## Task 1.6 — Fatal-fault reclamation (R1.5, K6)

**Files:** `kernel/syscall.c:243-266`, `kernel/syscall_qube.c` (extract the reclaim core), `tests/test_frames.c`, `tools/verify.sh`

Today a fatal fault only sets `T_PARKED` (`kernel/syscall.c:261`); frames and caps leak until something else reuses the slot.

- [ ] **Step 1: Failing test.** In `tests/test_frames.c` assert the frame bitmap returns to baseline after N fatal faults.
- [ ] **Step 2: Confirm it fails.**
- [ ] **Step 3: Extract the reclaim core** used by QDESTROY and call it from the fatal-fault path, marking the thread `T_DEAD` (so the slot is reusable) and revoking its device leaves + IRQ route (Task 1.3).
- [ ] **Step 3b: Confirm the pool is balanced** and that a faulted tid's slot is nevertheless reusable by a later SPAWN.
- [ ] **Step 4: Proven red.** Gate the test; disable the reclaim call and show the gate RED. Revert.
- [ ] **Step 5: Commit** `fix(proc): reclaim frames and caps on a fatal fault`.

## Task 1.7 — SPAWN slot-reuse leak (R1.6, K7)

**Files:** `kernel/syscall_proc.c:92-136`, `tests/test_frames.c`, `tools/verify.sh`

SPAWN's reuse snapshot reads only `caps.vm` (`:122-132`), so a frame a past life named *only* by a cap (`caps.caps[child][s].obj`) is dropped without teardown when the reference is wiped at `:133-136`. FORK (`:207-222`) and QCREATE (`:77-92`) already include `caps.caps`.

- [ ] **Step 1: Failing test.** A spawn/reap loop leaves the frame bitmap unchanged.
- [ ] **Step 2: Confirm it fails.**
- [ ] **Step 3: Include `caps.caps`** in SPAWN's snapshot, matching FORK's shape.
- [ ] **Step 4: Proven red** by reverting the snapshot line. Gate the test.
- [ ] **Step 5: Commit** `fix(proc): reclaim cap-only frames on SPAWN slot reuse`.

## Task 1.8 — FORK child stack and resume PC (R1.7, K5)

**Files:** `kernel/syscall_proc.c:256-257`, `tests/test_v2ipc.c`, `tools/verify.sh`

- [ ] **Step 1: Failing test.** A FORK vector asserts the child resumes at the parent's post-`ecall` PC (net parent+4, not the current +8) and that the child's stack lies in its **own** region (Task 1.1).
- [ ] **Step 2: Confirm it fails.**
- [ ] **Step 3: Fix both** — set the child's `sepc` to the post-ecall PC already computed by dispatch (`kernel/syscall.c:153`), and map the child's own stack window.
- [ ] **Step 4: Proven red** by restoring `+4`. Gate the vector.
- [ ] **Step 5: Commit** `fix(proc): correct FORK resume PC and child stack`.

## Task 1.9 — ELF_CHECK pointer validation (R1.8, K4)

**Files:** `kernel/syscall_proc.c:40-42`, `kernel/caps.h:451-468`, `tests/test_elf.c`, `tools/verify.sh`

`V2_INV_ELF_CHECK` passes the user pointer and count straight into `v2_elf_ok`, which indexes `ph[i]` for `i<n` with no range or alignment check — an unbounded S-mode read. `ELF_MAP` already does this correctly (`:53`).

- [ ] **Step 1: Failing test.** `tests/test_elf.c` adversarial vectors: misaligned `a2`, `a2` in the kernel VA range, `n` beyond `V2_ELF_MAX_PHNUM`, and an array crossing the caller's mapped window — each must be `V2_ERR_INVALID`.
- [ ] **Step 2: Confirm they fail** (the current code reads memory).
- [ ] **Step 3: Range/alignment-check** the array with the existing `v2_recv_range_ok` before dereferencing, and cap `n` at `V2_ELF_MAX_PHNUM`.
- [ ] **Step 4: Proven red** by removing the check. Gate the vectors.
- [ ] **Step 5: Commit** `fix(proc): validate the phdr pointer in ELF_CHECK`.

## Task 1.10 — cryptblk reachable: the qube handoff (R1.9, S10)

**Files:** `kernel/kboot.c:126-132`, `userspace/cryptblk/v2_main.c:383`, `userspace/vault/v2_main.c:713`, `tools/verify.sh`

Every service is booted into qube 0 (`kernel/kboot.c:126-132`), but `crypt_get_seed` requires the vault's reply from qube 6 and vault's RANDOM arm requires the request from qube 7 — so cryptblk parks and never serves. The gate pins that dead state with an inverse assertion.

- [ ] **Step 1: Decide and pin the qube assignment** (assign the qubes the handoff expects, rather than relaxing the two equality checks — qube separation is the point), and write the intended qube table down next to the boot code.
- [ ] **Step 2: Failing test.** Flip `tools/verify.sh`'s `LIVE: tid=9 ok` inverse pin to a positive assertion — it must fail now.
- [ ] **Step 3: Implement** the boot-side qube assignment; keep the two `sqb != 6u` / `req_qb == 7u` checks as the real policy.
- [ ] **Step 4: Confirm green** and that the pin is now positive (`LIVE: tid=9 ok` present), with the message updated to name S10 as fixed.
- [ ] **Step 5: Commit** `fix(boot): give vault and cryptblk the qubes their handoff requires`.

## Task 1.11 — Follow-on: convert vault and gui to the DMA window (R1.4, K3)

**Files:** `userspace/vault/v2_main.c:344-394`, `userspace/gui/virtio_input.c:55-188`, `userspace/net/v2_main.c`

Tracked here, executed after Task 1.5: `vault` (tid 8) and `gui` (tid 10, whose rings live in the ELF's own `.bss`) still program devices with raw PAs, and the never-linked `net`/`block` drivers still call the deleted `iommu_*` facade. Each is the same conversion as Task 1.5 and gets its own task when this phase is executed — listed here so the requirement has one home and cannot be silently dropped.

- [ ] **Step 1: Convert `vault`**, then `gui`, one commit each, each with a negative submit vector.
- [ ] **Step 2: Fix or delete the never-linked drivers' `iommu_*` calls** so the tree contains no dangling declaration.
- [ ] **Step 3: Confirm** the tree has no remaining `V2_INV_FRAME_PA` caller outside the kernel.

---

## D3 — `kernel/arch/` + `kernel/core/` (deferred, by owner ruling)

The spec proposed deleting them or making them the single page-table builder. **Deferred:** they are the owner's untracked WIP and they are not compiled (no wildcards in `kernel/Makefile:26-27`, and the gate never references them), so they cannot become a second source of truth today. They stay untouched. Half of D3 — "there is one page-table builder" — is satisfied for the shipped kernel; the stale `NTHREADS 10` copy is inert. Revisit when the WIP lands.

## Task ordering

1.1 → 1.2 → 1.3 are independent of each other and of the rest. 1.4 must precede 1.5. 1.6 depends on 1.3 (it reuses the revocation path). 1.7, 1.8, 1.9 are independent. 1.10 is independent of all of them. 1.11 must follow 1.5.

## Phase 1 exit criteria

- No two threads share a writable stack region, proven by a host test and a QEMU cross-thread-read fault.
- Each device owner maps exactly one device page, proven by a host test.
- A destroyed or faulted thread retains no authority: no IRQ route, no enabled PLIC bit, no device leaves.
- The frame pool returns to baseline across fault, spawn-reuse and fork cycles, proven by tests.
- No driver can name a frame it does not own in a device descriptor, proven by a negative submit vector; no `iommu_*` declaration and no "IOMMU-isolated" claim survives in the tree.
- `cryptblk` answers on boot and the gate asserts `LIVE: tid=9 ok` positively.
- The gate is green, and each task's injected fault is demonstrated to turn it red.

## Self-review (plan vs spec)

- **Spec coverage:** R1.1→1.1, R1.2→1.2, R1.3→1.3, R1.4→1.4 + 1.5 + 1.11, R1.5→1.6, R1.6→1.7, R1.7→1.8, R1.8→1.9, R1.9→1.10. D3 → the explicit deferred note above. No requirement is unmapped.
- **Review Focus:** items 1–5 map to Tasks 1.1, 1.3, 1.4/1.5, 1.6, 1.9 — each has an explicit vector.
- **Type/name consistency:** `vm_ustack_register`/`vm_ustack_top`, `irq_unbind`/`irq_plic_disable`, `vm_clear_device_leaves`, `V2_INV_DMA_SUBMIT`, `struct v2_dma_desc` are introduced once and used with the same names below.
- **Proportion:** each task is a small, independently reviewable change with its own test cycle; the DMA work is split because a reviewer can reject the driver conversion while accepting the mechanism.
