#!/bin/bash
# test_verify_gate.sh - structural pins on tools/verify.sh fail-closed paths.
#
# Each check guards a false-success defect that was reproduced before fixing:
#  1. CHERI build invoked with env `CC=... make` (silently stock clang,
#     because kernel/Makefile uses plain `CC = clang`) while printing PASS.
#  2. Anti-vacuity grep living inside the `command -v isabelle` branch:
#     never ran in the host-tests CI job, and the isabelle job only builds
#     (a build succeeds with sorry warnings).
#  3. §1g user.c rodata gate printing PASS when the compile failed, the
#     object was stale/missing, or llvm-readelf failed.
#  4. QEMU live-key pin silently skipped (INPUT_INJECTED=0) while the
#     smoke still reported PASS.
#  5. FULL PASS reachable with QEMU_STATUS=SKIP or a degraded (skipped)
#     stage, and a §2a bridge FAIL overwritten by a later successful
#     Isabelle build.
#  6. Running script torn by a concurrent edit (bash reads incrementally);
#     incremental make keeping a stale ELF §1e2 cannot see; an SMP retry
#     success counted as clean PASS evidence; floating actions/cheribuild
#     in CI workflows.
#
# Usage: tests/test_verify_gate.sh [path-to-verify.sh]   (default tools/verify.sh)
# The optional path lets fault-injection demos run against a mutated COPY
# without touching the real gate. Exit non-zero on the first failed pin,
# naming it. No kernel/userspace source is read beyond verify.sh itself.
set -u
V=${1:-tools/verify.sh}
W=${2:-.github/workflows}
fail=0
pin() { # pin <name> <ok?0:nonzero>
  if [ "$2" -eq 0 ]; then echo "PASS: gate pin: $1"; else echo "FAIL: gate pin: $1"; fail=1; fi
}

[ -f "$V" ] || { echo "FAIL: gate pin: $V not found"; exit 1; }
bash -n "$V" 2>/dev/null; pin "verify.sh parses (bash -n)" $?

# 1. CHERI compiler must be a make command-line variable, never env form.
if grep -qE '(^|[[:space:]])CC=[^[:space:]]* make -C kernel' "$V"; then
  pin "CHERI build passes CC as make variable (not env)" 1
elif grep -qF 'make -C kernel CC=riscv64-unknown-elf-clang' "$V"; then
  pin "CHERI build passes CC as make variable (not env)" 0
else
  pin "CHERI build passes CC as make variable (not env)" 1
fi

# 2. Anti-vacuity grep must sit AFTER the whole isabelle if/else (i.e. after
#    the SKIP line), so it runs when the isabelle binary is absent too.
line_av=$(grep -nF 'grep -rn "sorry' "$V" | head -1 | cut -d: -f1)
line_skip=$(grep -nF 'SKIP — isabelle not installed' "$V" | head -1 | cut -d: -f1)
if [ -n "$line_av" ] && [ -n "$line_skip" ] && [ "$line_av" -gt "$line_skip" ]; then
  pin "anti-vacuity grep unconditional (after isabelle SKIP branch)" 0
else
  pin "anti-vacuity grep unconditional (after isabelle SKIP branch)" 1
fi
# Behavioural half: the same patterns verify.sh uses must catch a sorry
# fixture and stay silent on a clean one.
fx=$(mktemp -d)
printf 'theorem t: True by sorry\n' > "$fx/Bad.thy"
printf 'theorem t: True by trivial\n' > "$fx/Good.thy"
if grep -rn "sorry\|axiomatization\|quick_and_dirty\|oops" "$fx/Bad.thy" >/dev/null \
   && ! grep -rn "sorry\|axiomatization\|quick_and_dirty\|oops" "$fx/Good.thy" >/dev/null; then
  pin "anti-vacuity patterns detect sorry fixture, clean fixture silent" 0
else
  pin "anti-vacuity patterns detect sorry fixture, clean fixture silent" 1
fi
rm -rf "$fx"

# 3. §1g must fail closed: stale object removed, compile rc checked,
#    readelf rc checked before any PASS line.
pin1=0
grep -qF 'rm -f /tmp/user_check.o' "$V" || pin1=1
grep -qF 'user.c does not compile for the rodata gate' "$V" || pin1=1
grep -qF 'llvm-readelf cannot inspect user_check.o' "$V" || pin1=1
pin "§1g rodata gate fails closed (rm stale .o, compile+readelf rc checked)" $pin1

# 4. Missing monitor/python must FAIL the smoke, never skip to PASS.
pin1=0
grep -qF 'live-key/poweroff pins did not run' "$V" || pin1=1
pin "INPUT_INJECTED=0 fails smoke (no silent skip to PASS)" $pin1

# 5. FULL PASS requires QEMU checked and nothing degraded; a §2a bridge
#    FAIL must survive a later successful Isabelle build.
pin1=0
grep -qF '[ "$QEMU_STATUS" = "PASS" ] && [ "$VERIFY_DEGRADED" -eq 0 ]' "$V" || pin1=1
pin "FULL PASS requires QEMU PASS and VERIFY_DEGRADED=0" $pin1
pin1=0
grep -qF 'ISABELLE_STATUS" != "FAIL"' "$V" || pin1=1
pin "§2a bridge FAIL survives successful Isabelle build" $pin1

# 6. Self-copy guard, forced rebuilds, SMP retry degradation, CI pins.
pin1=0
grep -qF '_VERIFY_SELF_COPY=1 bash "$_vcopy"' "$V" || pin1=1
pin "verify.sh re-execs from a snapshot (concurrent-edit guard)" $pin1
pin1=0
grep -qF 'make -B -C userspace ' "$V" || pin1=1
grep -qF 'rm -f userspace/build/native.elf' "$V" || pin1=1
pin "§1e force-rebuilds ELFs (make -B, native.elf deleted first)" $pin1
pin1=0
grep -qF 'known smp2 race) - degraded, not FULL PASS evidence' "$V" || pin1=1
pin "SMP retry success degrades verdict (VERIFY_DEGRADED)" $pin1
pin1=0
grep -qF 'checkout c7cc57c3c40259d491c8682cc4f332762dcce164' "$W/cheri.yml" 2>/dev/null || pin1=1
grep -qF 'key: cheri-llvm-sdk-v2-c7cc57c3' "$W/cheri.yml" 2>/dev/null || pin1=1
if grep -qE 'actions/(checkout|cache)@v[0-9]' "$W"/*.yml 2>/dev/null; then pin1=1; fi
pin "CI pins actions by SHA and cheribuild by commit (cache key follows)" $pin1
pin1=0
grep -qF 'CHERI compile: PASS (rebuilding stock kernel for the QEMU smoke)' "$V" || pin1=1
pin "§3 rebuilds stock after CHERI compile (§4 boots stock ELF)" $pin1
pin1=0
grep -qF '/tmp/v2_qemu_$$.log' "$V" || pin1=1
grep -qF '/tmp/v2_qemu_mon_$$.sock' "$V" || pin1=1
pin "QEMU temp paths unique per run (no shared /tmp log across agents)" $pin1

if [ "$fail" -ne 0 ]; then
  echo "FAIL: test_verify_gate ($V)"
  exit 1
fi
echo "PASS: test_verify_gate"
