#!/bin/bash
# Build the kernel with BENCH=1 and print its cycle-counted probes.
#
# Usage: tools/bench_kernel.sh [runs]
#
# QEMU is driven with -icount shift=0, which makes the guest's cycle counter an
# instruction count instead of host time. Without it two runs of the SAME
# binary differ by tens of percent (measured: gate_eager_same 1458 vs 922), so
# a before/after comparison would be noise. With it the figures are exact and
# repeatable, which is what makes them useful as ratios.
set -e
cd "$(dirname "$0")/.."

RUNS=${1:-1}
QEMU=""
for cand in /usr/bin/qemu-system-riscv64 qemu-system-riscv64; do
  if [ -x "$cand" ]; then QEMU="$cand"; break; fi
done
[ -n "$QEMU" ] || { echo "qemu-system-riscv64 not found"; exit 1; }

# Force the relink: make tracks the ELF, not CFLAGS, so toggling BENCH on an
# up-to-date tree would otherwise keep the previous (non-bench) image and the
# run would silently print nothing.
rm -f kernel/build/moonlight.elf
make -C kernel BENCH=1 >/dev/null

for r in $(seq 1 "$RUNS"); do
  timeout 420 "$QEMU" -M virt -m 32M -nographic -icount shift=0 \
    -kernel kernel/build/moonlight.elf > /tmp/bench_kernel.log 2>&1 || true
  grep -a "BENCH:" /tmp/bench_kernel.log | tr -d '\r' | sed "s/^/[run $r] /" || {
    echo "run $r: no BENCH output (boot failed?) - see /tmp/bench_kernel.log"
    exit 1
  }
done
