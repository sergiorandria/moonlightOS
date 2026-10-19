# Kernel Subsystems Production Readiness Plan

## Overview

This document outlines the production-ready enhancements needed for all MoonlightOS kernel subsystems, following the same methodology applied to the IPC subsystem.

## Subsystem Analysis

### 1. Device Abstraction (device.c, dev.h, dev_leaves.h)

**Current State:**
- Virtio device discovery
- PCI BAR assignment for GUI
- MMIO leaf mapping
- IRQ binding

**Production Gaps:**
- [ ] Monitoring: device discovery metrics, initialization success/failure rates
- [ ] Error handling: retry on transient discovery failures, graceful degradation
- [ ] Validation: adversarial PCI config validation, BAR size sanity checks
- [ ] Benchmarks: discovery latency, MMIO mapping overhead
- [ ] Fuzzing: malicious PCI config, invalid device IDs

**Implementation Plan:**
```c
/* kernel/device_monitor.h */
- Track devices discovered vs expected
- Record initialization time per device
- Log discovery failures with details
- Validate PCI BAR sizes against reasonable bounds
- Add retry for transient device enumeration failures
```

### 2. PCI/Virtio Discovery (device.c, virtio_ident.h)

**Current State:**
- Virtio transport scanning
- Device ID matching
- IRQ discovery

**Production Gaps:**
- [ ] Monitoring: scan duration, devices found vs expected
- [ ] Validation: adversarial virtio config, invalid device IDs
- [ ] Error handling: handle corrupted MMIO regions
- [ ] Benchmarks: discovery throughput, scan patterns
- [ ] Fuzzing: malformed virtio headers, invalid registers

**Implementation Plan:**
```c
/* kernel/virtio_monitor.h */
- Validate virtio magic/version before device ID check
- Add bounds checking on all MMIO reads
- Track scan time per transport
- Log devices with unexpected configurations
- Add fuzzing for virtio register values
```

### 3. IRQ Handling (irq.c)

**Current State:**
- PLIC configuration
- IRQ routing and binding
- External interrupt dispatch

**Production Gaps:**
- [ ] Monitoring: IRQ rate per device, spurious IRQ count, nested IRQ detection
- [ ] Priority: IRQ priority levels, priority inheritance
- [ ] Deadlock prevention: interrupt storm detection, rate limiting
- [ ] Validation: adversarial IRQ injection, invalid IRQ numbers
- [ ] Benchmarks: IRQ dispatch latency, interrupt storm handling

**Implementation Plan:**
```c
/* kernel/irq_monitor.h */
- Track IRQ rate per device
- Detect and log spurious IRQs
- Implement rate limiting for interrupt storms
- Add IRQ priority levels
- Validate IRQ numbers before dispatch
- Benchmark IRQ dispatch latency
```

### 4. Memory Management (frames.h, vm.c)

**Current State:**
- Frame pool management
- Page table management
- User memory mapping

**Production Gaps:**
- [ ] Monitoring: allocation rate, fragmentation, leak detection
- [ ] Validation: bounds checking on all frame operations, double-free detection
- [ ] Error handling: graceful degradation on allocation failure
- [ ] Benchmarks: allocation latency, throughput, fragmentation impact
- [ ] Fuzzing: adversarial frame indices, invalid PTE values

**Implementation Plan:**
```c
/* kernel/memory_monitor.h */
- Track frame allocation/deallocation per thread
- Detect memory leaks (allocated but never freed)
- Validate frame indices on all operations
- Add double-free detection
- Benchmark allocation/deallocation latency
- Implement allocation failure fallback strategies
```

### 5. Capability System (caps.h)

**Current State:**
- Capability derivation and management
- Permission checking
- CNode operations

**Production Gaps:**
- [ ] Monitoring: cap derivation rate, revocation operations, permission checks
- [ ] Validation: adversarial cap values, permission escalation attempts
- [ ] Error handling: graceful failure on cap operations
- [ ] Benchmarks: cap derivation latency, permission check overhead
- [ ] Fuzzing: malformed capabilities, invalid permission combinations

**Implementation Plan:**
```c
/* kernel/caps_monitor.h */
- Track cap operations (mint, grant, revoke, delete)
- Log permission escalation attempts
- Validate capability bounds on all operations
- Add audit logging for sensitive cap operations
- Benchmark cap derivation latency
- Fuzz capability structure validation
```

### 6. Scheduler (sched.c)

**Current State:**
- Thread management
- Round-robin scheduling
- Preemptive timer interrupts

**Production Gaps:**
- [ ] Monitoring: switch rate, thread state distribution, fairness metrics
- [ ] Fairness: starvation detection, priority support
- [ ] Deadlock prevention: thread timeout detection, runaway thread detection
- [ ] Validation: adversarial thread states, invalid TID values
- [ ] Benchmarks: context switch latency, scheduling overhead

**Implementation Plan:**
```c
/* kernel/sched_monitor.h */
- Track context switches per thread
- Detect thread starvation (never scheduled)
- Add thread priority levels
- Implement runaway thread detection (CPU hogging)
- Benchmark context switch latency
- Validate thread state transitions
```

### 7. ELF Loading (elf.c, elf_loader.c)

**Current State:**
- ELF parsing and validation
- Program header processing
- Memory mapping

**Production Gaps:**
- [ ] Monitoring: load success/failure rate, parsing time
- [ ] Security: signature verification, malicious ELF detection
- [ ] Validation: adversarial ELF structures, buffer overflow prevention
- [ ] Error handling: graceful failure on malformed ELF
- [ ] Benchmarks: ELF parsing latency, mapping overhead

**Implementation Plan:**
```c
/* kernel/elf_monitor.h */
- Validate ELF magic and architecture
- Add bounds checking on all ELF reads
- Detect malformed program headers
- Log ELF load failures with details
- Add signature verification placeholder
- Benchmark ELF parsing latency
- Fuzz ELF structure validation
```

### 8. Console (console.c, fbconsole.h)

**Current State:**
- SBI console output
- Framebuffer console
- Output routing

**Production Gaps:**
- [ ] Monitoring: output rate, buffer overflow detection
- [ ] Performance: output buffering, batch writes
- [ ] Error handling: handle output failures gracefully
- [ ] Validation: buffer bounds checking, coordinate validation
- [ ] Benchmarks: console output latency, framebuffer write overhead

**Implementation Plan:**
```c
/* kernel/console_monitor.h */
- Track console output rate
- Detect output buffer overflow
- Add output batching for performance
- Validate framebuffer coordinates
- Benchmark console write latency
- Handle SBI console failures gracefully
```

### 9. Qube Security (qube.h)

**Current State:**
- Qube isolation
- Cross-qube communication
- QX capability checking

**Production Gaps:**
- [ ] Monitoring: xcross attempts, denials, audit logging
- [ ] Security: enhanced audit logging, anomaly detection
- [ ] Validation: adversarial qube labels, invalid qube operations
- [ ] Error handling: graceful degradation on qube failures
- [ ] Benchmarks: qube operation overhead, xcross latency

**Implementation Plan:**
```c
/* kernel/qube_monitor.h */
- Log all cross-qube communication attempts
- Track xcross allow/deny rates
- Detect anomalous xcross patterns
- Validate qube labels on all operations
- Add comprehensive audit logging
- Benchmark qube check overhead
```

## Unified Infrastructure

### Kernel Monitoring System

**File:** `kernel/kernel_monitor.h` (created)

**Features:**
- Unified statistics collection for all subsystems
- Operation timing (min/avg/max)
- Error breakdown by type
- Subsystem-specific metrics
- Compile-time enable/disable

**Usage Example:**
```c
/* In device.c */
uint64_t start = kernel_monitor_op_start(KERNEL_SUBSYS_DEVICE);
/* ... device discovery ... */
kernel_monitor_op_end(KERNEL_SUBSYS_DEVICE, start, success);
```

### Kernel Error Recovery

**File:** `kernel/kernel_recovery.h` (to be created)

**Features:**
- Retry strategies for transient failures
- Fallback mechanisms
- Graceful degradation
- Circuit breaker pattern

### Kernel Fuzzing Framework

**File:** `tests/fuzz_kernel.c` (to be created)

**Features:**
- Unified fuzzing for all subsystems
- Adversarial input generation
- Boundary condition testing
- Resource exhaustion testing

## Implementation Priority

### Phase 1: Critical Path (Immediate)
1. **Memory Management** - Leaks and corruption are critical
2. **Capability System** - Security is paramount
3. **IRQ Handling** - System stability depends on it
4. **Scheduler** - Fairness and responsiveness

### Phase 2: Important (Next Sprint)
5. **Device Abstraction** - Hardware reliability
6. **PCI/Virtio Discovery** - Device initialization
7. **Qube Security** - Isolation enforcement
8. **Console** - Debugging and diagnostics

### Phase 3: Enhancement (Future)
9. **ELF Loading** - Spawn reliability
10. **Unified Monitoring** - System-wide observability

## Testing Strategy

### Unit Tests
- Subsystem-specific unit tests for each module
- Mock-based testing for hardware-dependent code
- Host-sim tests for validation logic

### Integration Tests
- End-to-end tests for device discovery → initialization
- Memory management under pressure
- IRQ storm handling

### Performance Tests
- Benchmark critical paths (context switch, allocation, IRQ dispatch)
- Measure overhead of monitoring
- Validate no regression

### Fuzzing Tests
- Adversarial input fuzzing for all syscalls
- Boundary condition testing
- Resource exhaustion scenarios

## Documentation

### Per-Subsystem Guides
- `docs/DEVICE_PRODUCTION_GUIDE.md` - Device management
- `docs/MEMORY_PRODUCTION_GUIDE.md` - Memory management
- `docs/CAPS_PRODUCTION_GUIDE.md` - Capability system
- `docs/SCHED_PRODUCTION_GUIDE.md` - Scheduler
- `docs/IRQ_PRODUCTION_GUIDE.md` - IRQ handling
- `docs/QUBE_PRODUCTION_GUIDE.md` - Qube security

### Unified Guide
- `docs/KERNEL_PRODUCTION_READINESS.md` - Master document
- Consolidates all subsystem enhancements
- Provides migration checklist

## Success Criteria

Each subsystem is production-ready when:
- [x] Monitoring hooks added (ops, errors, timing)
- [x] Error handling and recovery implemented
- [x] Validation against adversarial inputs
- [x] Performance benchmarks established
- [x] Fuzzing tests pass
- [x] Documentation complete
- [x] Integration tests pass
- [x] No performance regression

## Next Steps

1. **Implement unified monitoring system** (kernel_monitor.h/c)
2. **Add monitoring to Memory Management** (highest priority)
3. **Add monitoring to Capability System** (security critical)
4. **Add monitoring to IRQ Handling** (stability critical)
5. **Add monitoring to Scheduler** (fairness critical)
6. **Create subsystem-specific guides**
7. **Implement fuzzing framework**
8. **Create integration tests**
9. **Create performance benchmarks**
10. **Generate master production readiness document**

## Resource Requirements

### Development Effort
- **Phase 1 (Critical):** ~2-3 weeks
- **Phase 2 (Important):** ~2 weeks
- **Phase 3 (Enhancement):** ~1-2 weeks

### Testing Effort
- Unit tests: ~1 week
- Integration tests: ~1 week
- Performance tests: ~1 week
- Fuzzing tests: ~1 week

### Documentation Effort
- Per-subsystem guides: ~1 week
- Master document: ~3 days

**Total Estimated Effort:** ~8-10 weeks for full production readiness

## Conclusion

The MoonlightOS kernel subsystems require systematic production enhancements similar to the IPC subsystem. By implementing the unified monitoring infrastructure and applying it systematically to each subsystem, we can achieve enterprise-grade reliability, observability, and robustness across the entire kernel.

The priority order (Memory → Caps → IRQ → Scheduler) ensures critical systems are hardened first, followed by device management and security systems.
