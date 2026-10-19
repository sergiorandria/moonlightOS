# MoonlightOS Network Troubleshooting Guide

This guide helps diagnose and resolve common network issues in MoonlightOS.

## Quick Checklist

- [ ] QEMU networking configured correctly (`-netdev user`)
- [ ] Kernel discovers virtio-net device
- [ ] IRQ routing to T_NET (thread 6) working
- [ ] Network service (v2_main.c) running
- [ ] Firewall (qube 4) operational
- [ ] IOMMU DMA validation passing
- [ ] Socket table not full (≤ 8 sockets)
- [ ] UDP queue not full (≤ 4 slots)

## Common Issues

### 1. No Network Connectivity

**Symptoms:**
- ARP requests not resolving
- No packets transmitted
- ICMP echoes failing

**Diagnosis Steps:**

1. **Check QEMU Configuration**
   ```bash
   # Verify QEMU has user networking
   ps aux | grep qemu
   # Should contain: -netdev user,id=net0
   ```

2. **Check Kernel Device Discovery**
   - Look for virtio-mmio device scan in kernel boot messages
   - Verify device is detected at expected MMIO address
   - Check T_NET thread is created (thread 6)

3. **Check IRQ Routing**
   - Verify `NET_IRQ_BIT` (bit 6) is enabled in PLIC
   - Check IRQ handler routes to T_NET
   - Monitor IRQ count in driver stats (`net_st.irqs`)

4. **Check Network Service**
   - Verify v2_main.c ELF is loaded
   - Check IPC markers: "[net] send tcb=1 -> 4"
   - Ensure T_NET thread is not blocked

**Solution:**
- Fix QEMU networking arguments
- Rebuild kernel with correct device discovery
- Verify IRQ bit mapping in `kernel/irq.c`

### 2. Packets Being Dropped

**Symptoms:**
- TX/RX drop counters increasing
- UDP queue full
- Socket operations failing

**Diagnosis Steps:**

1. **Check Driver Statistics**
   ```c
   net_stats_t stats;
   net_driver_stats(&stats);
   // Check: stats.tx_drop, stats.rx_drop, stats.qfull_fail
   ```

2. **Check UDP Queue Depth**
   - Verify `s_qcount` ≤ 4 in `stack.c`
   - Check for queue-full drops (`NET_UDP_QDEPTH`)

3. **Check Socket Table**
   - Verify socket count ≤ 8 (`NET_SOCK_MAX`)
   - Check for duplicate port bindings

4. **Check IOMMU Validation**
   - Verify `g_iommu_bound` is true
   - Check `net_st.iommu_fail` counter
   - Validate DMA range is within pool

**Solution:**
- Increase queue depth (requires code change)
- Close unused sockets
- Fix IOMMU window configuration
- Check for packet storms

### 3. ARP Resolution Failing

**Symptoms:**
- ARP requests sent but no replies
- `net_arp_lookup()` returning -1
- IP packets not transmitted

**Diagnosis Steps:**

1. **Check ARP Cache**
   - Verify ARP table has entries (≤ 8)
   - Check entry age (60-second expiry)
   - Verify MAC addresses are valid

2. **Check IP Configuration**
   - Verify `NET_IP_SELF` is set (default: 10.0.2.15)
   - Check gateway `NET_IP_GW` (default: 10.0.2.2)
   - Verify subnet mask `NET_IP_SUBNET` (default: 255.255.255.0)

3. **Check QEMU SLIRP Gateway**
   - QEMU user networking defaults to 10.0.2.2 gateway
   - Verify target IP is in 10.0.2.0/24 subnet
   - Check firewall allows ARP replies

4. **Check ARP Packet Construction**
   - Verify ARP header offsets are correct
   - Check MAC address in ARP packet
   - Validate hardware type (0x0001 for Ethernet)

**Solution:**
- Reset ARP cache via `net_arp_init()`
- Run DHCP to refresh IP configuration
- Verify QEMU SLIRP settings
- Check ARP frame building in `arp_cache.c`

### 4. Timeouts Not Firing

**Symptoms:**
- Blocking recv hangs indefinitely
- Waiter not expiring
- Socket close not cancelling timeout

**Diagnosis Steps:**

1. **Check Waiter Deadline**
   - Verify deadline is set correctly (now + timeout)
   - Check wrap-safe comparison in `net_waiter_expire()`
   - Ensure timeout is not 0 (immediate return)

2. **Check rdtime() Monotonicity**
   - Verify `rdtime()` returns increasing values
   - Check for time overflow (64-bit, should not happen)

3. **Check Waiter Clear on Close**
   - Verify `net_waiter_clear()` called on socket close
   - Check waiter armed flag is cleared
   - Ensure deadline is reset to 0

4. **Check ASEND Non-Blocking**
   - Verify `net_wake_reply()` uses `u_asend()`
   - Check for dead owner validation
   - Ensure reply doesn't block on full queue

**Solution:**
- Fix waiter deadline calculation
- Clear waiter on socket close
- Add owner validation in `net_wake_reply()`
- Check timeout value is reasonable (> 0)

### 5. IOMMU Validation Failures

**Symptoms:**
- `net_st.iommu_fail` counter increasing
- TX/RX operations failing
- Driver rejecting DMA buffers

**Diagnosis Steps:**

1. **Check IOMMU Binding**
   - Verify `g_iommu_bound` is true
   - Check `iommu_map()` succeeded during init
   - Verify device ID is correct

2. **Check DMA Range**
   - Verify `g_dma_base` and `g_dma_len` are set
   - Check buffer address is within DMA pool
   - Validate alignment (PAGE_SIZE)

3. **Check IOMMU Window Permissions**
   - Verify LOAD permission for TX buffers
   - Verify STORE permission for RX buffers
   - Check IOMMU state is not corrupted

4. **Check Capability Sealing**
   - Verify IOMMU cap is valid and sealed
   - Check `cheri_tag_get()` returns true
   - Validate capability permissions

**Solution:**
- Rebind IOMMU window via `net_driver_set_iommu()`
- Fix DMA buffer allocation
- Verify IOMMU state initialization
- Check capability revocation

### 6. Socket Operation Failures

**Symptoms:**
- `S_OPEN` returning S_ERR
- `S_SEND` failing on valid socket
- `S_RECV` returning S_EMPTY repeatedly

**Diagnosis Steps:**

1. **Check Socket Ownership**
   - Verify owner ID matches caller
   - Check socket is marked as used
   - Validate port is unique

2. **Check Socket Type**
   - Verify kind is `NET_SOCK_UDP`
   - TCP sockets are rejected in Phase 1
   - Check `net_sock_open()` returns valid ID

3. **Check RPC IPC**
   - Verify QX capability for cross-qube calls
   - Check message tag is valid
   - Validate frame grants succeed

4. **Check Waiter State**
   - Verify waiter is armed for blocking recv
   - Check deadline is set correctly
   - Ensure waiter not already expired

**Solution:**
- Fix socket ownership validation
- Use UDP sockets only (TCP not implemented)
- Verify QX IPC setup
- Check waiter lifecycle

### 7. Memory Corruption

**Symptoms:**
- Random crashes in network service
- Packet data corruption
- Assertion failures

**Diagnosis Steps:**

1. **Check Buffer Bounds**
   - Verify all array accesses are bounded
   - Check circular queue indexing
   - Validate string/buffer copies

2. **Check Frame Grants**
   - Verify grant size matches actual data
   - Check GRANT succeeds before UNMAP
   - Validate temporary mappings

3. **Check CHERI Bounds**
   - Verify capability bounds are exact
   - Check for capability tag corruption
   - Validate permission bits

4. **Check Race Conditions**
   - Verify single-threaded network service
   - Check for concurrent queue access
   - Validate interrupt safety

**Solution:**
- Add bounds checks before array access
- Fix grant/unmap ordering
- Validate CHERI capabilities
- Add memory barriers where needed

## Debugging Tools

### Kernel Logging

Enable kernel messages to debug device discovery and IRQ routing:
```c
kputs("NET: device found at 0x...\n");
```

### Driver Statistics

Monitor driver performance counters:
```c
net_stats_t stats;
net_driver_stats(&stats);
printf("TX ok: %lu, drop: %lu, pending: %u\n",
       stats.tx_ok, stats.tx_drop, stats.tx_pending);
```

### Network Service Markers

Add IPC markers to trace RPC flow:
```c
kputs("[net] S_OPEN received\n");
kputs("[net] S_DATA sent\n");
```

### QEMU Monitor

Use QMP to inspect device state:
```bash
# Send keys to QEMU
echo '{"execute":"send-key","keys":["ctrl","c"]}' | nc -U /tmp/qemu-monitor.sock

# Check device state
echo '{"execute":"info","arguments":{"name":"status"}}' | nc -U /tmp/qemu-monitor.sock
```

### Host Tests

Run network stack tests on host:
```bash
cd $(git rev-parse --show-toplevel)
make test_net_stack
./tests/test_net_stack
```

## Performance Issues

### High Latency

**Symptoms:**
- Slow packet processing
- Delayed responses
- Timeout warnings

**Diagnosis:**
- Check drain loop efficiency (`NET_MAX_DRAIN`)
- Verify IOMMU validation overhead
- Monitor queue depth (`tx_pending`, `rx_pending`)

**Solution:**
- Increase drain limit
- Optimize IOMMU checks
- Batch packet processing

### Low Throughput

**Symptoms:**
- Packet rate lower than expected
- Queue-full drops
- Device underutilization

**Diagnosis:**
- Check virtio ring size
- Verify interrupt frequency
- Monitor packet size distribution

**Solution:**
- Increase queue depth
- Optimize interrupt coalescing
- Use jumbo frames if supported

## Verification

### Smoke Test

Run QEMU smoke test to verify basic networking:
```bash
cd $(git rev-parse --show-toplevel)
./tools/run_qemu.sh
# Look for: "[net] send tcb=1 -> 4"
```

### Unit Tests

Run network stack unit tests:
```bash
make test_net_stack
./tests/test_net_stack
```

### Integration Tests

Test full network path with firewall:
```bash
# Start QEMU with network
./tools/run_qemu.sh

# In QEMU, test ARP resolution
# (if shell supports network commands)
```

## When to Escalate

Escalate to kernel or device team if:

1. **Kernel Issues:**
   - Device discovery fails
   - IRQ routing broken
   - Capability system errors

2. **IOMMU Issues:**
   - Persistent validation failures
   - DMA window corruption
   - Capability revocation errors

3. **Hardware Issues:**
   - Virtio device not responding
   - MMIO access errors
   - Device initialization failures

## References

- Network Architecture: `docs/NETWORK_ARCHITECTURE.md`
- Design Specs: `docs/superpowers/specs/2026-*-net-*.md`
- Implementation: `userspace/net/`, `userspace/drivers/virtio_net.c`
- Kernel Mechanism: `kernel/device.c`, `kernel/irq.c`
