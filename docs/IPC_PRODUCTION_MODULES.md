# IPC Production Modules & Kernel Observability

Status: integrated into the S-mode kernel image and gated by
`tools/verify.sh` (host unit test + module budget + QEMU smoke).
## Sprint 1 - IPC Production Modules (2026-10-04)

Integrated the five production IPC modules (`kernel_monitor`, `ipc_monitor`,
`ipc_flow_control`, `ipc_priority`, `ipc_deadlock`) into the S-mode kernel image.
These modules provide:
- Per-EP and global IPC counter monitoring (sends, drops, latency, flow-control events)
- Adaptive queue threshold with backpressure timeout
- Priority delivery (LOW/NORMAL/HIGH/CRITICAL) with per-level caps
- Deadlock detection via wait-for graph and timeout recovery
- Unified per-subsystem statistics (device/irq/memory/caps/sched/elf/qube)

All five are `#if <FEATURE>_ENABLED` gated with `static inline` no-op
stubs, so a build can compile them out with zero cost.

## Resolution (H1 confirmed — fixed)

Root cause (evidenced, not guessed): the nested S-trap in §2 is
reached through a **narrow SIE-before-sscratch window in
`halt_no_runnable()`** (`kernel/sched.c`). When halt runs it is entered
from a trap, so `sscratch` still holds the *outer user sp*. The old
order enabled `sstatus.SIE` **before** `csrw sscratch, trap_stack_top`;
an input IRQ landing in that window took a nested trap whose entry
swapped `sp` into the user-sp value and faulted on its first store
(`sd t0, 0(sp)`, `SUM=0`), producing exactly `scause=0xf`,
`epc=trap-entry sd`, `stval=U-stack addr`, `ssc==stval`, and the
descending-addr fault loop.

**Fix**: in `halt_no_runnable()`, set `cur_ctx = &halt_ctx` and
`csrw sscratch, trap_stack_top` **before** enabling `sstatus.SIE` (SIE is
now the last thing enabled). No change to the trap-entry protocol is
needed because every remaining nested trap has a kernel-valued sscratch.

**Regression marker**: `kernel/syscall.c` keeps `TRAP_NESTED_MARKER` (default on):
a nested (SPP=1) trap whose `sscratch` names a U page prints
`[trap] nested S-trap with U sscratch ...`. It must never print.

## Why

The microkernel had a correct core IPC plane (`kernel/ipc.h`) but no
runtime *policy* or *observability* around it: no adaptive flow control,
no priority delivery, no deadlock detection, no per-subsystem metrics.
The production modules add those without touching the verified queue
semantics — each is a policy layer that reads the core queue ABI
(`v2_ep_t`, `v2_slot_t`, `V2_IPC_Q`, `V2_NEP`) and never mutates it
except through the existing helpers.

## Module map

| File | Responsibility | Wired at |
|------|----------------|----------|
| `kernel/ipc_monitor.{h,c}` | Per-EP + global IPC counters (sends, drops, latency, flow-control events) | `kboot()` init |
| `kernel/ipc_flow_control.{h,c}` | Adaptive queue threshold (integer fixed-point) + backpressure timeout | `kboot()` init, `sched_tick()` tick |
| `kernel/ipc_priority.{h,c}` | Priority delivery (LOW/NORMAL/HIGH/CRITICAL) with per-level caps | `kboot()` init |
| `kernel/ipc_deadlock.{h,c}` | Wait-for graph, DFS cycle detection, timeout recovery | `kboot()` init, `sched_tick()` tick |
| `kernel/kernel_monitor.{h,c}` | Unified per-subsystem stats (device/irq/memory/caps/sched/elf/qube) | `kboot()` init, `sched_tick()` tick, `frames.h` instrumentation |

All five are `#if <FEATURE>_ENABLED` gated with `static inline` no-op
stubs, so a build can compile them out with zero cost.

## Integration points

- **Boot** (`kernel/kboot.c`): `ipc_monitor_init()`, `ipc_deadlock_init()`,
  `ipc_flow_control_init(0)`, `ipc_priority_init(0)`,
  `kernel_monitor_init()` — policy defaults, no allocation.
- **Timer** (`kernel/sched.c:sched_tick`): `kernel_monitor_tick()`,
  `ipc_deadlock_tick()`, `ipc_flow_control_tick()`. All are O(1) or
  O(V2_NEP) with no blocking, safe on the trap path.
- **Memory** (`kernel/frames.h`): `v2_frames_alloc()` opens/closes a
  `KERNEL_SUBSYS_MEMORY` operation and accounts 4096 bytes per frame.

## Design inspiration (open source)

- **seL4** (`src/object/*`): one file per object/concern; policy files
  include the object header they operate on; header comments state the
  invariant and reference the spec ("Haskell error ..."); fail-closed
  defaults. Applied here as the one-module-per-concern split and the
  `include "ipc.h"` dependency in the policy headers.
- **MINIX 3** message passing: fixed small messages, notifications that
  take priority over normal traffic, and deadlock avoidance by bounding
  who may wait on whom. Applied as the priority levels + the wait-for
  graph / timeout recovery.

## Kernel code standards applied

- **No floating point.** The kernel is `-march=rv64imac` (no F/D), so the
  flow-control factors are integer permille (1000 == 1.0); floats would
  emit `__mulsf3`/`__fixunssfsi` libcalls the freestanding image cannot
  link.
- **No implicit libc calls.** Whole-struct copies are written field by
  field (`ipc_priority_get_stats`) so the compiler never emits `memcpy`.
- **Fail-closed bounds.** Every public entry validates the endpoint index
  and NULL pointers and returns a safe value instead of indexing.
- **Single instrumentation home.** `KERNEL_MONITOR_ENABLED` lives in
  `kernel_monitor.h`; headers that instrument include it explicitly.

## Verification

- `tests/test_ipc_production.c` drives every module on the host (flow
  control hysteresis + adaptation + backpressure timeout, priority
  selection + caps, deadlock cycle + timeout, monitor counters + reset).
- `tools/verify.sh` runs it plus `test_frames` (now linked against
  `kernel_monitor.c`) and keeps the module-budget gate (every S-mode TU
  <= 500 lines).

## Known limitations / next steps

- `ipc_priority_select_next()` selects the highest-priority message but
  does not yet splice it out of the circular queue (documented in the
  source); the actual dequeue still happens in `v2_q_take_send`.
- Flow control and priority are initialized and ticked but not yet
  consulted on the SEND/RECV fast path; that wiring is the next step and
  must preserve the verified queue invariants.
- Deadlock `check()` is O(threads * edges); call it from a slow path,
  not per-tick (only `tick()` rides the timer today).