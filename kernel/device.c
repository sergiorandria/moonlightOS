/* device.c - virtio device discovery (SRP: device management).
 *
 * Split out of kboot.c (SOLID Sprint 1): net/blk/input transport
 * discovery and STUB routes for unowned devices live here. kboot() keeps
 * orchestration only. Display PCI policy (BAR assignment + VBE mode) is
 * userspace (userspace/gui/gui_hw.c, D5): the kernel only maps the fixed
 * LFB/config/VBE pages into tid 10. */
#include <stdint.h>

#include "blk_hal.h"
#include "dev.h"
#include "dev_leaves.h"
#include "irq.h"
#include "kinternal.h"
#include "platform.h"
#include "services.h"
#include "virtio_ident.h"

/* S3 Phase-2 NIC: virtio-net on an MMIO transport (riscv-virt standard
 * layout: 8 transports at 0x10001000+i*0x1000, IRQ 1+i). Measured on the
 * pinned QEMU: transports default to legacy mode (fixed with
 * -global virtio-mmio.force-legacy=off on the QEMU cmdline) and backends
 * attach last-first, so the NIC is NOT assumed at transport 0: kboot
 * scans for the modern (version-2) net device (device id 1) and records
 * its IRQ, and vm_wire_device_leaves maps ONLY that discovered transport
 * page into tid 6's single-page leaf (R1.2).
 * PLIC regs below name both hart-0 context sets (M + S); the S-context
 * set signals S-mode directly (the path that delivers on the pinned
 * QEMU), the M-context set is programmed identically as a fallback.
 * Constants live in platform.h (PLIC, virtio IDs, notify bits). */
uint32_t net_virtio_irq = VIRTIO_IRQ_NOT_FOUND;
uint32_t blk_virtio_irq = VIRTIO_IRQ_NOT_FOUND;
/* virtio-rng (vault, tid 8): identity discovery ONLY. The vault owns no IRQ
 * line, so no PLIC enable and no IRQ route are made for RNG; the kernel
 * records the transport index solely so vm_wire_device_leaves can map tid
 * 8's single-page R1.2 leaf. */
uint32_t rng_virtio_irq = VIRTIO_IRQ_NOT_FOUND;
/* S4c input IRQs: Task 3 discovery fills these (first dev-18 = mouse, second
 * = kbd); the Task 3 handler + PLIC setup are the real consumers. */
uint32_t kbd_virtio_irq = VIRTIO_IRQ_NOT_FOUND;
uint32_t mouse_virtio_irq = VIRTIO_IRQ_NOT_FOUND;

/* D4: a rejected route silently leaves a device unserviced. All callers
 * below bind pairs the mechanism accepts, so a failure means the table is
 * full or discovery produced a bad source; report it instead of dropping
 * the error on the floor. */
static void irq_bind_or_report(uint32_t irq, uint8_t kind, uint64_t bits)
{
    if (irq_bind_service(irq, kind, bits) != 0)
    {
        kputs("IRQ: bind failed irq=");
        kputdec((unsigned long)irq);
        kputs("\n");
    }
}

/* R1.2 MMIO leaves: one page per owner, filled by vm_wire_device_leaves()
 * after discovery. Slot 0 holds the owner's discovered transport page
 * (VIRTIO0_BASE + idx*0x1000); every other slot stays invalid. A device
 * that was not discovered gets a kernel read-only zero page at slot 0
 * instead, so the driver's identity probe reads zeros and parks without
 * faulting. These tables are DEFINED here; the l1 wiring is in
 * vm.c/dev_wire.c. */
uint64_t l0_netmmio[512] __attribute__((aligned(4096)));
uint64_t l0_blkmmio[512] __attribute__((aligned(4096)));
uint64_t l0_rngmmio[512] __attribute__((aligned(4096)));
uint64_t l0_kbdmmio[512] __attribute__((aligned(4096)));
uint64_t l0_mousemmio[512] __attribute__((aligned(4096)));
uint64_t l0_uartmmio[512] __attribute__((aligned(4096))); /* UART0 serial input */
/* Goldfish RTC (wall clock), READ-ONLY into the display server: the tray
 * reads TIME_LOW/HIGH, and a store faults instead of reprogramming an alarm. */
uint64_t l0_rtcmmio[512] __attribute__((aligned(4096)));
uint64_t l0_guifb[512] __attribute__((aligned(4096)));
/* S4g: the back frame's window. Page granular (not megapage): the second
 * frame starts at VRAM + 1,920,000, which is page- but not 2 MB-aligned. */
uint64_t l0_guifb2[512] __attribute__((aligned(4096)));
uint64_t l0_guiecam[512] __attribute__((aligned(4096)));

/* One transport register block: transports are consecutive pages at
 * VIRTIO0_BASE (magic/version/device-id in the first three words). */
static volatile uint32_t *virtio_transport(int idx)
{
    return (volatile uint32_t *)(v2_virtio_base_v + (unsigned long)idx * DEV_LEAF_STRIDE);
}

/* IRQ of the first modern (version-2) transport whose device id matches,
 * skipping the first `skip` matches (virtio-input uses dev id 18 for BOTH
 * keyboard and mouse). QEMU attaches backends last-first, so scanning for
 * the identity is the policy, not assuming an index. Returns the IRQ (1+ti)
 * or VIRTIO_IRQ_NOT_FOUND, so a miss leaves the handler matching nothing. */
static uint32_t virtio_find(uint32_t dev_id, int skip)
{
    for (int ti = 0; ti < VIRTIO_NTRANSPORTS; ti++)
    { /* bound: 8 */
        volatile uint32_t *tr = virtio_transport(ti);
        if (!virtio_ident_match(tr[0], tr[1], tr[2], dev_id))
            continue;
        if (skip > 0)
        {
            skip--;
            continue;
        }
        return (uint32_t)(1 + ti);
    }
    return VIRTIO_IRQ_NOT_FOUND;
}

/* device_init: virtio transport discovery + IRQ routing.
 * Runs after MMU-on in kboot(); fail-closed on every discovery miss. */
void device_init(void)
{
/* Phase-2 NIC discovery: transports live at VIRTIO0_BASE+i*0x1000
 * (S-only UART megapage, pre-MMU-mapped). QEMU attaches backends
 * last-first, so scan for the modern net device instead of assuming
 * transport 0. A found IRQ gets priority 1 + its enable bit with
 * threshold 0 (any priority-1 IRQ fires); none found leaves
 * net_virtio_irq at 0xFFFFFFFF (handler matches nothing, fail closed). */
net_virtio_irq = virtio_find((uint32_t)VIRTIO_DEV_NET, 0);
if (net_virtio_irq != VIRTIO_IRQ_NOT_FOUND)
{
    irq_plic_enable(net_virtio_irq);
    irq_bind_or_report(net_virtio_irq, IRQ_KIND_NET, NET_IRQ_BIT);
}
/* FDE block discovery via HAL (blk_hal.h): scan VIRTIO0 transports for
 * a modern virtio-blk device (identity-read only: magic/version/dev-id).
 * The HAL fills blk_transport with the IRQ; blk_hal_bind_irq enables the
 * PLIC line and registers the route to T_CRYPTBLK (tid 9) with BLK_IRQ_BIT.
 * On no device: blk_virtio_irq stays VIRTIO_IRQ_NOT_FOUND → handler matches
 * nothing, the ELF parks fail-closed at probe (never spins).
 *
 * Microkernel HAL contract: the kernel reads only identity registers here.
 * Queue setup, feature negotiation, DMA, and sector I/O are ALL in the
 * userspace cryptblk compartment (tid 9 via BLK_HAL_MMIO_UVA leaf). */
{
    blk_hal_transport_t blk_transport;
    if (blk_hal_discover(&blk_transport))
    {
        blk_virtio_irq = blk_transport.irq;
        if (blk_hal_bind_irq(blk_virtio_irq))
        {
            kputs("BLK-HAL: virtio-blk found, IRQ bound to T_CRYPTBLK\n");
        }
        else
        {
            kputs("BLK-HAL: IRQ bind failed; block driver will park\n");
        }
    }
    else
    {
        kputs("BLK-HAL: no virtio-blk transport found (diskless boot)\n");
    }
}
/* virtio-rng (vault, tid 8): identity discovery only (magic/version/id).
 * No PLIC enable and no IRQ route - the vault owns no IRQ line and polls
 * its own used ring, so RNG_IRQ_BIT_RESERVED stays reserved. The recorded
 * index is consumed solely by vm_wire_device_leaves() for tid 8's leaf. */
rng_virtio_irq = virtio_find((uint32_t)VIRTIO_DEV_RNG, 0);
/* S4c VirtIO input discovery: mouse (first dev-18) and keyboard
 * (second dev-18). VirtIO-input spec uses device ID 18 for all input
 * devices; the subtype (config.subsel) distinguishes keyboard=1 vs
 * mouse=2 vs tablet=3. QEMU virtio-keyboard-device and
 * virtio-mouse-device both present as dev-18. Simplified discovery:
 * QEMU attaches backends last-first, so in scan order the LAST-listed
 * input device comes first: with `-device ...keyboard... -device
 * ...mouse...` the mouse is the first dev-18 and the keyboard the
 * second (Task 4 measured: keypresses claim 1+ti of the SECOND
 * dev-18; a config.subsel read would remove the order assumption).
 * IRQ = 1+ti as usual; none found leaves kbd/mouse_virtio_irq at
 * 0xFFFFFFFF (handler matches nothing, fail-closed: no input but
 * boot proceeds). */
{
    /* First dev-18 in scan order is the mouse, the second the keyboard. */
    mouse_virtio_irq = virtio_find((uint32_t)VIRTIO_DEV_INPUT, 0);
    kbd_virtio_irq = virtio_find((uint32_t)VIRTIO_DEV_INPUT, 1);
}
if (kbd_virtio_irq != VIRTIO_IRQ_NOT_FOUND)
{
    irq_plic_enable(kbd_virtio_irq);
    irq_bind_or_report(kbd_virtio_irq, IRQ_KIND_INPUT, KBD_IRQ_BIT);
    kputs("INPUT: kbd found\n");
}
if (mouse_virtio_irq != VIRTIO_IRQ_NOT_FOUND)
{
    irq_plic_enable(mouse_virtio_irq);
    irq_bind_or_report(mouse_virtio_irq, IRQ_KIND_INPUT, MOUSE_IRQ_BIT);
    kputs("INPUT: mouse found\n");
}
/* Serial console input (UART0): on the x86 appliance the payload's stdio is
 * the host console/VT, and QEMU forwards those bytes to the guest's 16550.
 * Binding UART0 to the GUI thread with its own badge means a machine with no
 * GPU, no SDL and no VNC client still has a keyboard: the driver turns RX
 * bytes into the same MSG_GUI_KEY_EVENT stream virtio-input produces. The
 * kernel owns only the PLIC line and the leaf; IER/LSR/RBR stay in userspace.
 * QEMU with no serial backend simply never raises IRQ 10. */
irq_plic_enable(UART0_IRQ);
irq_bind_or_report(UART0_IRQ, IRQ_KIND_INPUT, SERIAL_IRQ_BIT);
kputs("INPUT: serial console bound\n");
/* Known-but-unowned virtio devices: record a STUB route so a stray
 * IRQ completes without waking anyone. Do not PLIC-enable and do not
 * map a U-leaf — no owner tid until V2_CAP_THREADS grows. */
{
    int ti;
    for (ti = 0; ti < VIRTIO_NTRANSPORTS; ti++)
    { /* bound: 8 */
        volatile uint32_t *tr = virtio_transport(ti);
        uint32_t irq = virtio_ident_irq((unsigned)ti);
        uint32_t id;
        if (!virtio_ident_present(tr[0], tr[1]))
            continue;
        id = tr[2];
        if (!v2_virtio_dev_known(id) || v2_virtio_owner_tid(id) >= 0)
            continue;
        irq_bind_or_report(irq, IRQ_KIND_STUB, 0);
    }
}
}

/* Bounded identity compare for dev_transport_index: names are internal
 * fixed literals ("net","blk","rng","kbd","mouse"), never user input. */
static int dev_name_eq(const char *a, const char *b)
{
    int i;
    for (i = 0; a[i] != '\0' && b[i] != '\0'; i++) /* bound: literal length */
        if (a[i] != b[i])
            return 0;
    return a[i] == b[i];
}

/* dev_transport_index: the discovered transport index (0..VIRTIO_NTRANSPORTS-1)
 * for a device name, or -1 when it was not found. Reads only the IRQ word
 * recorded by device_init; it probes no MMIO and implies no IRQ route. */
int dev_transport_index(const char *name)
{
    uint32_t irq;
    if (!name)
        return -1;
    if (dev_name_eq(name, "net"))
        irq = net_virtio_irq;
    else if (dev_name_eq(name, "blk"))
        irq = blk_virtio_irq;
    else if (dev_name_eq(name, "rng"))
        irq = rng_virtio_irq;
    else if (dev_name_eq(name, "kbd"))
        irq = kbd_virtio_irq;
    else if (dev_name_eq(name, "mouse"))
        irq = mouse_virtio_irq;
    else
        return -1;
    if (irq == VIRTIO_IRQ_NOT_FOUND)
        return -1;
    return (int)(irq - 1u);
}
