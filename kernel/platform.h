/* kernel/platform.h - QEMU `virt` platform constants (MMIO bases, PLIC,
 * virtio-mmio, bochs-display window). Constants only: no code, no state.
 *
 * Nothing in here is policy. The kernel maps these ranges into specific
 * threads' address spaces (kboot.c dev_leaves[]) and routes their IRQs
 * (irq.c); every driver that *uses* them lives in userspace. */
#ifndef V2_PLATFORM_H
#define V2_PLATFORM_H

/* ---- virtio-mmio: 8 transports at 0x10001000 + i*0x1000, IRQ 1+i ---- */
#define VIRTIO0_BASE 0x10001000UL
#define VIRTIO_NTRANSPORTS 8
#define VIRTIO_MAGIC 0x74726976u /* "virt" */
#define VIRTIO_VERSION_MODERN 2u
#define VIRTIO_DEV_NET 1u
#define VIRTIO_DEV_BLK 2u
#define VIRTIO_DEV_CONSOLE 3u
#define VIRTIO_DEV_RNG 4u
#define VIRTIO_DEV_INPUT 18u
#define VIRTIO_IRQ_NOT_FOUND 0xFFFFFFFFu

/* ---- PLIC, hart 0. Measured on the pinned QEMU: only the S-context set
 * delivers to S-mode; the M-context set is programmed identically as
 * defense in depth (firmware that delegates differently).
 *
 * Upstream refs: SiFive FU540-C000 PLIC (priority/enable array/threshold/
 * claim-complete) as wired on QEMU `virt`; enable registers are an array
 * of 32-bit words (word = irq/32, bit = irq%32); source 0 is reserved.
 * S-mode MMIO aliases (ENABLE_S/THRESH_S/CLAIM_S) are reachable from
 * S-mode on QEMU virt (plain MMIO, not a privileged CSR). ---- */
#define PLIC_BASE 0x0c000000UL
#define PLIC_ENABLE_M 0x0c002000UL
#define PLIC_ENABLE_S 0x0c002080UL
#define PLIC_THRESH_M 0x0c200000UL
#define PLIC_THRESH_S 0x0c201000UL
#define PLIC_CLAIM_M 0x0c200004UL
#define PLIC_CLAIM_S 0x0c201004UL
/* PLIC source-ID bound (matches userspace/drivers/plic.c PLIC_MAX_IRQ):
 * valid sources are 1..PLIC_MAX_IRQ-1; 0 is reserved/spurious. */
#define PLIC_MAX_IRQ 64u

/* ---- RISC-V S-mode interrupt-enable bits (RISC-V Privileged Spec Ch.4,
 * sie/sip: SSIE=bit1, STIE=bit5, SEIE=bit9). Single home for the fence
 * masks used by sched/syscall/irq critical sections. ---- */
#define SIE_MASK_SSIE (1UL << 1)
#define SIE_MASK_STIE (1UL << 5)
#define SIE_MASK_SEIE (1UL << 9)
#define SIE_MASK_STIE_SEIE ((1UL << 5) | (1UL << 9))

/* ---- 16550 UART0 (serial console) ----
 * QEMU `virt` maps UART0 at 0x10000000 with PLIC source 10. The kernel maps
 * the page into the GUI thread's serial-input window (dev_leaves.h) and binds
 * the IRQ to it; the GUI driver opens the RX interrupt and turns bytes into
 * the same key events virtio-input produces, so a serial terminal (and the
 * appliance's local VT console) is a keyboard for MoonlightOS. */
#define UART0_IRQ 10u
#define UART0_RBR 0u /* receive buffer (read) */
#define UART0_IER 1u /* interrupt enable (write): bit0 = RX data available */
#define UART0_IIR 2u /* interrupt identity (read) */
#define UART0_LSR 5u /* line status: bit0 = data ready */
#define UART0_LSR_DR 0x01u
#define UART0_IER_RX 0x01u

/* ---- Notify bits the IRQ router raises on the owning driver thread ---- */
#define NET_IRQ_BIT 0x1UL    /* tid 6 */
#define BLK_IRQ_BIT 0x2UL    /* tid 9 */
#define KBD_IRQ_BIT 0x4UL    /* tid 10 */
#define MOUSE_IRQ_BIT 0x8UL  /* tid 10 */
#define SERIAL_IRQ_BIT 0x100UL /* tid 10 (UART0 RX) */
/* Reserved badges: recorded on IRQ_KIND_STUB routes only. The handler
 * must not wake a thread on these until a live owner tid exists. */
#define RNG_IRQ_BIT_RESERVED 0x10UL
#define USB_IRQ_BIT_RESERVED 0x20UL
#define GPU_IRQ_BIT_RESERVED 0x40UL
#define SOUND_IRQ_BIT_RESERVED 0x80UL

/* ---- bochs-display (GUI) ----
 * Fixed hardware windows mapped only into the display server's tables. The
 * kernel does no PCI enumeration and no VBE programming: the server owns the
 * one config page, assigns BAR0/BAR2, enables MEM + bus master and programs
 * 800x600x32 (D5). These constants say only where the kernel put the pages. */
#define GUI_WIDTH 800
#define GUI_HEIGHT 600
#define GUI_BPP 32 /* XRGB */
#define GUI_STRIDE (GUI_WIDTH * (GUI_BPP / 8))
#define GUI_FB_SIZE (GUI_HEIGHT * GUI_STRIDE)
#define GUI_LFB_PHYS 0x40000000UL  /* BAR0 value the display server assigns */
#define GUI_VBE_PHYS 0x44000000UL  /* BAR2 value the display server assigns */
#define GUI_ECAM_PHYS 0x30000000UL /* virt-machine ECAM base (fixed) */
/* PCIe ECAM: bus<<20 | devfn<<12 (PCIe spec 7.2.2). QEMU virt places
 * bochs-display at bus 0, device 1, function 0; its config page starts at
 * 0x8000. */
#define GUI_ECAM_DEVFN_OFFSET 0x8000UL
#define GUI_LFB_PAGES 469 /* exact 800x600x32 frame: 1,920,000 B / 4 KiB */
#define GUI_ECAM_PAGES 2  /* [0] display config page, [1] VBE register page */
#define GUI_LFB_UVA 0x80C00000UL  /* l1_t[10][6] */
#define GUI_ECAM_UVA 0x80E00000UL /* l1_t[10][7], entry 0 */
#define GUI_VBE_UVA 0x80E01000UL  /* l1_t[10][7], entry 1 */

_Static_assert(GUI_LFB_PAGES == (GUI_FB_SIZE + 4095UL) / 4096UL, "LFB leaf must cover the frame exactly");

#endif /* V2_PLATFORM_H */
