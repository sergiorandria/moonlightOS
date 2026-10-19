# MoonlightOS Device Discovery Troubleshooting Guide

This guide helps diagnose and resolve common device discovery and initialization issues in MoonlightOS.

## Quick Checklist

- [ ] QEMU devices are configured correctly
- [ ] Virtio-mmio base address is correct (0x10001000)
- [ ] Device IDs match platform.h definitions
- [ ] IRQ routing is configured
- [ ] MMIO leaves are mapped in page tables
- [ ] Driver threads are initialized
- [ ] Monitoring markers appear in boot log

## Common Issues

### 1. Device Not Found

**Symptoms:**
- Kernel log shows no device discovery messages
- Driver thread parks immediately
- "[DEV] TYPE: found" markers missing

**Diagnosis Steps:**

1. **Check QEMU Configuration**
   ```bash
   # Verify QEMU has virtio devices
   ps aux | grep qemu
   # Should contain: -device virtio-net-device, -device virtio-blk-device, etc.
   ```

2. **Check Virtio-MMIO Base Address**
   - Verify `VIRTIO0_BASE = 0x10001000` in `kernel/platform.h`
   - Check QEMU virtio-mmio base matches
   - Verify transport spacing (0x1000 per transport)

3. **Check Device ID Definitions**
   - Verify `VIRTIO_DEV_NET = 1` in `kernel/platform.h`
   - Verify `VIRTIO_DEV_BLK = 2` in `kernel/platform.h`
   - Check `virtio_ident_match()` uses correct IDs

4. **Check Discovery Loop**
   - Verify loop bounds: `VIRTIO_NTRANSPORTS = 8`
   - Check transport index calculation: `VIRTIO0_BASE + ti * 0x1000`
   - Verify identity register offsets (0, 4, 8)

**Solution:**
- Fix QEMU device arguments
- Correct platform.h constants
- Verify discovery loop bounds

### 2. IRQ Not Firing

**Symptoms:**
- Device discovered but driver never wakes
- IRQ count not increasing
- Driver parks in WAIT state

**Diagnosis Steps:**

1. **Check PLIC Enable**
   - Verify `irq_plic_enable(irq)` was called
   - Check PLIC enable registers (ENABLE_S for S-mode)
   - Verify IRQ number is correct (1 + transport_index)

2. **Check IRQ Bind**
   - Verify `irq_bind(irq, tid, kind, bits)` succeeded
   - Check `irq_routes[]` table has entry
   - Verify kind is not `IRQ_KIND_STUB`

3. **Check Notify Bit**
   - Verify notify bit matches userspace expectation
   - Check `NET_IRQ_BIT = 0x1`, `BLK_IRQ_BIT = 0x2`, etc.
   - Verify thread reads notify word from V2_WAIT

4. **Check Thread State**
   - Verify thread is WAIT-blocked (not RUNNABLE)
   - Check `threads[tid].state == T_BLOCKED`
   - Verify thread is parked in correct state

**Solution:**
- Fix PLIC enable call
- Fix IRQ bind parameters
- Correct notify bit values
- Check thread initialization

### 3. MMIO Access Fault

**Symptoms:**
- Page fault on MMIO access
- Driver crashes on register read/write
- "[DEV] TYPE: found" but driver fails

**Diagnosis Steps:**

1. **Check MMIO Leaf Mapping**
   - Verify leaf is mapped in `kboot.c` pagetable_init
   - Check VPN1 index matches `dev_leaves.h`
   - Verify leaf entry is not zero

2. **Check Thread ID**
   - Verify thread ID matches leaf owner
   - Check `T_NET = 6`, `T_CRYPTBLK = 9`, etc.
   - Verify thread table has correct entry

3. **Check MMIO UVA**
   - Verify UVA matches leaf mapping
   - Check `BLK_HAL_MMIO_UVA = 0x80C00000`
   - Verify userspace driver uses correct UVA

4. **Check Permissions**
   - Verify PTABLE_RW flag is set
   - Check leaf is not PTABLE_X (no execute)
   - Verify permissions are RW only

**Solution:**
- Fix page table wiring
- Correct thread ID
- Verify MMIO UVA constants
- Check permission flags

### 4. Wrong Device Order (Input Devices)

**Symptoms:**
- Keyboard events go to mouse driver
- Mouse events go to keyboard driver
- Input not working correctly

**Diagnosis Steps:**

1. **Check QEMU Device Order**
   - QEMU attaches backends last-first
   - Check `-device virtio-keyboard-device -device virtio-mouse-device`
   - Mouse should be first dev-18, keyboard second

2. **Check Discovery Logic**
   - Verify mouse is assigned first (input_found == 0)
   - Verify keyboard is assigned second (input_found == 1)
   - Check logic in `device.c` lines 126-144

3. **Check IRQ Assignment**
   - Verify mouse IRQ != keyboard IRQ
   - Check `MOUSE_IRQ_BIT = 0x8`, `KBD_IRQ_BIT = 0x4`
   - Verify IRQ routes are correct

**Solution:**
- Read config.subsel register to distinguish devices
- Remove order assumption
- Implement subtype check (keyboard=1, mouse=2)

### 5. GUI Not Working

**Symptoms:**
- No framebuffer output
- "GUI: no bochs" message
- Resolution incorrect

**Diagnosis Steps:**

1. **Check PCI Device**
   - Verify bochs-display device is present
   - Check vendor/device ID (0x1234/0x1111)
   - Verify PCI scan finds device

2. **Check BAR Programming**
   - Verify BAR0 is assigned to `GUI_LFB_PHYS`
   - Check BAR size is sane (≥ 800x600x32)
   - Verify BAR alignment

3. **Check VBE Mode**
   - Verify VBE registers are programmed
   - Check resolution (800x600x32)
   - Verify enable bit is set

4. **Check MMIO Mapping**
   - Verify LFB leaf is mapped (512 pages)
   - Verify ECAM leaf is mapped (16 pages)
   - Check VPN indices (6 and 7)

**Solution:**
- Add bochs-display to QEMU command
- Fix PCI BAR programming
- Correct VBE mode settings
- Verify page table wiring

### 6. Stub Route Issues

**Symptoms:**
- Spurious IRQ completions
- Unknown devices not ignored
- IRQ storms

**Diagnosis Steps:**

1. **Check Known Device List**
   - Verify `v2_virtio_dev_known()` includes device
   - Check `dev.h` has device ID
   - Verify device is catalogued

2. **Check Owner Thread**
   - Verify `v2_virtio_owner_tid()` returns -1 for unowned
   - Check device is not owned yet
   - Verify stub route is for unowned only

3. **Check Stub Bind**
   - Verify `irq_bind(irq, 0, IRQ_KIND_STUB, 0)` called
   - Check tid=0 for stub routes
   - Verify kind=IRQ_KIND_STUB

**Solution:**
- Add device to known list
- Fix owner thread check
- Verify stub bind parameters

## Debugging Tools

### Kernel Logging

Add kernel messages to trace discovery:
```c
kputs("[DEV] Scanning transport "); kputdec(ti); kputs("\n");
kputs("[DEV] Found device ID "); kputdec(id); kputs("\n");
kputs("[DEV] IRQ "); kputdec(irq); kputs(" bound to TID "); kputdec(tid); kputs("\n");
```

### Device Statistics

Monitor device discovery metrics:
```c
const kernel_subsys_stats_t *stats = kernel_monitor_get_subsys_stats(KERNEL_SUBSYS_DEVICE);
printf("Devices discovered: %lu\n", stats->device.devices_discovered);
printf("Devices initialized: %lu\n", stats->device.devices_initialized);
printf("Devices failed: %lu\n", stats->device.devices_failed);
```

### QEMU Monitor

Use QMP to inspect device state:
```bash
# List devices
echo '{"execute":"info","arguments":{"name":"qtree"}}' | nc -U /tmp/qemu-monitor.sock

# Check MMIO regions
echo '{"execute":"info","arguments":{"name":"meminfo"}}' | nc -U /tmp/qemu-monitor.sock

# Check IRQ status
echo '{"execute":"info","arguments":{"name":"irq"}}' | nc -U /tmp/qemu-monitor.sock
```

### Host Tests

Run device HAL tests on host:
```bash
cd $(git rev-parse --show-toplevel)
gcc -Wall -Wextra -Werror -o /tmp/test_blk_hal tests/test_blk_hal.c && /tmp/test_blk_hal
```

## Performance Issues

### Slow Discovery

**Symptoms:**
- Long boot time
- Discovery loop takes many iterations
- Page table walks slow

**Diagnosis:**
- Check discovery loop bounds (should be 8 transports)
- Verify no nested loops
- Monitor timing with kernel_monitor

**Solution:**
- Optimize discovery loop
- Reduce page table walk overhead
- Cache device identity

### IRQ Storms

**Symptoms:**
- High IRQ rate
- Driver thread always waking
- System unresponsive

**Diagnosis:**
- Check IRQ rate in monitoring stats
- Verify device is not generating spurious IRQs
- Check driver acknowledges IRQs correctly

**Solution:**
- Fix device driver IRQ handling
- Add IRQ coalescing
- Check for stuck IRQ lines

## Verification

### Smoke Test

Run QEMU smoke test to verify device discovery:
```bash
cd $(git rev-parse --show-toplevel)
./tools/run_qemu.sh
# Look for:
# "[DEV] BLK: found, IRQ bound to T_CRYPTBLK"
# "[DEV] INPUT: kbd found"
# "[DEV] INPUT: mouse found"
# "[DEV] GUI: bochs 800x600x32"
```

### Unit Tests

Run device HAL unit tests:
```bash
gcc -Wall -Wextra -Werror -o /tmp/test_blk_hal tests/test_blk_hal.c && /tmp/test_blk_hal
gcc -Wall -Wextra -Werror -o /tmp/test_irq tests/test_irq.c kernel/irq.c kernel/kernel_monitor.c && /tmp/test_irq
```

### Kernel Build

Build kernel to verify device code compiles:
```bash
cd $(git rev-parse --show-toplevel)/kernel
make clean
make
```

## When to Escalate

Escalate to hardware or firmware team if:

1. **QEMU Issues:**
   - Virtio device not responding
   - MMIO access errors
   - IRQ not reaching PLIC

2. **Platform Issues:**
   - Wrong base addresses
   - Incorrect IRQ numbers
   - PCI configuration errors

3. **Architecture Issues:**
   - HAL contract violations
   - MMIO leaf conflicts
   - Thread ID mismatches

## Adding New Devices

### Step-by-Step Guide

1. **Add Device ID to platform.h**
   ```c
   #define VIRTIO_DEV_NEWDEVICE 42u
   ```

2. **Update dev.h catalogs**
   ```c
   static inline int v2_virtio_dev_known(unsigned id) {
       case VIRTIO_DEV_NEWDEVICE: return 1;
   }
   static inline int v2_virtio_dev_live(unsigned id) {
       case VIRTIO_DEV_NEWDEVICE: return 1;
   }
   ```

3. **Add MMIO leaf to dev_leaves.h**
   ```c
   {T_NEW_DRIVER, vpn1, pages, VIRTIO_DEV_NEWDEVICE},
   ```

4. **Add discovery code to device.c**
   ```c
   if (virtio_ident_match(tr[0], tr[1], tr[2], (uint32_t)VIRTIO_DEV_NEWDEVICE)) {
       newdevice_virtio_irq = (uint32_t)(1 + ti);
       break;
   }
   ```

5. **Bind IRQ**
   ```c
   irq_plic_enable(newdevice_virtio_irq);
   irq_bind(newdevice_virtio_irq, (uint8_t)T_NEW_DRIVER, IRQ_KIND_NEWDEVICE, NEWDEVICE_IRQ_BIT);
   ```

6. **Map MMIO leaf in kboot.c**
   ```c
   l1_t[T_NEW_DRIVER][vpn1] = (uint64_t)l0_newdevicemmio | PTABLE_RW;
   ```

7. **Implement userspace driver**
   - Create `userspace/newdevice/v2_main.c`
   - Program virtqueues
   - Handle IRQs
   - Implement protocol

8. **Add thread to services.h**
   ```c
   #define T_NEW_DRIVER 11
   ```

9. **Initialize thread in kboot.c**
   ```c
   enter_thread(T_NEW_DRIVER, userspace/newdevice/v2_main.c);
   ```

## References

- Device Architecture: `docs/DEVICE_ABSTRACTION.md`
- HAL Contract: `kernel/blk_hal.h`
- Platform Constants: `kernel/platform.h`
- Implementation: `kernel/device.c`, `kernel/irq.c`
- Virtio Spec: https://docs.oasis-open.org/virtio/virtio/v1.3/
