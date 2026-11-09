# MoonlightOS

S-mode microkernel for RISC-V, built spec-first and partially verified in
Isabelle/HOL. The v2 kernel runs in **S-mode under OpenSBI** and puts
userspace in **U-mode**; M-mode hosts only OpenSBI. The design lives in
`docs/V2_DESIGN.md`; every board-verified claim is labelled BUILT there.

The v1 M-mode kernel (`kernel/src` + `kernel/include`, and the parallel
`v2/` tree) was removed on 2026-09-14: this repo is now the single v2
codebase. The v1 userspace feature set survived via the frozen ABI
headers in `userspace/abi/` and the freestanding C library.

## Quick Start

```bash
tools/verify.sh          # host tests + kernel build + Isabelle + QEMU smoke
make -C kernel           # v2 kernel -> kernel/build/moonlight.elf (S-mode)
make -C userspace        # freestanding rv64 userspace ELFs + libc
tools/run_qemu.sh        # boots under OpenSBI (-bios default)
tools/run_qemu.sh --nographic
tools/run_qemu.sh --gdb  # GDB on :1234
```

## Structure (single codebase)

- `kernel/` - v2 S-mode kernel: `kboot.c` (boot orchestration, Sv39 U-bit
  tables, stvec traps, SBI console + timer, round-robin scheduler, blocking
  rendezvous IPC `SEND/RECV` + `NOTIFY/WAIT`, fault containment), `user.c`
  (in-kernel U-mode demo: the compositor client plus the capability and
  stack-isolation probe), `vm.c`/`caps.h`/`ipc.h`/`qube.h` (host-tested
  mechanism), `elf.c`/`elf_loader.c`, `start.S`, `trap.S`, `linker.ld`.
  Build via `make -C kernel` (stock clang, rv64imac).
- `kernel/isabelle/` - session `V2`: `V2_A` (threads/scheduler),
  `V2_B` (modes M/S/U, isolation, console, faults), `V2_C` (IPC integrity,
  notifications, PCI/display bind), `V2_D` (capability authority confinement,
  spec), `Qubes_A`-`Qubes_D` (Qubes labels, policy and denial-of-service
  isolation). Built by `isabelle build -D kernel/isabelle -v`.
- `userspace/` - freestanding rv64 userspace: `abi/` (standalone copy of the
  v1 ABI headers: types, cap, cheri, iommu, vspace, linux_abi), `lib/`
  (`moonlight.h` API), `libc/` (Linux-compatible freestanding rv64 C library),
  the boot services `mem_server`, `console`, `tty`, `vault`, `cryptblk`,
  `gui`, the `sh/moonsh` shell, `example/` (`hello`, `ls`, `cat`, `echo`,
  `linux_demo`), and the driver compartments (`uart`, `plic`, `timer`, `rtc`,
  `power`, `block`, `vga`, `virtio_net`) validated against the ABI headers.
  `qrexec_server`, `adminvm`, `firewall`, `net`, `vfs_server` and
  `sched_server` are staged, not in the boot image
  (`userspace/STAGING.md`). See `docs/BUILD.md` for the build gates.
- `tests/` - host-sim unit tests; `tools/verify.sh` is the single verification
  entry point (host unit tests, production gates, Isabelle, kernel build,
  QEMU smoke).
- `docs/` - `V2_DESIGN.md` (the live design + staged roadmap),
  `ARCHITECTURE.md`, `BUILD.md`, `PRODUCTION_READINESS.md`. The v1-era docs
  (`CAPABILITIES.md`, `LINUX.md`, `PRODUCTION.md`, `REPRODUCIBLE.md`,
  `SECURITY.md`, `SYSCALLS.md`, `THREAT_MODEL.md`, `USAGE.md`) describe the
  removed v1 M-mode kernel and are kept as historical reference; their
  `kernel/src`/`kernel/include` paths no longer exist.

## What boots

`tools/run_qemu.sh` boots OpenSBI → the v2 kernel → U-mode services and two
in-kernel demo threads. The initrd spawns `mem_server` (tid 2), `shell` (1),
`console` (3), `tty` (4), `vault` (8, qube 6), `cryptblk` (9, qube 7) and
`gui` (10); every other thread stays in qube 0. The console renders through
`gui`, which owns the display; thread 0 sends the `WM_CREATE`/`WM_FILL`/
`WM_TEXT`/`COMPOSE` demo calls and parks, while thread 7 runs the capability
probe (including a deliberate cross-thread stack read that must fault). The
shell reaches the `moonsh` prompt, accepts injected keyboard input, and
`poweroff` halts the machine through SBI SRST.

Transcript markers the smoke asserts include `satp Sv39 on`,
`K9: trap guard unmapped`, `entering U-mode`, `INPUT: kbd found`,
`INPUT: mouse found`, `GUI: bochs 800x600x32`,
`DEVMMIO: owner pages distinct`, `[spawn] ... ELF ok` for each service,
`Services: mem+console+tty+vault+cryptblk+gui up`, `GUI: desktop ready`,
`GUI: composed ok`, `CRYPT: rw ok`, `SHELL: moonsh prompt up`, and
`POWER: shutdown requested`.

## Verification (one door)

`tools/verify.sh` runs four stages: host unit tests (ABI, services, shell,
drivers, libc, v2 IPC/caps/qube, display) with ASan/UBSan pins and clang
static analysis; production gates (kernel TU budgets, linker layout, `user.c`
rodata ban, initrd freshness, model/C constant bridge); the Isabelle `V2`
session with an anti-vacuity gate; and the QEMU text smoke. CI runs
`verify.yml` (the full gate plus a dedicated Isabelle job) and `cheri.yml`
(a CHERI-toolchain kernel build). With the CHERI toolchain absent the run
ends `PARTIAL`; `EXIT=0` with every available stage `PASS` is the expected
local result.

## Docs

- [Contributing](CONTRIBUTING.md) - quality bar, gate rules, kernel budgets
- [v2 Design](docs/V2_DESIGN.md) - why v2, stage roadmap, BUILT entries
- [Architecture](docs/ARCHITECTURE.md) - current reality: kernel, proofs, userspace
- [Build](docs/BUILD.md) - host, kernel, userspace, verification, QEMU, troubleshooting
- [Staged services](userspace/STAGING.md) - what is deliberately not in the boot image
