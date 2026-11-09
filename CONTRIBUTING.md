# Contributing to MoonlightOS

MoonlightOS is a single v2 codebase: an S-mode RISC-V microkernel, its
userspace services, a host-test suite, and an Isabelle model. This file is the
quality bar for changes. It is deliberately short; `docs/BUILD.md`,
`docs/ARCHITECTURE.md` and `userspace/STAGING.md` carry the build, as-built and
staged-service detail.

## The gate is the definition of done

`tools/verify.sh` is the only verification entry point. Run it from the repo
root before every commit:

```bash
tools/verify.sh
```

A change is done only when the gate exits 0 and every stage that could run on
your host is `PASS`. `PARTIAL`/`SKIP` is allowed only for environment the host
does not provide (CHERI toolchain, Isabelle, QEMU, clang); a skipped stage is
not evidence for the property it would check. Do not add a second gate; extend
`tools/verify.sh`.

The gate must be able to fail. If a change adds or alters a fail-closed path
(a test, a marker assertion, a build check, a bounds check), prove it:

1. Run the gate green.
2. Inject one realistic fault that the new check must catch.
3. Show the gate exits non-zero and names the failing stage.
4. Revert the fault and run the gate green again.

For example: delete a QEMU marker assertion it depends on, make the initrd blob
stale, break a kernel source line, or feed an out-of-range length/pointer. A
docs-only edit has no fail-closed path, so the green gate is its whole proof.

## Commits

- One concern per commit. Do not mix a refactor, a behavior fix and a docs
  sweep.
- Conventional-commit messages: `fix(kernel): ...`, `feat(gui): ...`,
  `test(gate): ...`, `docs: ...`, `refactor: ...`.
- Stage paths explicitly (`git add kernel/vm.c tests/test_vm.c`). Never use
  `git add -A`.
- `git diff --check` must be clean before committing.
- Keep docs and comments in the same commit as the code that makes them true.
  A separate docs-only truth pass is acceptable when docs lag already-merged
  code, but never leave a commit that claims more than it implements.

## Kernel rules

The kernel compiles freestanding with the flags in `kernel/Makefile`
(`--target=riscv64-unknown-elf`, `-march=rv64imac -mabi=lp64`,
`-ffreestanding -nostdlib -fno-builtin -mcmodel=medany -mno-relax`,
`-Wall -Wextra -Werror`). Do not include host headers or rely on host libc.

- **TU budgets.** Every S-mode kernel TU is at most 500 lines and `kboot.c`
  is at most 200 (boot orchestration only). `kernel/user.c` is the hand-written
  U-mode payload TU and has a 700-line cap. `verify.sh [1f]` derives the
  checked list from `SRC_C`/`SRC_S`, so a new kernel file is covered
  automatically. Split by concern instead of raising a cap.
- **Capacity review before adding a thread, endpoint, qube or frame.**
  `NTHREADS`, `V2_NEP` and `V2_CAP_THREADS` are 11; `V2_QUBES_MAX` is 9;
  `V2_FRAMES_MAX` is 128; `V2_CAP_SLOTS` is 64; `V2_MSG_MAX` is 4 and
  `V2_IPC_Q` is 32. The boot table is full today. Shipping a staged service
  means editing `tools/mkinitrd.sh`, `kernel/caps.h`, `kernel/vm.c`,
  `kernel/kboot.c` and the gate together, not just adding an ELF. If it does
  not fit, keep it staged under `userspace/STAGING.md`.
- **Never dereference a user pointer in S-mode without an explicit range and
  alignment check.** Use the kernel's validate-then-copy helpers
  (`v2_recv_range_ok`, `u_copy_in`/`u_copy_out`); do not trust a user-supplied
  length, count or pointer. `V2_INV_ELF_CHECK`'s argument gate in
  `kernel/elf.h` is the model to follow.
- **Fail closed.** Unknown tags, ids, lengths, devices and missing peers must
  deny or park, never default-allow. A failed spawn must not print a success
  marker (`Services: INCOMPLETE` exists for this reason).
- **MMIO is per-owner.** Device leaves map exactly one page per owner and the
  boot asserts `DEVMMIO: owner pages distinct`. Do not reintroduce a shared
  device page or widen an ECAM/LFB window without a pinned reason.
- **`user.c` stays immediates-only.** It must not emit `.rodata`: U-mode cannot
  read U=0 literals. `verify.sh [1g]` rejects a `.rodata` section.

## Tests

- Every kernel-adjacent behavior change needs a host-compilable test vector;
  write it first (TDD). Put it in `tests/`, register it in `tools/verify.sh`
  with `run_test`, and make it assert the invariant, not just a smoke.
- Prefer a bounded model of the mechanism over booting QEMU for logic. Keep
  QEMU for the end-to-end path only.
- Ground protocol/mechanism changes in the upstream reference (RFC, VirtIO
  spec, ELF specification) and cite it in the comment.
- New boot-visible behavior needs a QEMU marker and a matching assertion in
  `verify.sh [4/4]`. Markers are whole-line (`grep -qxF`) unless the emitter
  documents why it is a fragment. Add negative markers (`... ALIAS`,
  `Services: INCOMPLETE`) so a false claim cannot pass.
- If you change a public bound, update its host test and the Isabelle constant
  bridge in the same commit.

## Boot image and generated files

- `kernel/initrd_data.c` and `kernel/initrd.h` are generated by
  `tools/mkinitrd.sh`; never hand-edit them.
- After rebuilding userspace ELFs, rebuild the kernel (its Makefile regenerates
  the blob) or run `tools/mkinitrd.sh` directly. Commit the regenerated blob
  with the ELF-producing source change.
- `verify.sh [1e2]` regenerates the blob and fails if the tree is stale.
  `[1e3]` checks every `0x80800000`-linked ELF fits the 32-page user window.
- Only ELFs that are both built and spawned belong in `tools/mkinitrd.sh`.
  Staged services stay out of the image and out of `make -C userspace all`.

## Proofs and the model

- The Isabelle session under `kernel/isabelle/` must build with no `sorry`,
  no axioms and no True-defined invariants (`verify.sh [2b/4]`).
- The model/C bridge (`verify.sh [2a/4]`) checks eleven constants. If a bound
  changes in `kernel/*.h`, change the matching Isabelle definition in the same
  commit.
- The bridge verifies constants only. Do not describe the C code as a proved
  refinement of the model; `docs/ARCHITECTURE.md` states the actual claim.

## Style

- C follows `.clang-format` (4-space indent, 120-column limit); match the
  surrounding file even if an older block differs. Do not bulk-reformat.
- Comments explain why, not what. Keep the as-built geometry, tag values and
  marker text in one place and have tests read the same constants.
- Documentation is part of the product. If behavior changes, update
  `README.md`, `docs/ARCHITECTURE.md`, `docs/BUILD.md` and the relevant stage
  doc in the same commit. Historical v1 documents stay labelled historical.
- No aspirational claims, no “COMPLETE” status files, no paths that do not
  exist.

## Quick reference

| Task | Command |
|------|---------|
| Full gate | `tools/verify.sh` |
| Kernel only | `make -C kernel` |
| Userspace ELFs | `make -C userspace` |
| Regenerate initrd | `tools/mkinitrd.sh` |
| Boot interactively | `tools/run_qemu.sh` |
| Boot serial-only | `tools/run_qemu.sh --nographic` |

If the gate fails, fix the failure rather than weakening the assertion. If a
stage is skipped because a tool is absent, say so in the commit/PR; do not
report it as verified.
