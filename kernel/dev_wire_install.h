/*
 * dev_wire_install.h - one-owner leaf installation and transport index mapping.
 *
 * Verbatim split from dev_wire.c; included only by dev_wire.c in the kernel single-TU build. Not standalone: shares leaf PA table and zero page.
 */
#ifndef DEV_WIRE_INSTALL_H
#define DEV_WIRE_INSTALL_H

/* Install one owner leaf from the header's slot policy (dev_leaf_fill): the
 * discovered transport page at slot 0, or - when no transport was discovered -
 * the kernel's read-only zero page at slot 0, so the owner's single identity
 * probe reads zeros and parks without faulting. dev_leaf_fill zeroes every
 * other slot, so slot 0 is the ONLY valid entry: the policy is shared with
 * tests/test_dev_leaves.c (never a TU-local copy). An owner whose driver no
 * longer programs its own queue (dev_leaf_readonly_owner, R1.4) gets the
 * transport page READ-ONLY instead, so any store faults to the kernel. */
static unsigned long dev_leaf_install(uint64_t *leaf, unsigned idx, int tid, unsigned vpn1)
{
    unsigned long pa = dev_leaf_fill(leaf, idx); /* 0 = no device discovered */
    if (pa == 0)
        leaf[0] = pte_leaf((uint64_t)(uintptr_t)dev_absent_zero_page, PTE_R | PTE_U | PTE_A);
    else if (dev_leaf_readonly_owner(tid))
        leaf[0] = pte_leaf((uint64_t)pa, PTE_R | PTE_U | PTE_A); /* R1.4: stores fault */
    else
        leaf[0] = pte_leaf((uint64_t)pa, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    /* R1.4: record the live transport page the kernel wired here, so the
     * read-only-leaf kick and the submit path resolve (owner, vpn1) -> PA. */
    if (pa != 0 && leaf_pa_n < V2_DEV_LEAF_PA_MAX)
    {
        v2_dev_leaf_pa[leaf_pa_n].owner = (uint8_t)tid;
        v2_dev_leaf_pa[leaf_pa_n].vpn1 = (uint8_t)vpn1;
        v2_dev_leaf_pa[leaf_pa_n].pa = pa;
        leaf_pa_n++;
    }
    return pa;
}

static unsigned dev_transport_idx(const char *name)
{
    int i = dev_transport_index(name);
    return (i < 0) ? (unsigned)DEV_LEAF_ABSENT : (unsigned)i;
}

#endif /* DEV_WIRE_INSTALL_H */
