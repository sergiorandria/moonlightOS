# Staged services (not shipped)

This directory keeps the services that are **not part of the boot image**.
They are not in `make -C userspace all` and not in `tools/mkinitrd.sh`, so
the kernel never spawns them. Do not describe them as shipped in docs or
comments; `docs/ARCHITECTURE.md` labels the packet plane accordingly.

| Path | Build rule | Gate coverage | Status |
|------|-----------|---------------|--------|
| `vfs_server/` | none (host test only) | `test_vfs` (§1) | staged |
| `sched_server/` | none (host test only) | `test_sched_server` (§1) | staged |
| `qrexec_server/` | `build/qrexec.elf` (explicit) | host `test_topology` over `services/topology.h` | staged |
| `firewall/` | `build/firewall.elf` (explicit) | host `test_netfw` over `fw.h`; `test_topology` pins its RPC/qube ids | staged |
| `adminvm/` | `build/adminvm.elf` (explicit) | none | staged |

`net/` is **not** staged: `build/net.elf` is initrd index 6, spawned at
boot as tid 6 (`Services: …+net up`). It appears in this file only as the
warning below about capacity — wiring a *new* service in still needs the
review described there.

Build one explicitly with `make -C userspace build/<name>.elf`. A staged
ELF is never added to `initrd_data.c` by hand.

## Rules

- **Fail closed.** `adminvm` has no GETC in the V2 UABI, so it denies an
  Ask (`T_DECIDE` byte 0) rather than auto-approving. Removing that deny is
  a security regression, not a demo tweak.
- **Capacity review before shipping.** `NTHREADS`, `V2_NEP` and
  `V2_CAP_THREADS` are all 20 (boot tids 0–10, app compartments 11–19),
  and `V2_QUBES_MAX` is 9. Wiring a staged service in means a
  tid/endpoint/qube budget review plus edits to `mkinitrd.sh`,
  `kernel/services.h`, `caps.h`/`vm.c` page tables, and the gate
  together; the app range 11–19 is the only free tid space.
- **No aspirational entries.** `mkinitrd.sh` lists only ELFs that have a
  build rule and are actually spawned.
