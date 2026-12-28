# Staged services (not shipped)

This directory keeps the services that are **not part of the boot image**.
They are not in `make -C userspace all` and not in `tools/mkinitrd.sh`, so
the kernel never spawns them. Do not describe them as shipped in docs or
comments; `docs/ARCHITECTURE.md` labels the packet plane accordingly.

| Path | Build rule | Gate coverage | Status |
|------|-----------|---------------|--------|
| `vfs_server/` | none (host test only) | `test_vfs` (§1) | staged |
| `sched_server/` | none (host test only) | `test_sched_server` (§1) | staged |

`net/`, `qrexec_server/`, `adminvm/` and `firewall/` are **not** staged:
their ELFs are initrd indices 6/20/21/22, spawned at boot as tids
6/3/4/5 (`Services: …+net up` marker includes them). They appear in this
file only as the warning below about capacity — wiring a *new* service in
still needs the review described there. AdminVM still denies every Ask
fail-closed (no approval input path in the V2 UABI yet), so brokered
flows resolve as deny until that lands.

Build one explicitly with `make -C userspace build/<name>.elf`. A staged
ELF is never added to `initrd_data.c` by hand.

## Rules

- **Fail closed.** `adminvm` has no GETC in the V2 UABI: it shows the ask
  and decides only on an explicit shell `approve`/`deny <idx> <hash>`
  verdict (hash-pinned end to end) or a ~30-tick timeout deny. It never
  auto-approves; removing that deny-by-default is a security regression.
- **Capacity review before shipping.** `NTHREADS`, `V2_NEP` and
  `V2_CAP_THREADS` are all 24 (boot tids 0–10 + console/tty at 20/21, app
  compartments 11–19, spare 22/23), and `V2_QUBES_MAX` is 9. Wiring a
  staged service in means a tid/endpoint/qube budget review plus edits to
  `mkinitrd.sh`, `kernel/services.h`, `caps.h`/`vm.c` page tables, and the
  gate together; tids 22/23 are the spare pair.
- **No aspirational entries.** `mkinitrd.sh` lists only ELFs that have a
  build rule and are actually spawned.
