# MoonlightOS Phase 2 Production Plan

## Overview

Phase 1 successfully completed kernel production hardening and network subsystem production readiness. Phase 2 focuses on advancing the network stack with TCP support, resolving device abstraction issues, and improving observability across all subsystems.

## Phase 1 Status ✅

### Completed
- **Kernel Production Hardening**
  - Fixed interrupt mask (STIE+SEIE)
  - Added cross-qube validation to sys_asend
  - Split syscall_ipc.c (module budget compliance)
  - Added IPC monitoring infrastructure
  - Fixed framebuffer rendering
  - All verification gates passing

- **Network Subsystem Production Readiness**
  - Fixed UDP queue race condition
  - Fixed bounds checks in UDP receive
  - Fixed IOMMU grant/unmap ordering
  - Added owner validation to deferred replies
  - Added error code documentation
  - Replaced magic numbers with constants
  - Added network architecture documentation
  - Added network troubleshooting guide
  - Added driver performance monitoring

- **Device Abstraction Documentation**
  - Created device architecture document
  - Added device statistics monitoring
  - Created device troubleshooting guide

## Phase 2 Goals

### Primary Objectives
1. **Network Phase 2**: Implement TCP support with connection tracking
2. **Device Abstraction Fixes**: Resolve identified high-severity issues
3. **Observability**: Enhance monitoring across all subsystems
4. **Documentation**: Complete architecture documentation

### Success Criteria
- TCP socket API functional and tested
- All device abstraction issues resolved
- Monitoring covers all critical subsystems
- All verification gates passing
- QEMU smoke tests include TCP functionality

## Phase 2 Work Items

### 1. Network Phase 2: TCP Implementation

#### 1.1 TCP Socket API
**Status:** Not Started
**Priority:** High
**Effort:** Large

**Tasks:**
- Design TCP socket state machine (CLOSED, LISTEN, SYN_SENT, SYN_RCVD, ESTABLISHED, FIN_WAIT_1, FIN_WAIT_2, CLOSING, TIME_WAIT, CLOSE_WAIT, LAST_ACK)
- Extend `sock.c` with TCP socket support
- Add TCP socket operations:
  - `tcp_sock_listen()` - passive open
  - `tcp_sock_connect()` - active open
  - `tcp_sock_accept()` - accept incoming connection
  - `tcp_sock_close()` - graceful close
- Update network service RPC to handle TCP operations
- Add TCP-specific error codes

**Deliverables:**
- TCP socket state machine design document
- TCP socket implementation in `sock.c`
- Network service RPC updates
- TCP socket tests

#### 1.2 TCP Protocol Implementation
**Status:** Not Started
**Priority:** High
**Effort:** Large

**Tasks:**
- Implement TCP header parsing (`tcp.h` validation)
- Implement TCP checksum calculation
- Implement TCP segment reassembly
- Implement TCP flow control (window management)
- Implement TCP congestion control (slow start, congestion avoidance)
- Implement TCP retransmission (RTO calculation, exponential backoff)
- Add TCP connection tracking table
- Implement TCP options processing (MSS, window scaling, timestamps)

**Deliverables:**
- TCP protocol implementation in `userspace/net/sock.c` (socket API + TCP state machine)
- TCP header parsing in `userspace/net/tcp.h`
- Network stack (IP, ARP, UDP) in `userspace/net/stack.c`
- TCP reassembly buffer
- TCP tests

#### 1.3 TCP Integration with Network Stack
**Status:** Not Started
**Priority:** High
**Effort:** Medium

**Tasks:**
- Integrate TCP with existing UDP queue or create separate TCP queue
- Add TCP port demultiplexing
- Update `net_stack_rx()` to classify TCP packets
- Update IRQ handling for TCP
- Add TCP segment buffering
- Integrate with existing virtio-net driver

**Deliverables:**
- Updated `stack.c` with TCP support
- Updated `v2_main.c` with TCP RPC
- Integration tests

#### 1.4 TCP Testing
**Status:** Not Started
**Priority:** High
**Effort:** Medium

**Tasks:**
- Add TCP unit tests (state machine, reassembly, flow control)
- Add TCP integration tests (connect, listen, accept, data transfer)
- Add TCP performance tests (throughput, latency)
- Add TCP stress tests (many connections, packet loss)
- Add TCP conformance tests (RFC compliance)

**Deliverables:**
- `tests/test_tcp_stack.c`
- `tests/test_tcp_integration.c`
- Test suite passing

### 2. Device Abstraction Fixes

#### 2.1 Input Device Subtype Detection
**Status:** Not Started
**Priority:** High
**Effort:** Small

**Issue:** Input device discovery relies on QEMU backend attachment order (fragile)

**Tasks:**
- Read virtio-input config.subsel register to distinguish devices
- Keyboard = 1, mouse = 2, tablet = 3
- Remove order assumption from discovery logic
- Update device.c to use subtype check

**Deliverables:**
- Fixed input device discovery in `device.c`
- Tests for keyboard/mouse detection

#### 2.2 PCI BAR Memory Fencing
**Status:** Not Started
**Priority:** High
**Effort:** Small

**Issue:** PCI BAR sizing has potential race condition (no memory fence)

**Tasks:**
- Add memory fence after BAR restore
- Add memory fence after BAR size read
- Ensure atomicity of BAR sizing operation

**Deliverables:**
- Fixed PCI BAR programming in `device.c`
- Comment explaining fence requirement

#### 2.3 Reserved IRQ Kind Validation
**Status:** Not Started
**Priority:** Medium
**Effort:** Small

**Issue:** Reserved IRQ kinds (RNG, USB, GPU, SOUND) not validated

**Tasks:**
- Add `IRQ_KIND_RNG`, `IRQ_KIND_USB`, `IRQ_KIND_GPU`, `IRQ_KIND_SOUND` to `irq.h`
- Add validation in `irq.c` for new kinds
- Update reserved badge definitions or remove if not needed

**Deliverables:**
- Updated `irq.h` with new kinds
- Updated `irq.c` validation
- Documentation

#### 2.4 Stub Route Validation
**Status:** Not Started
**Priority:** Medium
**Effort:** Small

**Issue:** Stub routes don't validate device is actually known

**Tasks:**
- Add explicit check for `v2_virtio_dev_known()`
- Ensure unknown devices don't get stub routes
- Fail-closed behavior for unknown devices

**Deliverables:**
- Fixed stub route validation in `device.c`
- Tests for unknown device handling

#### 2.5 PCI/VBE Named Constants
**Status:** Not Started
**Priority:** Low
**Effort:** Small

**Issue:** Magic numbers for PCI and VBE offsets

**Tasks:**
- Add PCI offset constants to `platform.h`
- Add VBE register offset constants to `platform.h`
- Replace hardcoded offsets in `device.c`
- Improve code readability

**Deliverables:**
- Constants in `platform.h`
- Updated `device.c`

#### 2.6 Standardized Error Messages
**Status:** Not Started
**Priority:** Low
**Effort:** Small

**Issue:** Inconsistent error message prefixes (BLK-HAL, INPUT, GUI)

**Tasks:**
- Standardize prefix to "[DEV]"
- Include device type in message
- Include thread ID where relevant
- Format: "[DEV] TYPE: message"

**Deliverables:**
- Standardized messages in `device.c`
- Documentation

### 3. Observability Enhancements

#### 3.1 Network Monitoring Enhancement
**Status:** Partial (driver stats added)
**Priority:** Medium
**Effort:** Medium

**Tasks:**
- Add TCP connection tracking metrics
- Add TCP flow control metrics (window size, cwnd)
- Add TCP retransmission metrics
- Add TCP latency measurements
- Integrate with kernel_monitor

**Deliverables:**
- TCP statistics in `kernel_monitor.h`
- TCP monitoring in network driver
- Documentation

#### 3.2 IRQ Monitoring Enhancement
**Status:** Partial (basic metrics exist)
**Priority:** Medium
**Effort:** Small

**Tasks:**
- Add IRQ rate per device type
- Add IRQ latency measurements
- Add IRQ storm detection
- Track spurious IRQs

**Deliverables:**
- Enhanced IRQ metrics in `kernel_monitor.h`
- IRQ monitoring implementation
- Documentation

#### 3.3 Memory Monitoring Enhancement
**Status:** Partial (basic metrics exist)
**Priority:** Medium
**Effort:** Small

**Tasks:**
- Add per-subsystem memory tracking
- Add memory fragmentation metrics
- Add memory pressure indicators
- Track allocation patterns

**Deliverables:**
- Enhanced memory metrics in `kernel_monitor.h`
- Memory monitoring implementation
- Documentation

#### 3.4 Scheduler Monitoring Enhancement
**Status:** Partial (basic metrics exist)
**Priority:** Low
**Effort:** Small

**Tasks:**
- Add thread state distribution metrics
- Add scheduling latency measurements
- Add preemption frequency tracking
- Track thread starvation

**Deliverables:**
- Enhanced scheduler metrics in `kernel_monitor.h`
- Scheduler monitoring implementation
- Documentation

### 4. Documentation Updates

#### 4.1 Network Phase 2 Documentation
**Status:** Not Started
**Priority:** High
**Effort:** Medium

**Tasks:**
- Update `docs/NETWORK_ARCHITECTURE.md` with TCP section
- Document TCP state machine
- Document TCP connection tracking
- Document TCP flow control and congestion control
- Add TCP troubleshooting section

**Deliverables:**
- Updated network architecture document
- TCP design document
- TCP troubleshooting guide

#### 4.2 Device Phase 2 Documentation
**Status:** Partial (architecture done)
**Priority:** Medium
**Effort:** Small

**Tasks:**
- Update `docs/DEVICE_ABSTRACTION.md` with fixes
- Document PCI BAR programming
- Document virtio-input subtype detection
- Add device performance monitoring section

**Deliverables:**
- Updated device architecture document
- Device design addendum

#### 4.3 Phase 2 Production Plan
**Status:** In Progress
**Priority:** High
**Effort:** Small

**Tasks:**
- Create this Phase 2 plan document
- Define milestones and deliverables
- Define verification criteria
- Define acceptance criteria

**Deliverables:**
- Phase 2 plan document (this file)

#### 4.4 Architecture Overview Update
**Status:** Not Started
**Priority:** Medium
**Effort:** Medium

**Tasks:**
- Update main architecture document with Phase 2 changes
- Add TCP subsystem overview
- Update system diagram with TCP
- Document Phase 2 capabilities

**Deliverables:**
- Updated architecture overview
- System diagram

### 5. Verification Enhancements

#### 5.1 TCP Verification Gates
**Status:** Not Started
**Priority:** High
**Effort:** Medium

**Tasks:**
- Add TCP stack tests to `tools/verify.sh`
- Add TCP integration tests
- Add TCP performance benchmarks
- Add TCP conformance tests

**Deliverables:**
- Updated `tools/verify.sh`
- TCP test suite

#### 5.2 Device Verification Gates
**Status:** Partial (test_blk_hal exists)
**Priority:** Medium
**Effort:** Small

**Tasks:**
- Add device discovery tests to `tools/verify.sh`
- Add PCI BAR programming tests
- Add IRQ routing tests
- Add MMIO mapping tests

**Deliverables:**
- Updated `tools/verify.sh`
- Device test suite

#### 5.3 Monitoring Verification Gate
**Status:** Partial (monitor init gate exists)
**Priority:** Medium
**Effort:** Small

**Tasks:**
- Add device metrics verification
- Add TCP metrics verification
- Add IRQ metrics verification
- Ensure all monitoring is functional

**Deliverables:**
- Updated `tools/verify.sh`
- Monitoring verification markers

## Timeline

### Milestone 1: Device Abstraction Fixes (Week 1)
- 2.1 Input device subtype detection
- 2.2 PCI BAR memory fencing
- 2.3 Reserved IRQ kind validation
- 2.4 Stub route validation
- Verification gates passing

### Milestone 2: TCP Socket API (Week 2-3)
- 1.1 TCP socket state machine design
- 1.1 TCP socket API implementation
- 1.1 Network service RPC updates
- 1.1 TCP socket tests

### Milestone 3: TCP Protocol Implementation (Week 4-5)
- 1.2 TCP header parsing
- 1.2 TCP checksum calculation
- 1.2 TCP reassembly
- 1.2 Flow control
- 1.2 Congestion control
- 1.2 Retransmission
- 1.2 Connection tracking

### Milestone 4: TCP Integration (Week 6)
- 1.3 TCP queue integration
- 1.3 TCP port demultiplexing
- 1.3 IRQ handling
- 1.3 Driver integration
- 1.3 Integration tests

### Milestone 5: TCP Testing (Week 7)
- 1.4 TCP unit tests
- 1.4 TCP integration tests
- 1.4 TCP performance tests
- 1.4 TCP stress tests
- 1.4 TCP conformance tests

### Milestone 6: Observability (Week 8)
- 3.1 Network monitoring enhancement
- 3.2 IRQ monitoring enhancement
- 3.3 Memory monitoring enhancement
- 3.4 Scheduler monitoring enhancement
- Documentation

### Milestone 7: Documentation (Week 9)
- 4.1 Network Phase 2 documentation
- 4.2 Device Phase 2 documentation
- 4.3 Architecture overview update
- Review and polish

### Milestone 8: Verification (Week 10)
- 5.1 TCP verification gates
- 5.2 Device verification gates
- 5.3 Monitoring verification gate
- Full verification suite
- Acceptance testing

## Dependencies

### Internal Dependencies
- TCP implementation depends on completed Phase 1 network stack
- Device fixes are independent of TCP work
- Monitoring enhancements are independent of other work
- Documentation depends on implementation completion

### External Dependencies
- QEMU virtio-net device (for testing)
- QEMU virtio-input device (for testing)
- QEMU bochs-display device (for testing)
- No new toolchain dependencies

## Risks and Mitigations

### Risk 1: TCP Complexity
**Risk:** TCP is complex; implementation may have bugs
**Mitigation:**
- Start with minimal TCP (no options, basic retransmission)
- Extensive testing before integration
- Reference RFC 793 and 1122
- Use existing open-source TCP implementations as reference

### Risk 2: Performance Impact
**Risk:** TCP may impact kernel performance
**Mitigation:**
- Benchmark early and often
- Optimize critical paths
- Consider bounded TCP connection limits
- Monitor performance metrics

### Risk 3: Memory Usage
**Risk:** TCP reassembly and connection tracking may increase memory usage
**Mitigation:**
- Use bounded buffers
- Implement connection limits
- Monitor memory usage
- Fail-closed on exhaustion

### Risk 4: Time Overrun
**Risk:** 10-week timeline may be too aggressive
**Mitigation:**
- Prioritize critical path (TCP basic functionality)
- Defer optional features (advanced TCP options)
- Cut scope if needed
- Focus on production readiness over completeness

## Acceptance Criteria

### Must Have (P0)
- ✅ Device abstraction high-severity issues fixed
- ✅ TCP socket API functional (connect, listen, accept, close)
- ✅ TCP basic data transfer working
- ✅ All verification gates passing
- ✅ TCP unit tests passing
- ✅ TCP integration tests passing

### Should Have (P1)
- ✅ TCP retransmission working
- ✅ TCP flow control working
- ✅ TCP connection tracking working
- ✅ TCP performance benchmarks
- ✅ Enhanced monitoring across subsystems
- ✅ Updated documentation

### Nice to Have (P2)
- TCP congestion control (advanced)
- TCP options (window scaling, timestamps)
- TCP stress tests
- TCP conformance tests
- Advanced monitoring (profiling, tracing)

## Verification Gates

### Phase 2 Verification Checklist
- [ ] Device abstraction fixes passing tests
- [ ] TCP unit tests passing
- [ ] TCP integration tests passing
- [ ] TCP performance benchmarks acceptable
- [ ] All verification gates passing (host tests, kernel build, Isabelle, QEMU smoke)
- [ ] TCP QEMU smoke test passing
- [ ] Monitoring verification passing
- [ ] Documentation complete and reviewed
- [ ] No new verification failures
- [ ] No regressions from Phase 1

## Rollback Plan

If Phase 2 introduces critical issues:
1. Revert TCP implementation (git revert or branch)
2. Keep device fixes (they're independent)
3. Keep monitoring enhancements (they're low-risk)
4. Re-run verification to ensure Phase 1 still passing
5. Address issues before retrying TCP work

## Post-Phase 2

### Potential Phase 3 Work
- IPv6 full support
- Advanced TCP features (TLS, QUIC)
- Advanced device drivers (GPU, sound)
- Hotplug device support
- Power management
- Virtualization enhancements

## References

- Network Architecture: `docs/NETWORK_ARCHITRACTION.md`
- Device Architecture: `docs/DEVICE_ABSTRACTION.md`
- Network Troubleshooting: `docs/NETWORK_TROUBLESHOOTING.md`
- Device Troubleshooting: `docs/DEVICE_TROUBLESHOOTING.md`
- Phase 1 Summary: Phase 1 kernel and network production hardening
- RFC 793: TCP Specification
- RFC 1122: TCP Requirements for Internet Hosts
- RFC 2581: TCP Congestion Control
- Virtio Spec: https://docs.oasis-open.org/virtio/virtio/v1.3/
