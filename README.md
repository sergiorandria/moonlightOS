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
  `qrexec_server`, `adminvm`, `firewall`, `vfs_server` and `sched_server`
  are staged, not in the boot image (`userspace/STAGING.md`; `net` ships as
  initrd 6). See `docs/BUILD.md` for the build gates.
- `tests/` - host-sim unit tests; `tools/verify.sh` is the single verification
  entry point (host unit tests, production gates, Isabelle, kernel build,
  QEMU smoke).
- `docs/` - `V2_DESIGN.md` (the live design + staged roadmap),
  `ARCHITECTURE.md`, `BUILD.md`, `DEVICE_ABSTRACTION.md`,
  `PRODUCTION_READINESS.md`, `QUBES_ISOLATION_PLAN.md`, `TCP_DESIGN.md`.
  Everything else (the v1-era `CAPABILITIES.md`/`LINUX.md`/`USAGE.md`/
  `SECURITY.md` set, the sprint status reports, and the dated
  `docs/superpowers/specs/` notes) was removed with the v1 kernel it
  described.

## Memory budget

The shipped system runs in **32 MB of guest RAM**, which is the supported
floor (`tools/run_qemu.sh`, override with `MEM=64M` if needed). The physical
map is fixed: kernel image at `0x80000000`, per-thread stacks at
`0x81000000` (2 MB region), the 256×4 KiB frame pool at `0x81600000`, the
6 MB compositor arena at `0x81800000`, and the two window-surface segments
at `0x81700000`/`0x81E01000` plus the read-only RTC page at `0x81E00000`.
The map reaches `0x82000000`, the top of the 32 MB floor. The LFB is device
VRAM (`0x40000000`), not guest RAM.

## What boots

`tools/run_qemu.sh` boots OpenSBI → the v2 kernel → U-mode services and two
in-kernel demo threads. The initrd spawns `mem_server` (tid 2), `shell` (1),
`console` (3), `tty` (4), `net` (6), `vault` (8, qube 6), `cryptblk`
(9, qube 7) and `gui` (10); every other thread stays in qube 0, and app
compartments (tids 11–19) are spawned on demand by the desktop. The console
renders through `gui`, which owns the display; thread 0 sends the
`WM_CREATE`/`WM_FILL`/`WM_TEXT`/`COMPOSE` demo calls and parks, while
thread 7 runs the capability probe (including a deliberate cross-thread
stack read that must fault). The shell reaches the `moonsh` prompt, accepts
injected keyboard input, and
`poweroff` halts the machine through SBI SRST.

Transcript markers the smoke asserts include `satp Sv39 on`,
`K9: trap guard unmapped`, `entering U-mode`, `INPUT: kbd found`,
`INPUT: mouse found`, `GUI: bochs 800x600x32`,
`DEVMMIO: owner pages distinct`, `[spawn] ... ELF ok` for each service,
`Services: mem+console+tty+vault+cryptblk+gui+net up`, `GUI: desktop ready`,
`GUI: composed ok`, `CRYPT: rw ok`, `SHELL: moonsh prompt up`, and
`POWER: shutdown requested`.

## Packages

`moonsh` has a package manager (`pkg`) over the VFS. A package is one text
file in `/repo` (`<name>.pkg`) with a header (`NAME`/`VERSION`/`DESC`) and one
or more `FILE <path>` body sections; installing writes those files (payload
paths are confined to `/pkg/`, and a manifest that tries to escape is
rejected before anything is written) and records them in `/pkg/db`.

```
pkg avail              # packages in /repo
pkg info hello         # name, version, description, files, size
pkg install hello      # copy the payload into /pkg/...
hello                  # installed commands run (a script in /pkg/bin)
pkg list | pkg files   # installed packages and their files
pkg remove hello
```

An installed command is a shell script, so running it sources it — no process
is created. SPAWN takes an initrd index only (`kernel/syscall_proc.c`), so
native ELF packages need a path-based loader before `pkg` can ship binaries.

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
