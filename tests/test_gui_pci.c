/* tests/test_gui_pci.c - cross-boundary pin for the display window contract.
 *
 * The kernel (kernel/platform.h) maps fixed physical windows into the display
 * server; the server (userspace/gui/pci.h) assigns BARs and programs the VBE
 * mode against those same values. This host test includes both headers and
 * pins the two halves together, so a kernel-side window change cannot drift
 * from the userspace BAR policy (or vice versa) without failing the gate.
 *
 * Run: gcc -Wall -Wextra -Werror -o /tmp/test_gui_pci tests/test_gui_pci.c
 *          && /tmp/test_gui_pci
 */
#include <stdio.h>

#include "../kernel/platform.h"
#include "../userspace/gui/pci.h"

#define CHECK(c)                                                               \
    do                                                                         \
    {                                                                          \
        if (!(c))                                                              \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                \
            return 1;                                                          \
        }                                                                      \
    } while (0)

int main(void)
{
    /* The physical bases the kernel maps are exactly the BAR values the
     * server assigns; the display function's page offset is the ECAM
     * formula's result for the QEMU virt slot. */
    CHECK(PCI_ECAM_PHYS == GUI_ECAM_PHYS);
    CHECK(PCI_LFB_PHYS == GUI_LFB_PHYS);
    CHECK(PCI_VBE_PHYS == GUI_VBE_PHYS);
    CHECK(PCI_BOCHS_CFG_OFF == GUI_ECAM_DEVFN_OFFSET);
    CHECK(pci_cfg_off(PCI_BOCHS_BUS, PCI_BOCHS_DEV, PCI_BOCHS_FN) == GUI_ECAM_DEVFN_OFFSET);
    CHECK((GUI_ECAM_DEVFN_OFFSET & ~0xFFFUL) == GUI_ECAM_DEVFN_OFFSET);

    /* Leaf geometry: the LFB leaf is the exact 800x600x32 frame, and the
     * ECAM leaf holds exactly the config page plus the VBE register page at
     * the next UVA slot. */
    CHECK(GUI_LFB_PAGES == 469);
    CHECK(GUI_LFB_PAGES == (GUI_FB_SIZE + 4095UL) / 4096UL);
    CHECK(GUI_LFB_PAGES * 4096UL >= GUI_FB_SIZE);
    CHECK(GUI_LFB_PAGES * 4096UL <= 0x200000UL);
    CHECK(GUI_ECAM_PAGES == 2);
    CHECK(GUI_VBE_UVA == GUI_ECAM_UVA + 0x1000UL);
    CHECK(PCI_VBE_BAR_OFFSET + 0x16UL <= 0x1000UL); /* VBE file fits its page */

    /* The assigned bases pass the server's own BAR gate at the sizes QEMU
     * reports (16M vgamem; the VBE BAR is one page). */
    CHECK(pci_bar_ok((uint32_t)PCI_LFB_PHYS, 0x1000000u));
    CHECK(pci_bar_ok((uint32_t)PCI_VBE_PHYS, 0x1000u));

    printf("PASS: test_gui_pci\n");
    return 0;
}
