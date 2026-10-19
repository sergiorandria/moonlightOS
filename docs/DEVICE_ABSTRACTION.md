# MoonlightOS Device Abstraction Layer

## Overview

MoonlightOS implements a microkernel device abstraction layer with strict separation between kernel mechanism and userspace policy. The kernel only handles device discovery, IRQ routing, and MMIO mapping; all device programming, protocol logic, and I/O operations are implemented in userspace driver compartments.

## Architecture Principles

1. **Kernel Mechanism Only**: The kernel only discovers devices, routes IRQs, and maps MMIO. No device programming, feature negotiation, or I/O operations.
2. **Userspace Policy**: All driver logic (virtqueue programming, DMA, protocol) lives in userspace compartments.
3. **Capability-Based Security**: MMIO access is restricted via page table leaves; IRQ routing uses capability-based notify bits.
4. **Fail-Closed Design**: Missing devices don't cause failures; unknown devices are ignored.
5. **Bounded Resources**: All tables and loops have fixed sizes; no dynamic allocation.

## Components

### Kernel Side (`kernel/`)

#### Device Discovery (`kernel/device.c`)
- Scans virtio-mmio transports for devices
- Scans PCI bus for GUI framebuffer
- Records IRQ numbers and transport indices
- Calls HAL functions for device-specific discovery

**Discovery Flow:**
```
Boot → device_init()
  → Scan virtio-mmio transports (0x10001000 + i*0x1000)
  → Match device ID (net=1, blk=2, input=18, etc.)
  → Record IRQ = 1 + transport_index
  → Call irq_plic_enable() and irq_bind()
  → Map MMIO leaf into owner thread's page table
```

#### HAL Contract (`kernel/blk_hal.h`)
- Defines kernel responsibilities for block devices
- Specifies identity-only reads (magic/version/device-id)
- Documents what kernel MUST NOT do (virtqueues, DMA, I/O)
- Provides userspace constants (MMIO UVA, IRQ bit, TID)

**HAL Contract for Block Devices:**
- Kernel MUST:
  1. Scan virtio-mmio transports for virtio-blk
  2. Record PLIC IRQ number
  3. Enable + bind IRQ → T_CRYPTBLK with BLK_IRQ_BIT
  4. Map transport MMIO into tid 9's U-leaf
  5. Dispatch IRQ notifications to owner thread

- Kernel MUST NOT:
  - Program virtqueues or descriptor rings
  - Negotiate device features
  - Issue I/O (read/write sectors)
  - Allocate or manage DMA buffers
  - Touch device-specific config beyond identity

#### IRQ Routing (`kernel/irq.c`)
- Maintains route table: IRQ → (tid, kind, notify-bit)
- Claims PLIC interrupt on delivery
- OR-accumulates notify badge into owner thread's word
- Wakes WAIT-blocked owners

**IRQ Kinds:**
- `IRQ_KIND_NET`: Network device (tid 6, NET_IRQ_BIT)
- `IRQ_KIND_BLK`: Block device (tid 9, BLK_IRQ_BIT)
- `IRQ_KIND_INPUT`: Input devices (tid 10, KBD/MOUSE_IRQ_BIT)
- `IRQ_KIND_STUB`: Known but unowned device (no wake)

**IRQ Flow:**
```
Device IRQ → PLIC → kernel IRQ handler
  → irq_lookup(irq)
  → If kind != STUB: OR bits into threads[tid].notify
  → If thread WAIT-blocked: wake with notify word
  → Claim PLIC interrupt
  → Return to userspace driver
```

#### MMIO Leaf Mapping (`kernel/dev_leaves.h`)
- Catalog of MMIO windows and their owners
- Bounded table (16 entries)
- Live entries wired in `kboot.c` pagetable_init
- Reserved entries for future devices

**Leaf Catalog:**
```
Index | Owner (tid) | VPN1 | Pages | Virtio ID
------|------------|------|-------|----------
0     | T_NET (6)  | 5    | 8     | VIRTIO_DEV_NET
1     | T_CRYPTBLK (9) | 6 | 8 | VIRTIO_DEV_BLK
2     | T_VAULT (8) | 5 | 8 | VIRTIO_DEV_RNG
3     | T_GUI (10) | 6 | 512 | 0 (PCI LFB)
4     | T_GUI (10) | 7 | 16 | 0 (PCI ECAM)
5     | T_GUI (10) | 9 | 8 | VIRTIO_DEV_INPUT (kbd)
6     | T_GUI (10) | 10 | 8 | VIRTIO_DEV_INPUT (mouse)
7-15  | UNOWNED   | 0    | 0     | Reserved
```

#### Device Identity (`kernel/dev.h`, `virtio_ident.h`)
- Catalog of virtio device IDs
- Helper functions for identity matching
- Known vs live device classification

**Known Devices:** net, blk, console, rng, balloon, scsi, 9p, gpu, input, vsock, sound, fs
**Live Devices (with drivers):** net, blk, rng, input

### Userspace Side (`userspace/`)

#### Network Driver (`userspace/drivers/virtio_net.c`)
- CHERI compartment with IOMMU isolation
- Virtqueue programming (TX/RX)
- DMA buffer validation
- Completion processing

#### Block Driver (`userspace/cryptblk/v2_main.c`)
- Sector AEAD encryption/decryption
- Virtqueue programming
- DMA buffer management
- File system operations

#### Input Driver (`userspace/drivers/virtio_input.c`)
- Keyboard and mouse handling
- Virtqueue programming
- Event parsing

#### RNG Driver (`userspace/vault/v2_main.c`)
- Random number generation
- Virtqueue programming
- Entropy accumulation

## Data Flow

### Device Discovery Flow

```
1. kboot() calls device_init()
2. Scan virtio-mmio transports (8 transports at 0x10001000 + i*0x1000)
3. For each transport:
   a. Read tr[0] = magic (0x74726976 "virt")
   b. Read tr[1] = version (2 = modern)
   c. Read tr[2] = device ID
   d. If match known device: record IRQ = 1 + transport_index
4. Call irq_plic_enable(irq)
5. Call irq_bind(irq, tid, kind, notify_bit)
6. Map MMIO leaf into owner thread's page table
7. kputs("[DEV] TYPE: found\n")
```

### IRQ Delivery Flow

```
1. Device raises IRQ
2. PLIC routes to hart 0 S-context
3. Kernel IRQ handler (irq_trap) claims PLIC interrupt
4. irq_lookup(irq) → (tid, kind, bits)
5. If kind == STUB:
   - Complete IRQ without wake
6. Else:
   - threads[tid].notify |= bits
   - If threads[tid].state == T_BLOCKED:
     - threads[tid].state = T_RUNNABLE
     - threads[tid].regs[10] = notify word
7. Complete PLIC interrupt
8. Return to userspace
9. Driver thread wakes, reads notify word, processes device
```

### MMIO Access Flow

```
1. Driver thread (e.g., T_NET) runs in userspace
2. Accesses MMIO at UVA (e.g., 0x80800000 for NET)
3. Page table walk:
   - l0 table (thread-specific) → l1[vpn1]
   - l1[vpn1] → l0_netmmio (8 transport pages)
   - l0_netmmio[vpn0] → physical page
4. Permission check: RW, never X
5. Physical access to virtio-mmio registers
6. Device responds to MMIO read/write
```

## Supported Devices

### Network (VIRTIO_DEV_NET = 1)
- **Owner:** T_NET (thread 6)
- **MMIO UVA:** 0x80800000 (VPN[1]=5)
- **IRQ Bit:** NET_IRQ_BIT (0x1)
- **Userspace Driver:** `userspace/drivers/virtio_net.c`
- **Features:** Ethernet, ARP, IP, UDP, ICMP

### Block (VIRTIO_DEV_BLK = 2)
- **Owner:** T_CRYPTBLK (thread 9)
- **MMIO UVA:** 0x80C00000 (VPN[1]=6)
- **IRQ Bit:** BLK_IRQ_BIT (0x2)
- **Userspace Driver:** `userspace/cryptblk/v2_main.c`
- **Features:** Sector AEAD, filesystem, encryption

### RNG (VIRTIO_DEV_RNG = 4)
- **Owner:** T_VAULT (thread 8)
- **MMIO UVA:** 0x80A00000 (VPN[1]=5)
- **IRQ Bit:** RNG_IRQ_BIT_RESERVED (0x10)
- **Userspace Driver:** `userspace/vault/v2_main.c`
- **Features:** Random number generation

### Input (VIRTIO_DEV_INPUT = 18)
- **Owner:** T_GUI (thread 10)
- **MMIO UVA:** 0x81200000 (kbd), 0x81400000 (mouse)
- **IRQ Bit:** KBD_IRQ_BIT (0x4), MOUSE_IRQ_BIT (0x8)
- **Userspace Driver:** `userspace/drivers/virtio_input.c`
- **Features:** Keyboard, mouse events

### GUI (PCI Bochs Display)
- **Owner:** T_GUI (thread 10)
- **MMIO UVA:** 0x81000000 (LFB), 0x80E00000 (ECAM)
- **IRQ:** None (polling mode)
- **Userspace Driver:** `userspace/gui/v2_main.c`
- **Features:** Framebuffer, VBE mode setting

## Reserved Devices

The following devices are catalogued but not yet implemented:

- **Console (3):** Serial console driver
- **Balloon (5):** Memory balloon
- **SCSI (8):** SCSI storage
- **9P (9):** Plan 9 filesystem
- **GPU (16):** GPU acceleration
- **VSOCK (19):** VM sockets
- **Sound (25):** Audio device
- **FS (26):** Virtio filesystem

## Security Model

### Capability-Based MMIO Access
- MMIO windows mapped only into owner thread's page table
- Other threads have no access (page fault on access)
- RW permissions only, never X (W^X intact)
- Leaf exclusivity asserted at boot

### IRQ Gating
- IRQs only routed to owning thread
- Notify bits are capability-based (userspace reads from V2_WAIT)
- Stub routes complete IRQs without waking (prevents spurious wakes)
- PLIC enable only for bound IRQs

### Fail-Closed Behavior
- Missing devices leave IRQs unbound
- Unknown devices ignored (no crash)
- Invalid parameters return errors
- Drivers park if device not found

## Adding a New Device

### Step 1: Add Device ID
Add to `kernel/platform.h`:
```c
#define VIRTIO_DEV_NEWDEVICE 42u
```

### Step 2: Update Catalogs
Add to `kernel/dev.h`:
```c
static inline int v2_virtio_dev_known(unsigned id)
{
    // Add case VIRTIO_DEV_NEWDEVICE: return 1;
}

static inline int v2_virtio_dev_live(unsigned id)
{
    // Add case VIRTIO_DEV_NEWDEVICE: return 1;
}
```

Add to `kernel/dev_leaves.h`:
```c
static const dev_leaf_desc_t v2_dev_leaves[DEV_LEAVES_MAX] = {
    // ... existing entries ...
    {T_NEW_DRIVER, vpn1, pages, VIRTIO_DEV_NEWDEVICE},
};
```

### Step 3: Define IRQ Bit
Add to `kernel/platform.h`:
```c
#define NEWDEVICE_IRQ_BIT 0x100UL
```

### Step 4: Add Discovery Code
Add to `kernel/device.c`:
```c
for (int ti = 0; ti < VIRTIO_NTRANSPORTS; ti++)
{
    volatile uint32_t *tr = (volatile uint32_t *)(VIRTIO0_BASE + (unsigned long)ti * 0x1000UL);
    if (virtio_ident_match(tr[0], tr[1], tr[2], (uint32_t)VIRTIO_DEV_NEWDEVICE))
    {
        newdevice_virtio_irq = (uint32_t)(1 + ti);
        break;
    }
}
if (newdevice_virtio_irq != VIRTIO_IRQ_NOT_FOUND)
{
    irq_plic_enable(newdevice_virtio_irq);
    (void)irq_bind(newdevice_virtio_irq, (uint8_t)T_NEW_DRIVER, IRQ_KIND_NEWDEVICE, NEWDEVICE_IRQ_BIT);
    kputs("[DEV] NEWDEVICE: found\n");
}
```

### Step 5: Map MMIO Leaf
Add to `kernel/kboot.c` pagetable_init:
```c
l1_t[T_NEW_DRIVER][vpn1] = (uint64_t)l0_newdevicemmio | PTABLE_RW;
```

### Step 6: Add IRQ Kind
Add to `kernel/irq.h`:
```c
#define IRQ_KIND_NEWDEVICE 5u
```

Add validation to `kernel/irq.c`:
```c
if (kind != IRQ_KIND_NET && kind != IRQ_KIND_BLK && kind != IRQ_KIND_INPUT &&
    kind != IRQ_KIND_STUB && kind != IRQ_KIND_NEWDEVICE) {
    return -1;
}
```

### Step 7: Implement Userspace Driver
Create `userspace/newdevice/v2_main.c`:
- Virtqueue programming
- DMA buffer management
- Protocol implementation
- IRQ handling (read notify word, process device)

### Step 8: Add Service Thread
Add to `kernel/services.h`:
```c
#define T_NEW_DRIVER 11
```

### Step 9: Update kboot
Add thread initialization in `kernel/kboot.c`:
```c
enter_thread(T_NEW_DRIVER, userspace/newdevice/v2_main.c);
```

## Current Limitations

### Phase 1 Scope
- **Fixed resolution:** GUI hardcoded to 800x600x32
- **No hotplug:** Devices must be present at boot
- **No power management:** No device power state control
- **No device reset:** No device reinitialization without reboot
- **Limited virtio features:** Only basic virtio-mmio, no MSI

### Intentional Gaps
- **PCI config space:** Only GUI BAR programming, no full PCI stack
- **Device-specific quirks:** No workarounds for buggy hardware
- **Alternative transports:** No PCI virtio, only MMIO
- **Device sharing:** No device sharing between qubes

## Performance Characteristics

### Bounded Operations
- Discovery loops: 8 transports (virtio), 32 devices (PCI), 8 functions
- IRQ route table: 16 entries
- MMIO leaf catalog: 16 entries
- All operations have fixed iteration limits

### Latency
- Single MMIO read for identity (3 registers)
- IRQ lookup is O(16) table scan
- Page table walk: 3 levels (l0 → l1 → physical)
- No dynamic allocation in kernel

### Throughput
- Limited by virtio device performance
- No batch processing in kernel
- IRQ coalescing handled by userspace driver

## Verification

### Host Tests
- `tests/test_blk_hal.c`: HAL contract validation
- `tests/test_irq.c`: IRQ routing logic
- `tests/test_dev_leaves.c`: Leaf catalog validation

### Kernel Build
- All device code compiles with `-Werror`
- No warnings about MMIO access
- Page table assertions pass

### QEMU Smoke Test
- Network device: "[net] send tcb=1 -> 4"
- Block device: "BLK-HAL: virtio-blk found"
- Input devices: "INPUT: kbd found", "INPUT: mouse found"
- GUI: "GUI: bochs 800x600x32"

## Troubleshooting

### Device Not Found
1. Check QEMU command line for device
2. Verify virtio-mmio base address (0x10001000)
3. Check device ID in `platform.h`
4. Look for "[DEV] TYPE: found" in kernel log

### IRQ Not Firing
1. Verify `irq_plic_enable()` was called
2. Check `irq_bind()` succeeded
3. Verify IRQ kind is not STUB
4. Check notify bit matches userspace expectation

### MMIO Access Fault
1. Verify MMIO leaf is mapped in page table
2. Check VPN1 index matches `dev_leaves.h`
3. Verify thread ID is correct
4. Check leaf is not DEV_LEAF_UNOWNED

### Driver Not Waking
1. Verify thread is WAIT-blocked
2. Check notify word is being set
3. Verify IRQ kind wakes owner (not STUB)
4. Check thread state transition

## References

- Design specs: `docs/superpowers/specs/`
- Implementation: `kernel/device.c`, `kernel/irq.c`, `kernel/blk_hal.h`
- HAL contract: `kernel/blk_hal.h`
- Platform constants: `kernel/platform.h`
- Virtio spec: https://docs.oasis-open.org/virtio/virtio/v1.3/
