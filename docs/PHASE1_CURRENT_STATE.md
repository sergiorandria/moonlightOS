# Phase 1 — current-state evidence (read-only investigation, 2026-10-17)

Branch `dev` @ 064022f. Every claim cites `file:line`. Gathered by a read-only explore
subagent; citations were spot-checked by the controller.

## A. User address-space construction (kernel/vm.c, kernel/linker.ld)

- Sv39, 3-level. Tables are **static arrays** in `kernel/vm.c:30-35`:
  `root_pt_t[V2_CAP_THREADS][512]`, `l1_t[...][512]`, `l0_u_t[...][512]` (per-thread);
  **shared** `l1_m[512]`, `l0_k[512]`, `l0_frames[512]`.
- `pagetable_init()` `kernel/vm.c:46-151`, built once pre-MMU at `kernel/kboot.c:44`.
- `v2_satp_of(t)` `kernel/vm.c:368-371`; `build_child_vspace()` `kernel/vm.c:379-401`
  (zeroes the child's 3 tables, re-wires indices 1/4/8 + root[0]->`l1_m`, root[2]->own `l1_t`).
- **The defect:** `kernel/vm.c:110-116`
  ```c
  for (int t = 0; t < NTHREADS; t++) {
      l1_t[t][1] = pte_table(l0_k);
      l1_t[t][2] = pte_leaf(0x80400000UL, PTE_R | PTE_X | PTE_U | PTE_A);          /* :113 */
      l1_t[t][3] = pte_leaf(0x80600000UL, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);  /* :114 */
      l1_t[t][4] = pte_table(l0_u_t[t]);
      l1_t[t][8] = pte_table(l0_frames);
  ```
  Line 113 = 2 MB RX `.utext`; line 114 = 2 MB RW `.udata` **mapped identically into all 11
  threads** → any thread can read/write every other thread's data and stack.
- No per-tid stack pool. User stacks are static arrays in `kernel/user.c:590-610`
  (`ustack_a/b/m/cap/fw/net/qrexec[8192]/adminvm/vault/crypt[8192]/gui[8192]`), each
  `__attribute__((section(".ustack"), aligned(16)))`; tops stashed into `u_sp[t]` at
  `kernel/kboot.c:33-43` (`uint64_t u_sp[NTHREADS]` at `kernel/sched.c:51`).
- `kernel/linker.ld:19-22`: `UBASE_TEXT=0x80400000`, `UBASE_DATA=0x80600000`;
  `.utext : { *(.utext*) }` then `.udata : { *(.udata*) *(.ustack*) }` — **there is no
  separate `.ustack` output section**, so stacks land inside the shared writable megapage.
  No section permissions in the linker script; permissions come only from `vm.c` flags.
- `kernel/kernel.h:175-180` declares `vm_ustack_register` / `vm_ustack_top` / `uaccess_ok`
  ("each thread maps only its own stack window") — **no definitions exist anywhere**.
  `kernel/kernel.h:7-12` self-declares "ASPIRATIONAL / NOT YET WIRED"; the live header is
  `kernel/kinternal.h` (`kernel/kernel.h:9`).

## B. Frame pool

- `uint8_t frame_bitmap[V2_FRAME_TOTAL]` `kernel/vm.c:158` (1=free, 0=used);
  `frame_pool_init()` `:163-169`; `frame_alloc()` `:171-187`; `frame_free()` `:189-204`
  (fail-closed double-free guard, zeroes the page); `frame_zero()` `:210-215`;
  `frame_alloc_slot()`/`frame_mint_slot()` `:304-345`.
- **No per-qube/per-thread ownership live.** `frame_alloc()` takes no owner. Owner tracking
  exists only in `kernel/frames.h` (`v2_frames_t.owner[]`), used only by host tests and the
  aspirational `kernel/kernel.h` — no kernel `.c` includes it.
- Freeing is **explicit-list driven**: `frame_teardown_owned()` `kernel/syscall_mem.c:67-117`
  → `frame_release()` `:32-53`; called by SPAWN/FORK/QCREATE reuse, EXEC, QDESTROY.
  **The fatal-fault path does not call it.**
- MAP path: `kernel/syscall_cap.c:45-64` → `v2_map()` then `v2_pte_install()`
  (`kernel/vm.c:235-251`, writes `l0_u_t[t][vpn]`) + `v2_sfence_all()`.
  ELF: `kernel/elf.c:29-69` `v2_elf_map_page()`; `v2_elf_load()` `:83-142`; rollback `:72-81`.

## C. Device / MMIO / IRQ (kernel/device.c, kernel/irq.c)

- **Every driver maps all 8 virtio transport pages.** `kernel/vm.c:79-99` builds
  `l0_netmmio/blkmmio/rngmmio/kbdmmio/mousemmio` each mapping `VIRTIO0_BASE + k*0x1000`
  for `k=0..7` (RW/U). Wire-up `kernel/vm.c:121-147` (`t==6`, `t==9`, `t==8`, `t==10` …).
  So every device's transport page is reachable from every driver's leaf.
- "Device leaf" is informational: `kernel/dev_leaves.h:17-43` `dev_leaf_desc_t {owner, vpn1,
  pages, virtio_id}` — a `const` table, only a count check reads it (`kernel/kboot.c:22`).
  Aspirational `enum vm_leaf` / `vm_dev_leaf_pte()` in `kernel/kernel.h:157-167` — undefined.
- IRQ API `kernel/irq.h:34-37`: `irq_init`, `irq_bind`, `irq_lookup`, `irq_plic_enable`.
  **There is no `irq_unbind` and no `irq_plic_disable` anywhere in the kernel**
  (only `userspace/drivers/plic.c` has `plic_disable`/`plic_unbind`).
  `irq_bind()` `kernel/irq.c:95-124`; `irq_lookup()` `:126-145`; `irq_plic_enable()`
  `:165-198` (one-way: sets priority/enable/threshold). `irq_trap()` `:211-286`.
- **Teardown touches nothing IRQ-related.** `QDESTROY` `kernel/syscall_qube.c:224-254` clears
  frames/PTEs/state and zeroes `qube_of`; `irq_routes[]` and the enabled PLIC line stay;
  `irq_trap()` still ORs `notify` into the (now `T_DEAD`) slot.
  Device leaves are cleared only later, when `build_child_vspace` zeroes `l1_t`
  (`kernel/vm.c:385-386`).
- `device_init()` scans `ti=0..7` (`kernel/device.c:70-78,128-144,163-174`) and stores only
  `irq = 1 + ti` (`kernel/device.c:28-33`) — the transport index is recoverable as `irq-1`
  but the per-device page is never produced.

## D. DMA / IOMMU claims (abi/iommu.h)

- `userspace/abi/iommu.h:5-26` declares `MAX_IOMMU_WINDOWS 16`, `iommu_window_t`,
  `iommu_state_t`, and `iommu_map/unmap/check/flush` (`:23-26`).
- Declarations are referenced by compiled-but-**never-linked** userspace:
  `userspace/drivers/virtio_net.c:13` (`:97,122,317`) and `block.c:30` (`:520,594,752`);
  `DRV_OBJ` feeds only the `drivers:` compile target (`userspace/Makefile:28-33,138-142`),
  never a shipped ELF.
- **No definition of any `iommu_*` function exists in any `.c`** → no bounce window, no
  descriptor validation, no isolation. `abi/iommu.h` is a facade.
- The kernel hands out **raw** PAs: `V2_INV_FRAME_PA` `kernel/syscall_mem.c:202-221` returns
  `V2_FRAME_PHYS_BASE + frame*4096`; cryptblk programs the device directly with it
  (`userspace/cryptblk/v2_main.c:822-827`, `:843`).
- "IOMMU-isolated" claims: `docs/NETWORK_ARCHITECTURE.md:5,111,113`,
  `docs/QUBES_ISOLATION_PLAN.md:51,127`, `docs/PRODUCTION.md:33,66`. Already flagged by
  `docs/PRODUCTION_READINESS.md:75` (K3) / R1.4 `:159`.

## E. Process lifecycle (syscall_proc.c, syscall_qube.c)

- **SPAWN** `kernel/syscall_proc.c:71-173`: finds `T_DEAD` slot `:95-103`, stamps
  `qube_of[child]=qube_of[cur]` `:116`, snapshots the previous life's frames **from `caps.vm`
  only** `:122-132`, `frame_teardown_owned` each, clears `caps.caps[child][*]` and
  `caps.vm[child][*]` `:133-136`, `build_child_vspace` `:139`, resets, `v2_elf_load`,
  `v2_pte_sync`. **Gap (K7):** frames a past life named *only* by a cap (`caps.caps[child][s].obj`,
  e.g. an unmapped `PT_ALLOC` frame) are never torn down before the reference is wiped → leak.
  FORK `:207-222` and QCREATE `:77-92` *do* include `caps.caps` in their snapshot; SPAWN does not.
- **FORK** `kernel/syscall_proc.c:174-265`: `regs[2] = u_sp[child]` `:256` (child's own stack
  top, inside the shared megapage); **`sepc = threads[cur].sepc + 4` `:257`** — but dispatch
  already advanced the parent by 4 (`kernel/syscall.c:153`), so the child resumes at
  parent+8 net (K5). No child stack mapping is created.
- **Fatal fault** `kernel/syscall.c:243-266` (default of `s_trap_handler`): prints and sets
  `threads[cur].state = T_PARKED` `:261`, then reschedules. **Not `T_DEAD`; no frames or caps
  reclaimed** (K6). Store faults are intercepted as COW breaks earlier
  (`kernel/syscall.c:195-239`).
- **QDESTROY** `kernel/syscall_qube.c:136-260`: caller must be a member or hold a QX cap
  `:163-167`; label 0 rejected `:158`; drops the qube's queued IPC `:180-215`; per thread
  snapshots frames from `caps.vm` **and** `caps.caps` `:233-242`, tears them down `:243-244`,
  clears every frame-window PTE `:245-246`, `state=T_DEAD`, clears wait/ipc/notify, zeroes
  `qube_of` `:247-252`. **Not revoked:** IRQ routes, PLIC enable bits, device leaves (D1).

## F. ELF loading

- **`V2_INV_ELF_CHECK` dereferences an unchecked user pointer** `kernel/syscall_proc.c:40-42`
  → `v2_elf_ok((int)a1, (const v2_phdr_t*)a2, a3)` (`kernel/caps.h:451-468`), which indexes
  `ph[i]` for user-supplied `n` with no range/alignment check (`:462`). Contrast ELF_MAP
  `:53`, which *does* call `v2_recv_range_ok`. Unbounded S-mode read (K4).
- Segments are placed at vpn = `(p_vaddr - V2_U_END) >> 12` (`kernel/elf.h:176`),
  `V2_U_END = 0x80800000` (`kernel/ipc.h:36`), into the per-thread `l0_u_t`.

## G. Duplication (kernel/arch/, kernel/core/)

- `kernel/arch/`: `hal.h`, `hal_test_stub.c`, `riscv/riscv_hal.c` (396 lines).
  `kernel/core/`: a README only.
- **Untracked** (`git ls-files` empty) and **not compiled** (`kernel/Makefile:26-27` lists
  `SRC_C`/`SRC_S` explicitly, no wildcards; `tools/verify.sh` never references them).
- `kernel/arch/riscv/riscv_hal.c` holds a **second, stale page-table builder** duplicating
  `vm.c`: `pagetable_init()` `:141-195`, `hal_map_leaf`/`hal_unmap_leaf` `:223-259`,
  `build_child_vspace()` `:267-291`, `v2_cow_write_protect()` `:300-316`, duplicate device
  discovery `:354-396`. Stale: `NTHREADS 10` `:69` (live is 11) and it lacks the RNG/GUI/input
  leaves. Inert, but a second source of truth if ever wired (D3).
- **User ruling (this session): these are intentional WIP — leave untracked and untouched.**

## H. Tests

- `tests/test_frames.c` (tracked): pool alloc/exhaust/reserve/double-free `:13-64`, owner
  tracking `:66-92`, `v2_revoke_frame` `:97-130`, 100× destroy cycle `:135-164`.
- `tests/test_v2ipc.c` (tracked): endpoint/length/range validation `:21-44`, queue FIFO/
  fail-closed `:46-95`, cross-EP isolation `:97-124`.
- `tests/test_elf.c` (tracked): good-image plan/load `:162-204`, ~33 malformed-header reject
  classes `:206-246`, rollback on exhaustion `:249-296`, 200k+ mutation fuzz `:335-364`.
- **No test asserts two threads' stacks do not alias; none covers FORK, fatal-fault
  reclamation, or ELF_CHECK pointer validation.**

## I. False claims to fix

- `kernel/user.c:8-12` — "*the two threads share no writable memory (separate stacks; text is
  RX)*" is **false**: `kernel/vm.c:114` maps one writable 2 MB page into every thread and
  `linker.ld:22` folds `ustack_*` into `.udata` (K1; `docs/PRODUCTION_READINESS.md:73`).
- "Exclusivity asserted at boot" comments — **no code emits such a marker** (repo-wide grep
  finds only comments): `kernel/vm.c:120,126,133,139-140`, `kernel/device.c:48,54`,
  `kernel/kinternal.h:128`, `docs/DEVICE_ABSTRACTION.md:237`.
  `tools/verify.sh:383` explicitly records that the "MMIO-leaf asserts" marker set "no longer
  exists, so gating it would fail on phantom markers."

## J. Capacity

| Limit | Value | Defined at |
|---|---|---|
| `NTHREADS` | 11 | `kernel/kinternal.h:23` (stale `10` in `kernel/arch/riscv/riscv_hal.c:69`) |
| `V2_CAP_THREADS` | 11 | `kernel/caps.h:64` |
| `V2_CAP_SLOTS` | 64 | `kernel/caps.h:58` |
| `V2_VPN_SLOTS` | 32 | `kernel/caps.h:65` |
| `V2_FRAMES_MAX` / `V2_FRAME_TOTAL` | 128 | `kernel/caps.h:57` / `kernel/kinternal.h:107` |
| `V2_NEP` (endpoints) | 11 | `kernel/ipc.h:23` |
| `V2_QUBES_MAX` | 9 | `kernel/qube.h:16` |
| `V2_IPC_Q` | 32 | `kernel/ipc.h:21` |
| `V2_MSG_MAX` | 4 | `kernel/ipc.h:20` |
| `V2_ELF_MAX_PHNUM` | 8 | `kernel/elf.h:50` |
| Proof bounds `V2_D` | `max_frames=128`, `max_slots=64` | `kernel/isabelle/V2_D.thy:19-23`, matching shipped 128/64 (`kernel/caps.h:57-58`); `verify.sh` `[2a/4]` gates drift |

`V2_CAP_THREADS`/`NTHREADS`/`V2_NEP` are coupled by `_Static_assert` (`kernel/kinternal.h:43-44`).

## Could not determine

- No live runtime emitter for the "MMIO-leaf exclusivity gates" (confirmed no `.c` prints such
  a marker; `verify.sh:383` agrees). The QEMU section beyond lines 370-460 was not read line-by-line.
- Whether every `scause` fault value funnels through the same `default:` park (only
  `kernel/syscall.c:60-268` cases 8/9/13/15/default read; `trap.S` not traced).
- Whether `frame_teardown_owned`'s "no live reference anywhere" scan can race the single-hart
  trap path.
- Full proof-claim status of `kernel/isabelle/*.thy` beyond the `V2_D` divergence.
