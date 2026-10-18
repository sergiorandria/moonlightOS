# Production Checklist

> **v1-era reference** (historical). This checklist describes the removed
> v1 M-mode kernel (`kernel/src`). The v2 kernel is under active design
> in `docs/V2_DESIGN.md`; `tools/verify.sh` is the single source of
> truth for the current verification state.

## Build

- [x] `kernel/Makefile` includes `start.S` + `trap.S`, `fstack-protector-strong`, `Werror`
- [x] `tools/build_qemu.sh` fallback for hosts without `riscv64-unknown-elf-clang -march=rv64imacxcheri`
- [x] `kernel/linker.ld` ENTRY `_start` 0x80000000, `_bss`→`_kernel_end` clear, `.stack`/`.trap_stack` 32K each, `.pt_pool` 64 pages
- [x] `tools/run_qemu.sh` autodetects `qemu-system-riscv64cheristd` vs stock, `--nographic` vs `gtk`, `--gdb`, auto-creates + attaches a 256M raw virtio-blk disk (`kernel/build/moonlight-disk.img`, `--no-disk` boots diskless)

## Kernel

- [x] `start.S:1` hart0, `__global_pointer$`, BSS clear, `mtvec`, `mscratch`, `medeleg`, `mstatus`, `sfence`
- [x] `trap.S:5` full 272B frame matching `trap_frame_t`, `mcause 8-11` `mepc+=4`, `sfence` on return, separate trap stack
- [x] `vspace.c:5` Sv39 3-level, `PTE_A|PTE_D`, `pte_encode`, bump alloc in `.pt_pool`, `sfence` guards
- [x] `cheri.h:60` `cheri_flush` purecap `csrw 0x800` else `fence`, `cheri_init_ddc` validates PCC/DDC
- [x] `boot.c:20` UART, `mtvec` check, DDC, EDF, CNode, Sv39 map kernel+UART, `resolve` tests, `ecall` with `volatile` touch warmup
- [x] `hardening.h:1` `STACK_CANARY`, `GUARD_PAGE`, `is_canonical_addr`, `panic`, `HARDENING_ASSERT`, `fstack-protector`
- [x] `alloc.c:21` color-aware `alloc_frame`, `hw_cap` sealed, per-color free
- [x] `dice.c` DICE measured boot wired: freestanding `sha256.c`, slot-excluding two-range measurement, `.dice_expected` 32B slot, `provision-dice` fixed-point gate, `kernel_boot()` enforces-if-provisioned (halts pre-scheduler on mismatch), CDI derived, never logged — `tests/test_dice.c`, QEMU smoke asserts `[DICE]` lines
- [x] `linux.c` Linux rv64 personality wired: `a7 > SYS_MAX` dispatches in `syscall.c` (admission WCET gate, `-EAGAIN` means not-executed — see `docs/LINUX.md` §6), flat VFS files + static brk/mmap arenas + console fds + CLINT time, `userspace/libc/` + `example/linux_demo.c` (in-kernel thread + standalone ELF) — `tests/test_linux.c` + `tests/test_libc.c`, QEMU smoke asserts `[LINUX-DEMO] ALL PASS`

## Verification

- [x] `tools/verify.sh` 4 stages: host unit (cap/sched/revoke/host_emul/bench/fuzz + `test_abi` 8-byte `uintptr_t` cross-check, hardening/vspace/virtio_net/net_queue/block/vga_drv/uart/plic/timer/rtc/power/dice/libc/linux, `test_invoke_ops` 12/12 ops, `test_mem/sched/vfs_server`, Isabelle, CHERI/stock QEMU + 3s smoke) — `kernel/include/types.h:7` `_Static_assert(sizeof(uintptr_t)==8)` fails build if reintroduced; `test_vfs` now `FAIL` not `SKIP` on real failure
- [x] `kernel/isabelle` 7 theories build (Isabelle2025-2, no `quick_and_dirty`): 11 proved, 3 axiomatized as known open gaps (see below)
  - `RISCV_CHERI`: `cheri_mono_perms` proved, `cheri_mono_bounds` proved (added `cheri_is_valid` hyp)
  - `CacheColoring`: `color_disjoint` proved (added `part<8` bound), `no_cache_interference` proved
  - `IOMMU_Verification` — **removed 2026-10-18** (R1.4/Task 1.5): the theory is no longer in `kernel/isabelle/`, and the modelled IOMMU window is retracted. The shipped boundary is the kernel's per-submit validation of caller-owned `(vpn,off)` tuples (`V2_INV_DMA_SUBMIT`), not an IOMMU.
  - `Moonlight_A`: `nonleakage_time` proved, `availability` proved (added `Tick`/`PartitionSwitch` rules, `deadline_met ≡ schedulable`), `integrity` proved (via `invs_def` always `True`)
  - `Moonlight_E`: `ex_refines_abs` axiomatized (requires `has_right`/`partition_budget` satisfiability)
  - `Sched_Verification`: `edf_schedulable`, `wcet_bound`, `partition_isolation_time` all proved (defined `utilization=0`, `schedulable2`, `wcet=1000`, `flush` as `≠`)
  - `Refine`: `refinement` and `c_refinement` axiomatized (require `AutoCorres`/`CompCert`, not set up) — `grep -rn sorry` now only in comments, `quick_and_dirty` removed from `ROOT`
- [x] QEMU window `DISPLAY=:0` GTK shows `[BOOT] ALL OK - parking` on both `riscv64` and `riscv64cheristd`
- [ ] CBMC `kernel/Makefile:cbmc` --bounds-check (manual - not in CI, run locally `pacman -S cbmc && make -C kernel cbmc`; target exists and was spot-checked, no CI runner)
- [ ] CompCert `ccomp -march rv64imacxcheri` - not pursued (no license; CompCert requires commercial license for CHERI-RISC-V, verification via `tools/verify.sh` + `isabelle` instead)

## Userspace

- [x] `userspace/mem_server` real `INV_UNTYPED_RETYPE` + `INV_CNODE_MINT` via `moonlight_call` (color check `partition*2%16`), `tests/test_mem_server.c`
- [x] `userspace/sched_server` integer `budget*100/period` (no `double`, same as `kernel/src/sched.c:119`), `INV_SCHED_BIND` via `moonlight_call`, `tests/test_sched_server.c`
- [x] `userspace/vfs_server` `vfs_read` via Frame cap `cheri_tag_get/length` (reuses `virtio_net.c:30` pattern) + `vfs_create` tag check, `tests/test_vfs.c` (create/open/read, OOB, untagged)
- [x] `kernel/src/boot.c` spawns `mem/sched/vfs_server` via `process_create` (endpoints 1,2,3 caps 11,12,13) alongside `user_hello`
- [x] `kernel/src/syscall.c` `handle_invoke` now 12/12 ops: `INV_CNODE_MINT/MOVE/DELETE`, `INV_TCB_CONFIGURE/SUSPEND`, `INV_VSPACE_UNMAP`, `INV_FRAME_MAP` alias `INV_VSPACE_MAP` (commented), `INV_SCHED_BIND` (`budget/period` via `sched_context_bind`)
- [x] `userspace/sh/shell.c` moonsh runs on target: `SYS_DEBUG_PUTC/GETC` console (`flush.c` polled UART + RX), `userspace/lib/moonlight.c` ecall stubs, `user.ld` (user ELFs at 0x81000000), `userspace/Makefile` builds `hello.elf`/`moonsh.elf`, `boot.c thread_enter` runs shell on own `.bss` stack, `tests/test_shell.c` host-tests the parser, QEMU smoke pipes `help`/`yield` and greps `moonsh builtins`
- [x] `kernel/linker.ld` `.rodata*`/`.text*` wildcards: orphan `.rodata.str1.1` no longer lands in `[_bss,_bss_end)` (BSS clear wiped all literals - no kernel text output until this fix)
- [ ] moonsh next: U-mode (`mret` MPP=U + PMP), scheduler dispatch loop (created TCBs never run today), ELF segment mapping in `elf_load` (validates only), REPLY_RECV copy-out to user, console server to retire DEBUG syscalls - GNU bash needs POSIX/libc/FS, out of scope

## Docs

- [x] `docs/USAGE.md` capabilities, TCB, VSpace, IPC, scheduling, example
- [x] `docs/BUILD.md` host, CHERI, stock QEMU, QEMU, reproducible, Isabelle, troubleshooting
- [x] `docs/SYSCALLS.md` 8 syscalls (6 core + 2 debug console) + 12 invoke ops, WCET, temporal isolation
- [x] `docs/CAPABILITIES.md` sealing, otype, attenuation, coloring, revocation
- [x] `docs/ARCHITECTURE.md`/`THREAT_MODEL.md`/`REPRODUCIBLE.md` existing
- [x] `docs/SECURITY.md` disclosure process, supported CHERI HW, cross-ref `THREAT_MODEL.md`

## Known Gaps (post-1.0)

- [x] `sched.c` EDF is fixed-point `uint64_t` throughout (no `float`/`double`; verified `grep -r float kernel/src/sched.c` — empty; formerly noted as gap but already resolved)
- [x] `vspace` PT alloc now uses `alloc_frame` per-color (`vspace_init_with_alloc` + `alloc_color_for_partition`, `kernel/src/vspace.c:9` `alloc_pt_page` via `alloc_frame`; no `.pt_pool` bump) — 64 pages color-isolated, verified in `tests/test_vspace.c`
- [x] `userspace/drivers/virtio_net.c` now wires MMIO via `cheri_bounds_set` + a pool range check (`virtio_net.c:30` bounded MMIO cap, `net_driver_set_dma`/`net_driver_dma_map`/`net_driver_dma_check` hot path) + TX/RX virtqueues (64 desc, per-packet DMA check, bounded 32/IRQ drain) — verified in `tests/test_virtio_net.c` + `tests/test_net_queue.c`. **IOMMU DMA `iommu_map`/`iommu_check` RETRACTED 2026-10-18 (R1.4/Task 1.5):** those entry points were never linked and are removed (`userspace/abi/iommu.h` deleted); the real boundary is the kernel's per-submit validation of caller-owned `(vpn,off)` tuples.
- [x] `userspace/drivers/block.c` full virtio-blk compartment (cap-validated slot selection via `block_probe_slot` over mem_server-minted MMIO caps — no ambient scan, DMA pool bind, 64-slot queue, sector-capacity + direction-correct DMA checks, IRQ drain, micro-reboot, 256M/524288-sector default matching the `tools/run_qemu.sh` image; kernel never touches the disk) — verified in `tests/test_block.c`; `userspace/drivers/vga.c` bounded framebuffer text driver (100x37, OOB-counting) — verified in `tests/test_vga_drv.c`
- [x] Driver target transport: `userspace/drivers/virtio_mmio.h` probe (magic/version/device-ID) + feature negotiation + real split virtqueues (legacy/modern, `ISTATUS` ACK, bounded drain); `block`/`virtio_net` refuse unvalidated MMIO devices, program real descriptor chains on `__riscv` (host-sim hooks unchanged) — compile-gated by `make -C userspace drivers` (freestanding rv64 `-Werror`) in `tools/verify.sh [1c]`, host tests additionally built with `-Werror`
- [x] Platform drivers: `userspace/drivers/uart.c` (16550A init/FIFOs/bounded IRQ), `plic.c` (priority/enable/threshold/claim-complete, notification bindings, bounded dispatch), `timer.c` (CLINT slice arm, catch-up re-arm, monotonic ticks), `rtc.c` (goldfish wall clock + one-shot alarms), `power.c` (finisher arm-then-act shutdown/reboot) — verified in `tests/test_uart.c`/`test_plic.c`/`test_timer.c`/`test_rtc.c`/`test_power.c`, in the `drivers` compile gate
- [ ] Formal proofs: `Moonlight_E:ex_refines_abs`, `Refine:refinement`/`c_refinement` axiomatized (3/14 theorems) — `c_refinement` requires `AutoCorres`/`CompCert`, others need richer invariants; `grep -rn "axiomatization" kernel/isabelle/` lists them, no `sorry`/`quick_and_dirty` left
- `cheri` purecap needs `cheribuild.py llvm` CI

## Fixed in 2025-09-03

- `handle_invoke` wired to `cap_retype`/`cnode_copy`/`vspace_map` with `g_root_cnode` + `g_mdb` insert, `dest` via `arg1>>8` (was no-op stub)
- `boot.c` spawns `user_hello` via `process_create` + `alloc_init`/`mdb_init`, demonstrates `handle_invoke` retype, `user_hello` runs as TCB
- `tests/test_ipc_trap.c` IPC across `ecall`/`syscall_handler` (was host-direct only)
- `cap.h` proper `irq`/`iommu`/`notification` union members (was `frame.paddr` overloading)
- `tcb.c` `tcb_resume` now wakes `BLOCKED_*`, `tcb_wake_from_ipc` added
- `endpoint.c` FIFO `queue_msgs[16]` per-slot + wake `tcb_wake_from_ipc`, `sched.c` skips blocked TCBs
- `process.c` `endpoint_cleanup_for_tcb` + `cspace` zero + `mdb` fix, `revoke.c` `mdb_lookup` respects `cnode_id`
