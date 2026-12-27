/*
 * gui_hw_display.h - PCI Bochs display bind and VBE mode programming.
 *
 * Verbatim split from gui_hw_desktop.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_DISPLAY_H
#define GUI_HW_DISPLAY_H

/* ---- PCI Bochs display bind (D5) -------------------------------------- *
 * The kernel only maps three fixed U-mode windows: this function's one
 * config page (GUI_ECAM_UVA), the VBE register page (GUI_VBE_UVA) and the
 * LFB window (GUI_LFB_UVA). All PCI policy lives here: verify the bochs ID,
 * size and validate BAR0 (LFB) and BAR2 (VBE), assign the physical bases the
 * kernel mapped, enable MEM + bus master, then program 800x600x32 and read
 * the registers back. Any failure prints one negative marker and returns 0;
 * gui_main parks, so no desktop marker can claim a display that is not
 * actually programmed. */
static int gui_bind_fail(void)
{
    u_puts("GUI: display bind failed\n");
    return 0;
}

/* The VBE register file, published so present() can flip frames. Set by
 * gui_bind_display before the first paint; NULL would fault, so binding is a
 * precondition of painting. */
static volatile uint16_t *vbe_regs;
/* The frame the NEXT present composes into (0 = front VRAM leaf, 1 = the
 * back megapage). After a flip it names the buffer that is off screen. */
static uint32_t frame_back;

static volatile uint32_t *frame_ptr(uint32_t which)
{
    return (volatile uint32_t *)(which ? GUI_LFB2_FRAME_UVA : GUI_LFB_UVA);
}

static int gui_bind_display(void)
{
    volatile uint32_t *cfg = (volatile uint32_t *)GUI_ECAM_UVA;
    volatile uint16_t *vbe = (volatile uint16_t *)(GUI_VBE_UVA + PCI_VBE_BAR_OFFSET);
    uint32_t id, bar, mask, size, cmd;

    /* Bus 0, device 1, function 0: QEMU virt puts the host bridge in slot 0
     * and bochs-display in slot 1. The kernel mapped exactly this page. */
    id = cfg[0]; /* offset 0x00: vendor | (device << 16) */
    if (id == 0xFFFFFFFFu || (id & 0xFFFFu) != BOCHS_VEN || (id >> 16) != BOCHS_DEV)
        return gui_bind_fail();
    u_puts("GUI: Bochs VGA found (bus=0 dev=1 fn=0)\n");

    /* BAR0 (LFB): a 32-bit memory BAR, prefetchable or not, sized by the
     * standard all-ones probe. Reject I/O BARS, 64-bit BARs and a nonzero
     * high word: this server assigns a 32-bit address and the kernel's LFB
     * leaf names that exact base. */
    bar = cfg[4]; /* offset 0x10 */
    if ((bar & 0x1u) != 0u || ((bar >> 1) & 0x3u) == 0x2u || cfg[5] != 0u)
        return gui_bind_fail();
    cfg[4] = 0xFFFFFFFFu;
    mask = cfg[4];
    cfg[4] = bar; /* restore before deciding */
    size = pci_bar_size(mask);
    /* The sized mask is a bring-up detail, not a log line: pci_bar_ok below
     * is the check that matters, and a rejection already prints one marker. */
    u_log_dbg("GUI: bar0 sized\n");
    if (size < (uint32_t)PCI_FB_MIN || !pci_bar_ok((uint32_t)PCI_LFB_PHYS, size))
        return gui_bind_fail();

    /* BAR2 (Bochs VBE register file): must be a 32-bit MMIO BAR of at least
     * one page; the kernel mapped exactly one page at GUI_VBE_PHYS. */
    bar = cfg[6]; /* offset 0x18 */
    if ((bar & 0x1u) != 0u || ((bar >> 1) & 0x3u) == 0x2u)
        return gui_bind_fail();
    cfg[6] = 0xFFFFFFFFu;
    mask = cfg[6];
    cfg[6] = bar;
    size = pci_bar_size(mask);
    u_log_dbg("GUI: bar2 sized\n");
    if (size < 0x1000u || !pci_bar_ok((uint32_t)PCI_VBE_PHYS, size))
        return gui_bind_fail();

    cfg[4] = (uint32_t)PCI_LFB_PHYS;
    cfg[6] = (uint32_t)PCI_VBE_PHYS;
    cmd = cfg[1]; /* offset 0x04: command register */
    cfg[1] = cmd | 0x6u; /* MEM space + bus master */
    __asm__ volatile("fence iorw,iorw" ::: "memory");

    /* Program the one mode the compositor paints. VBE registers are 16-bit
     * words at BAR2 + 0x500; disable before changing the mode, then read the
     * whole set back so a device that ignored a write fails here. */
    vbe[PCI_VBE_IDX_ENABLE] = 0; /* disable before reprogramming */
    vbe[PCI_VBE_IDX_XRES] = 800;
    vbe[PCI_VBE_IDX_YRES] = 600;
    vbe[PCI_VBE_IDX_BPP] = 32;
    /* Double buffer: an 800x1200 virtual screen whose two 600-row halves are
     * the compositor's frames. Starting at offset 0 shows the front frame. */
    vbe[PCI_VBE_IDX_VIRT_WIDTH] = 800;
    vbe[PCI_VBE_IDX_VIRT_HEIGHT] = (uint16_t)PCI_VBE_VIRT_H;
    vbe[PCI_VBE_IDX_X_OFFSET] = 0;
    vbe[PCI_VBE_IDX_Y_OFFSET] = 0;
    vbe[PCI_VBE_IDX_ENABLE] = (uint16_t)PCI_VBE_ENABLE_LFB;
    __asm__ volatile("fence iorw,iorw" ::: "memory");
    if (!pci_vbe_mode_ok(vbe[PCI_VBE_IDX_ID], vbe[PCI_VBE_IDX_XRES], vbe[PCI_VBE_IDX_YRES],
                         vbe[PCI_VBE_IDX_BPP], vbe[PCI_VBE_IDX_ENABLE]))
        return gui_bind_fail();
    if (!pci_vbe_pan_ok(vbe[PCI_VBE_IDX_VIRT_WIDTH], vbe[PCI_VBE_IDX_VIRT_HEIGHT],
                        vbe[PCI_VBE_IDX_X_OFFSET], vbe[PCI_VBE_IDX_Y_OFFSET]))
        return gui_bind_fail();
    vbe_regs = vbe;

    u_puts("GUI: bochs 800x600x32\n");
    u_log_dbg("GUI: double buffered\n");
    return 1;
}

#endif /* GUI_HW_DISPLAY_H */
