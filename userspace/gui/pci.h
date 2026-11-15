/* userspace/gui/pci.h - PCIe ECAM offset, BAR sizing/validation, and the
 * Bochs VBE register contract for the virt-machine display device.
 * Portable C99, freestanding-safe: stdint.h only, static inline, no malloc,
 * no host calls. All arithmetic wrap-safe (bounds checked BEFORE math).
 * Fail closed: invalid inputs yield a sentinel (pci_cfg_off), 0
 * (pci_bar_size / pci_bar_ok), or 0 (pci_vbe_mode_ok). */

#ifndef GUI_PCI_H
#define GUI_PCI_H

#include <stdint.h>

/* The kernel maps exactly one function's config page into the display
 * server; these are the physical bases the kernel's leaves name. They are
 * also the BAR values this server assigns, so leaf and BAR agree by
 * construction (a host KAT pins them against kernel/platform.h). */
#define PCI_ECAM_PHYS 0x30000000UL
#define PCI_LFB_PHYS 0x40000000UL
#define PCI_VBE_PHYS 0x44000000UL

#define PCI_BUS0_ONLY 1
#define PCI_NDEV 32u
#define PCI_NFN 8u
#define PCI_BUS_STRIDE 0x100000u /* PCIe ECAM: one 1MB region per bus */
#define PCI_FN_STRIDE 0x1000u    /* PCIe ECAM: one 4KB config page per function */

/* QEMU virt places bochs-display at bus 0, device 1, function 0 (the host
 * bridge is device 0). The kernel maps that function's one config page;
 * PCI_BOCHS_CFG_OFF is its byte offset inside the bus-0 ECAM region
 * (bus<<20 | devfn<<12 = 1<<15). */
#define PCI_BOCHS_BUS 0u
#define PCI_BOCHS_DEV 1u
#define PCI_BOCHS_FN 0u
#define PCI_BOCHS_CFG_OFF 0x8000u

/* Bochs-display VGA IDs, fetched verbatim from QEMU source (never from
 * memory): include/hw/pci/pci.h defines PCI_VENDOR_ID_QEMU 0x1234 and
 * PCI_DEVICE_ID_QEMU_VGA 0x1111, and hw/display/bochs-display.c binds the
 * bochs-display device to exactly that vendor/device pair. */
#define BOCHS_VEN 0x1234
#define BOCHS_DEV 0x1111

/* BAR2 + 0x500 is the bochs VBE register file (QEMU
 * include/hw/display/bochs-vbe.h PCI_VGA_BOCHS_OFFSET). Registers are
 * little-endian 16-bit words indexed by offset/2; ID 0xB0C5 is
 * VBE_DISPI_ID5 and 0x41 is ENABLED | LFB_ENABLED. */
#define PCI_VBE_BAR_OFFSET 0x500u
#define PCI_VBE_ID 0xB0C5u
#define PCI_VBE_ENABLE_LFB 0x41u

/* VBE register indices (QEMU include/hw/display/bochs-vbe.h): 16-bit words
 * at BAR2 + 0x500, indexed by offset/2. The virtual-screen registers are the
 * double-buffer contract: the LFB holds TWO 800x600 frames stacked as one
 * 800x1200 virtual screen, and VBE_DISPI_INDEX_Y_OFFSET selects which 600-row
 * half is scanned out. A flip is therefore one 16-bit MMIO write instead of a
 * 1.9 MB copy, and the half being painted is never on screen. */
#define PCI_VBE_IDX_ID 0u
#define PCI_VBE_IDX_XRES 1u
#define PCI_VBE_IDX_YRES 2u
#define PCI_VBE_IDX_BPP 3u
#define PCI_VBE_IDX_ENABLE 4u
#define PCI_VBE_IDX_VIRT_WIDTH 6u
#define PCI_VBE_IDX_VIRT_HEIGHT 7u
#define PCI_VBE_IDX_X_OFFSET 8u
#define PCI_VBE_IDX_Y_OFFSET 9u

/* The virtual screen is two frames tall (the compositor's back buffer). */
#define PCI_VBE_VIRT_H (600u * 2u)

/* Largest LFB window this server accepts (64M); smaller BARs rejected. */
#define PCI_LFB_MAX 0x4000000u
/* Smallest usable LFB: the compositor's exact 800x600x32 frame. */
#define PCI_FB_MIN (800u * 600u * 4u)

/* pci_cfg_off: byte offset of a function's config space inside the PCIe
 * ECAM region. PCIe spec 7.2.2: bus<<20 | devfn<<12 | reg, where
 * devfn = dev<<3 | fn. Fail closed: dev >= 32, fn >= 8, or bus >= 256
 * returns 0xFFFFFFFFu. With those bounds the OR cannot overflow. */
static inline uint32_t pci_cfg_off(uint32_t bus, uint32_t dev, uint32_t fn) {
    if (dev >= PCI_NDEV || fn >= PCI_NFN || bus >= 256u) {
        return 0xFFFFFFFFu;
    }
    return (bus << 20) | (((dev << 3) | fn) << 12);
}

/* pci_bar_size: decode a parsed BAR size mask (the value read back after
 * writing all-ones) into a byte size. Returns 0 unless the mask describes a
 * 32-bit memory BAR whose size is a nonzero power of two.
 *
 * Bits [3:0] hold the BAR type and are NOT part of the size probe: a
 * prefetchable 32-bit memory BAR reads back bit 3 set (0xff000008 for
 * bochs-display's 16MB LFB), so the low nibble is cleared before
 * complementing. Bits [2:1] = 10b marks a 64-bit BAR, whose size needs the
 * next BAR too; this server only assigns 32-bit windows, so that form is
 * rejected here. */
static inline uint32_t pci_bar_size(uint32_t mask) {
    uint32_t size;
    if ((mask & 0x1u) != 0u) {
        return 0; /* bit 0 = I/O BAR, not an MMIO window */
    }
    if (((mask >> 1) & 0x3u) == 0x2u) {
        return 0; /* 64-bit BAR: size spans two config words */
    }
    size = (~(mask & ~0xFu)) + 1u;
    if (size == 0u || (size & (size - 1u)) != 0u) {
        return 0;
    }
    return size;
}

/* pci_bar_ok: base/size describe a usable 32-bit MMIO framebuffer window:
 * nonzero power-of-two size <= 64M, nonzero base aligned to size, no wrap. */
static inline int pci_bar_ok(uint32_t base, uint32_t size) {
    if (size == 0u) {
        return 0;
    }
    if (size > (uint32_t)PCI_LFB_MAX) {
        return 0;
    }
    if ((size & (size - 1u)) != 0u) {
        return 0; /* PCI BAR sizes are powers of two */
    }
    if (base == 0u) {
        return 0; /* BAR at address 0 = unprogrammed device */
    }
    if ((base & (size - 1u)) != 0u) {
        return 0; /* base must be aligned to its size */
    }
    if (base + size < base) {
        return 0; /* address wrap-around */
    }
    return 1;
}

/* pci_vbe_mode_ok: read back the VBE registers after programming the mode.
 * The ID must be Bochs VBE 5 and the mode must be exactly the compositor's
 * 800x600x32 with the linear framebuffer enabled; a display whose registers
 * did not take is not safe to paint into. */
static inline int pci_vbe_mode_ok(uint16_t id, uint16_t xres, uint16_t yres, uint16_t bpp, uint16_t enable) {
    return id == PCI_VBE_ID && xres == 800u && yres == 600u && bpp == 32u && enable == PCI_VBE_ENABLE_LFB;
}

/* pci_vbe_pan_ok: read back the virtual-screen registers. The device must have
 * taken an 800x1200 virtual screen with no x scroll and a y offset naming one
 * of the two frame halves; a device that ignored them would leave the back
 * buffer off-screen (its flips would never become visible). */
static inline int pci_vbe_pan_ok(uint16_t virt_w, uint16_t virt_h, uint16_t x_off, uint16_t y_off) {
    return virt_w == 800u && virt_h == (uint16_t)PCI_VBE_VIRT_H && x_off == 0u &&
           (y_off == 0u || y_off == 600u);
}

#endif /* GUI_PCI_H */
