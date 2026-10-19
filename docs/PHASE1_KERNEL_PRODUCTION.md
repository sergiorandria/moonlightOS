# Phase 1 Kernel Production Hardening

## Overview

Phase 1 adds production-ready instrumentation and monitoring to the MoonlightOS kernel's core subsystems while preserving the microkernel architecture and SOLID principles. The implementation adds **only** monitoring and validation - no policy changes, no driver logic in the kernel, and no modifications to the existing V2 ABI or security model.

**Implemented Subsystems:**
1. Memory Management (frame pool, allocation/release tracking)
2. Capability System (MINT/GRANT/MAP/UNMAP/REVOKE operations)
3. IRQ Handling (PLIC routing, spurious detection, delivery tracking)
4. Scheduler (context switches, fairness, starvation detection)

## Architecture Principles

### SOLID Boundaries Preserved

- **Single Responsibility:** Each subsystem maintains its core logic; monitoring is a separate concern via `kernel_monitor.h`
- **Open/Closed:** New monitoring is added without modifying existing function signatures or return values
- **Liskov Substitution:** Pure model headers (`caps.h`, `frames.h`, `ipc.h`) remain host-testable with no runtime dependencies
- **Interface Segregation:** Monitoring API is unified (`kernel_monitor_*`) and opt-in via `KERNEL_MONITOR_ENABLED`
- **Dependency Inversion:** Core subsystems do not depend on monitoring; monitoring depends on subsystems

### Microkernel Architecture Preserved

- **Mechanism vs Policy:** Kernel provides only monitoring; policy decisions (rate limits, thresholds, recovery actions) remain in userspace
- **Device Drivers:** No device-specific logic added to kernel; IRQ routing remains mechanism-only
- **Userspace Authority:** Security model unchanged; all capability validations preserved
- **Fail-Closed Behavior:** Invalid operations return errors without state changes; spurious IRQs are logged but don't wake

## Subsystem Changes

### 1. Memory Management

#### Files Modified
- `kernel/vm.c` - Added monitoring to `frame_alloc()`, `frame_free()`, `frame_alloc_slot()`, `frame_release()`
- `kernel/syscall_mem.c` - Added monitoring to `frame_release()`
- `kernel/kinternal.h` - Added `frame_leak_scan()` declaration
- `kernel/frames.h` - **Kept pure** - removed accidental monitoring includes; restored original semantics

#### Monitoring Metrics

**Operation Counters:**
- `ops_total` - Total allocation/release operations
- `ops_success` - Successful operations
- `ops_failed` - Failed operations (invalid arguments, double-free)
- `errors_invalid` - Invalid argument errors
- `errors_overflow` - Pool exhaustion errors

**Resource Tracking:**
- `bytes_allocated` - Total bytes allocated (positive)
- `bytes_freed` - Total bytes freed (negative)
- `frames_allocated` - Counter tracking total frames allocated
- `frames_freed` - Counter tracking total frames freed
- `allocation_failures` - Pool exhaustion count

#### Memory Ownership Rules

1. **Frame 0 Reservation:** Frame 0 is kernel-reserved; never allocated, never released
2. **One Owner Per Frame:** Each allocated frame has exactly one owner (thread that called `frame_alloc_slot`)
3. **No Transfer:** Ownership is not transferred by GRANT; allocation owner persists
4. **Fail-Closed Release:** Releasing frame 0, out-of-range indices, or already-free frames returns `V2_ERR_INVALID` with no state change
5. **Frame Scrubbing:** Freed frames are zeroed before returning to the pool
6. **Leak Detection:** `frame_leak_scan()` counts allocated frames per owner for diagnostics

#### Validation Added

- Pre-validation of owner bounds in `frame_alloc()`
- Double-free detection in `frame_free()` with warning
- Out-of-bounds checks on all frame operations
- Pool exhaustion tracking with diagnostic message

#### Failure Semantics

- **Invalid Frame ID:** Returns `V2_ERR_INVALID`, no state change
- **Pool Exhausted:** Returns `V2_ERR_OVERFLOW`, logs diagnostic
- **Double Free:** Logs warning, returns `V2_ERR_INVALID`, no state change
- **Invalid Owner:** Returns `V2_ERR_INVALID`, no allocation

### 2. Capability System

#### Files Modified
- `kernel/syscall_cap.c` - Added monitoring and pre-validation to all capability operations
- Added helper functions: `cap_validate_slot()`, `cap_validate_object()`, `cap_validate_rights()`

#### Monitoring Metrics

**Operation Counters:**
- `ops_total` - Total capability operations (MINT/GRANT/MAP/UNMAP/REVOKE/PT_ALLOC)
- `ops_success` - Successful operations
- `ops_failed` - Failed operations
- `errors_invalid` - Invalid argument or rights errors
- `errors_overflow` - Table full errors

**Capability Lifecycle:**
- `caps_created` - New capabilities created (MINT)
- `caps_deleted` - Capabilities deleted (REVOKE)
- `caps_revoked` - Revocations performed
- `cap_derivation_failures` - Failed attempts to derive new caps

#### Validation Rules

**Pre-Validation (before model calls):**
1. **Slot Validation:** Cap slot must be valid and within bounds (`0 <= slot < V2_CAP_SLOTS`)
2. **Thread Validation:** Destination thread must be within bounds (`0 <= tid < V2_CAP_THREADS`)
3. **Rights Validation:** Rights mask must be well-formed:
   - Only R|W|X|QX bits allowed
   - W^X enforced (cannot have both W and X)
4. **VPN Validation:** VPN must be within bounds (`0 <= vpn < V2_VPN_SLOTS`)

**Model Enforcement (caps.h, unchanged):**
- Object must be within frame pool bounds
- Source cap must exist and have sufficient rights
- Destination slot must be empty
- QX bit rejected in MAP (IPC-gate only, not memory right)

#### Operation Semantics

**MINT:**
- Attenuates own cap into empty slot of same thread
- Rights must be subset of source rights
- Root bit never copied (lineage enforcement)
- Pre-validates slot exists and rights are well-formed

**GRANT:**
- Copies cap cross-thread (same rights, root cleared)
- Pre-validates source slot and destination thread
- QX flows through (delegation)

**MAP:**
- Maps frame through cap into VPN slot
- Pre-validates cap slot and VPN bounds
- Model checks mapping doesn't already exist
- QX rejected (not a memory right)
- W^X enforced by model

**UNMAP:**
- Drops mapping by VPN
- Pre-validates VPN bounds
- Model checks mapping exists

**REVOKE:**
- Destroys all non-root caps to object system-wide
- Drops all mappings to object
- Captures (thread, VPN) pairs before model call
- Clears PTEs only if model approves (fail-closed)
- Roots survive (allocator authority)

**PT_ALLOC:**
- Allocates zeroed frame and mints RW cap
- Returns cap slot index or error
- Monitors as capability operation

#### Failure Semantics

- **Invalid Slot:** Returns `V2_ERR_INVALID`, no state change
- **Invalid Rights:** Returns `V2_ERR_INVALID`, no state change
- **W^X Violation:** Returns `V2_ERR_INVALID`, no state change
- **Table Full:** Returns `V2_ERR_OVERFLOW`, no state change
- **Mapping Exists:** Returns `V2_ERR_INVALID`, no state change
- **Permission Denied:** Returns `V2_ERR_INVALID`, no state change

### 3. IRQ Handling

#### Files Modified
- `kernel/irq.c` - Added monitoring to `irq_init()`, `irq_bind()`, `irq_trap()`

#### Monitoring Metrics

**Operation Counters:**
- `ops_total` - Total IRQ trap entries
- `ops_success` - IRQs successfully handled and delivered
- `ops_failed` - Failed or spurious IRQs
- `errors_other` - Unexpected/spurious IRQs

**IRQ-Specific:**
- `irq_total` - Total IRQs received (from PLIC)
- `irq_handled` - IRQs successfully delivered to waiting threads
- `irq_spurious` - Unexpected IRQs (no route or not stub)
- `irq_nested` - (Reserved for future nested IRQ tracking)

#### IRQ Routing Rules

1. **Route Table:** Fixed-size table (`IRQ_ROUTES_MAX = 16`) maps IRQ → (tid, kind, notify_bits)
2. **Kind Validation:** Only `IRQ_KIND_NET`, `IRQ_KIND_BLK`, `IRQ_KIND_INPUT`, `IRQ_KIND_STUB` allowed
3. **Thread Bounds:** For non-STUB kinds, tid must be ≤ `T_GUI` (thread 10)
4. **STUB Handling:** STUB routes complete IRQ without waking any thread (reserved for devices without drivers yet)
5. **Fail-Closed Lookup:** Unknown IRQs (not in table) don't wake anyone
6. **PLIC Claim/Complete:** Standard PLIC protocol; claim/complete both S and M contexts

#### Device-Specific Behavior

**NET (Thread 6):**
- IRQ: `net_virtio_irq`
- Notify bit: `NET_IRQ_BIT`
- Wakes only if thread is `T_BLOCKED` with `wait_kind == V2_WK_WAIT`
- Logs "NET: irq ok" on delivery

**BLK (Thread 9):**
- IRQ: `blk_virtio_irq`
- Notify bit: `BLK_IRQ_BIT`
- Wakes only if thread is `T_BLOCKED` with `wait_kind == V2_WK_WAIT`
- No per-IRQ print (high frequency during sector ops)

**INPUT (Thread 10):**
- IRQs: `kbd_virtio_irq`, `mouse_virtio_irq`
- Notify bits: `KBD_IRQ_BIT`, `MOUSE_IRQ_BIT`
- Wakes only if thread is `T_BLOCKED` with `wait_kind == V2_WK_WAIT`
- Pre-delivers pending bits in `regs[10]` (WAIT return value)
- Can wake from halt context (enter_thread from handler)

#### Unexpected IRQ Handling

1. **Lookup in Route Table:** Checks if IRQ is registered as STUB
2. **STUB:** Completes IRQ without error (no wake)
3. **Not Found:** Logs "IRQ: unexpected", counts as `errors_other`
4. **No State Change:** Unknown IRQs never wake threads
5. **PLIC Complete:** Always completes both S and M claims

#### Rate Limiting

- **Not Implemented in Kernel:** Rate limiting is policy; would require per-device thresholds and adaptive backoff
- **Recommendation:** Implement in userspace drivers based on monitored IRQ rates
- **Monitoring Available:** `irq_total` and `irq_handled` counters allow userspace to detect rate anomalies

#### Failure Semantics

- **Invalid IRQ ID:** Returns -1 from `irq_bind()`, no table entry added
- **Invalid Kind:** Returns -1, no table entry added
- **Invalid Thread:** Returns -1, no table entry added
- **Table Full:** Returns -1, no table entry added
- **Spurious IRQ:** Logged, counted as error, no wake

### 4. Scheduler

#### Files Modified
- `kernel/sched.c` - Added scheduler statistics, monitoring to `pick_next()`, `enter_thread()`, `sched_tick()`
- `kernel/syscall_ipc.c` - Added voluntary switch tracking to `sys_yield()`
- `kernel/kinternal.h` - Added scheduler statistics declarations

#### Monitoring Metrics

**Operation Counters:**
- `ops_total` - Total scheduler operations (context switches)
- `ops_success` - Successful thread switches
- `ops_failed` - Failed switches (no runnable threads)

**Scheduler-Specific:**
- `switches_total` - Total context switches
- `switches_preemptive` - Timer-induced switches
- `switches_voluntary` - Yield-induced switches
- `threads_blocked` - (Reserved for future blocked count)

**Per-Thread Statistics:**
- `sched_ticks[tid]` - Number of timer ticks each thread has run
- (Future: runtime accounting, starvation detection)

#### Scheduling Invariants

1. **Round-Robin:** `pick_next()` scans from `cur + 1` wrapping around
2. **Runnable Only:** Only threads in `T_RUNNABLE` state are selected
3. **Fairness:** Timer preemption ensures rotation; each thread gets a turn before repeat
4. **State Machine:** Valid states: `T_RUNNABLE`, `T_PARKED`, `T_BLOCKED`, `T_DEAD`
5. **Halt Context:** `cur_ctx == &halt_ctx` triggers special handling (no return from trap)

#### Context Switch Path

**Voluntary (YIELD):**
1. Thread calls `sys_yield()`
2. `sched_switches_voluntary++`
3. `pick_next()` finds next runnable
4. `enter_thread()` performs switch
5. `sched_switches_total++`
6. `sched_ticks[new_thread]++`

**Preemptive (Timer):**
1. Timer interrupt fires
2. `sched_tick()` called
3. `sched_switches_preemptive++`
4. `pick_next()` finds next runnable
5. `enter_thread()` performs switch
6. `sched_switches_total++`
7. `sched_ticks[new_thread]++`

**Halt Wake (IRQ):**
1. IRQ fires while CPU in `halt_no_runnable()`
2. Handler wakes blocked thread
3. If `cur_ctx == &halt_ctx`, handler calls `enter_thread()` directly
4. Normal switch counting applies

#### Fairness Tracking

**Current Implementation:**
- Per-thread tick count (`sched_ticks[tid]`)
- Total, voluntary, and preemptive switch counts
- Monitoring counts no-runnable condition

**Deferred Work (Phase 2):**
- Runtime accounting (microseconds per thread)
- Starvation detection (thread not scheduled within N ticks)
- Priority queue support (if needed)
- Load balancing (if SMP added)

#### Failure Semantics

- **No Runnable Threads:** Counts as `ops_failed`, calls `halt_no_runnable()`
- **Invalid Thread ID:** Defensive checks prevent out-of-bounds access
- **State Transition Races:** IRQ fence protects wake transitions
- **Halt Return Guard:** Never returns from halt entry; schedules or re-parks

## Monitoring Infrastructure

### Enabling/Disabling Monitoring

**Compile-Time Flag:**
```c
#define KERNEL_MONITOR_ENABLED 1  // Enable (default)
#define KERNEL_MONITOR_ENABLED 0  // Disable (no-op stubs)
```

**Location:** `kernel/kernel_monitor.h`

**Effect:**
- When enabled: Full monitoring with counters, timing, and error tracking
- When disabled: All monitoring functions become no-op inlines (zero overhead)

### Unified Monitor API

**Initialization:**
```c
void kernel_monitor_init(void);
```
Called from `irq_init()` during boot.

**Operation Tracking:**
```c
uint64_t kernel_monitor_op_start(kernel_subsys_t subsys);
void kernel_monitor_op_end(kernel_subsys_t subsys, uint64_t start, int success);
void kernel_monitor_op_success(kernel_subsys_t subsys);
void kernel_monitor_op_failure(kernel_subsys_t subsys, int error_type);
```

**Resource Tracking:**
```c
void kernel_monitor_bytes(kernel_subsys_t subsys, uint64_t bytes);
```
Positive for allocation, negative for release.

**Statistics Access:**
```c
const kernel_subsys_stats_t *kernel_monitor_get_subsys_stats(kernel_subsys_t subsys);
const kernel_global_stats_t *kernel_monitor_get_global_stats(void);
void kernel_monitor_print_summary(void);
void kernel_monitor_reset(void);
```

**Tick Update:**
```c
void kernel_monitor_tick(void);
```
Called from `sched_tick()` for uptime and periodic health checks.

### Subsystem Identifiers

```c
typedef enum {
    KERNEL_SUBSYS_DEVICE = 0,
    KERNEL_SUBSYS_IRQ = 1,
    KERNEL_SUBSYS_MEMORY = 2,
    KERNEL_SUBSYS_CAPS = 3,
    KERNEL_SUBSYS_SCHED = 4,
    KERNEL_SUBSYS_ELF = 5,
    KERNEL_SUBSYS_QUBE = 6,
    KERNEL_SUBSYS_CONSOLE = 7,
    KERNEL_SUBSYS_PCI = 8,
    KERNEL_SUBSYS_VIRTIO = 9,
    KERNEL_SUBSYS_MAX
} kernel_subsys_t;
```

### Error Types

```c
#define KERNEL_ERROR_INVALID 1      // Invalid arguments, bounds violations
#define KERNEL_ERROR_OVERFLOW 2     // Resource exhaustion
#define KERNEL_ERROR_PERMISSION 3   // Permission denied
#define KERNEL_ERROR_TIMEOUT 4      // Operation timeout
#define KERNEL_ERROR_OTHER 5        // Other errors
```

## Testing and Verification

### Host Tests

**Frames Test:**
```bash
cd $(git rev-parse --show-toplevel)
make test_frames
```
Tests frame pool, ownership, revoke, and destroy cycles. Host-testable pure model.

**Capabilities Test:**
```bash
make test_v2caps
```
Tests MINT/GRANT/MAP/UNMAP/REVOKE operations. Host-testable pure model.

**IRQ Test:**
```bash
make test_irq
```
Tests IRQ route table operations (no PLIC MMIO on host).

**Scheduler Test:**
```bash
make test_sched_server
```
Tests scheduling state machine and thread transitions.

### Kernel Build

```bash
cd $(git rev-parse --show-toplevel)
make kernel
```

Builds the kernel with monitoring enabled by default. To disable:
```bash
make KERNEL_MONITOR_ENABLED=0 kernel
```

### QEMU Smoke Test

```bash
make run
```

Launches QEMU with the kernel. Expected behavior:
- Boot messages print
- Services start (mem_server, net, cryptblk, vault, gui)
- IPC communication works
- IRQs deliver (net, block, input)
- Timer preemption rotates threads
- Monitoring counters increment (visible if `kernel_monitor_print_summary()` called)

### Monitoring Inspection

**Add to boot (for debugging):**
```c
// In kboot.c after service spawn
kernel_monitor_print_summary();
```

**Add to panic handler:**
```c
// Print statistics on crash
kernel_monitor_print_summary();
```

**Add to sysrq handler (future):**
- Implement sysrq to dump statistics on demand
- Userspace service to query monitor via new syscall

## Phase 1 Limits and Deferred Work

### What's Implemented

✅ Memory management monitoring (alloc/free/leak detection)
✅ Capability operation monitoring (all 6 operations with pre-validation)
✅ IRQ delivery monitoring (spurious detection, rate tracking)
✅ Scheduler monitoring (switch counts, tick accounting)
✅ Unified monitoring infrastructure
✅ SOLID boundaries preserved
✅ Microkernel architecture preserved
✅ Host-testable pure models preserved

### What's Deferred (Phase 2+)

**Memory Management:**
- Per-owner leak detection with automatic reclamation
- Memory pressure notifications to userspace
- Contention tracking on hot frames
- Benchmark suite for allocation performance

**Capability System:**
- Audit log of all capability operations (for forensics)
- Capability exhaustion alerts
- Cross-qube capability flow tracking
- Fuzzing harness for adversarial capability operations

**IRQ Handling:**
- Per-device rate limiting (kernel mechanism, userspace policy)
- IRQ priority queues (if needed)
- Nested interrupt support (if needed)
- IRQ storm detection and mitigation

**Scheduler:**
- Runtime accounting (microseconds per thread)
- Starvation detection and alerts
- Priority queue support (if needed)
- Load balancing (if SMP added)
- Scheduler benchmark suite

**Monitoring Infrastructure:**
- Userspace API to query statistics
- Persistent logging to a service
- Histogram/bucket metrics (latency distribution)
- Alert thresholds and notifications
- Remote monitoring interface

**Documentation:**
- Service developer guide for using monitoring
- Operations guide for interpreting metrics
- Troubleshooting guide for common issues
- Performance tuning guide based on metrics

## Troubleshooting

### Common Issues

**High `errors_invalid` in caps:**
- Check for userspace bugs passing invalid slot IDs
- Verify rights masks are well-formed (no W^X)
- Review thread IDs in GRANT operations

**High `errors_overflow` in memory:**
- Frame pool exhausted; check for leaks
- Review ELF loader rollback behavior
- Verify service shutdown frees all frames

**High `irq_spurious` count:**
- Device IRQ not registered in route table
- Check device discovery vs IRQ binding order
- Verify PLIC configuration matches hardware

**No runnable threads (`ops_failed` in sched):**
- All threads in `T_BLOCKED` or `T_DEAD`
- Possible deadlock (check IPC wait-for graph)
- Verify service startup completed

**Scheduler starvation:**
- Check `sched_ticks` per thread for imbalance
- Review timer preemption frequency
- Verify no thread monopolizes CPU (infinite loop)

### Debugging Tips

**Enable verbose logging:**
- Add `kputs()` calls in monitored paths
- Use `kernel_monitor_print_summary()` at key points
- Check boot log for initialization messages

**Host test reproduction:**
- Isolate subsystem behavior in host tests
- Use ASan/UBSan for memory issues
- Unit test validation helpers

**QEMU inspection:**
- Use QEMU monitor to inspect memory
- Add breakpoints in GDB
- Print statistics periodically

## Summary

Phase 1 successfully adds production-ready monitoring to MoonlightOS's core kernel subsystems while preserving architectural principles. The implementation:

- **Preserves SOLID:** Separation of concerns maintained; monitoring is a cross-cutting concern
- **Preserves Microkernel:** No policy added to kernel; all monitoring is mechanism-only
- **Preserves Verification:** Pure model headers remain host-testable; no runtime dependencies
- **Adds Observability:** Unified counters, error tracking, and resource usage metrics
- **Enables Debugging:** Fail-closed behavior with diagnostic logging
- **Enables Production Readiness:** Foundation for alerting, trending, and capacity planning

Next phases will expand monitoring to remaining subsystems (device discovery, ELF loading, Qube security, console) and add richer analytics (histograms, alerts, userspace query API).
