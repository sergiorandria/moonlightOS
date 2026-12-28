/* kernel/kbench.c - cycle-counted probes for the syscall inner loops.
 *
 * Built only with -DV2_KERNEL_BENCH=1 (make -C kernel BENCH=1, or
 * tools/bench_kernel.sh). The default image links an empty kbench(), so a
 * normal boot pays nothing and prints nothing: the gates keep parsing the
 * same log they always did.
 *
 * Why this exists: the kernel's hot paths (the IPC gate, the frame pool, the
 * message ring) are cheap in absolute terms, which makes it easy to "optimize"
 * by intuition and impossible to tell a win from noise afterwards. Each probe
 * below measures ONE expression the real syscall path evaluates, so the delta
 * between two probes in the same boot is the cost of the work being removed -
 * same data, same clock, no build-to-build drift.
 *
 * rdcycle is delegated to S-mode by OpenSBI (mcounteren); QEMU counts
 * instructions, so the figures are a deterministic cost model, not wall time.
 * They are useful as ratios (before vs after), not as absolute nanoseconds.
 */
#include <stdint.h>

#include "ipc_monitor.h"
#include "kinternal.h"

#if V2_KERNEL_BENCH

#include "kbench_state.h"

#include "kbench_gate.h"

#include "kbench_ring.h"

#include "kbench_frames.h"

#include "kbench_monitor.h"

#include "kbench_run.h"

#else /* !V2_KERNEL_BENCH */

void kbench(void) {}

#endif
