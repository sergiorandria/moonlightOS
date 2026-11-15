/* tests/test_dev_leaves.c - MMIO leaf catalog + the R1.2 per-device mapping
 * policy (kernel/dev_leaves.h). Host-only: no MMIO, no page tables.
 *
 * R1.2 (docs/PRODUCTION_READINESS.md, finding K2): a live virtio owner maps
 * exactly ONE transport page - the device the kernel discovered at boot -
 * at slot 0 of its window; two owners with distinct discovered indices never
 * map the same page, and the equal-index mutant IS detected. The helpers
 * exercised here (dev_leaf_page_pa / dev_leaf_fill / dev_leaf_indices_distinct)
 * are the same ones vm_wire_device_leaves() consumes to build the leaves, so
 * this is the real policy, not a parallel copy.
 *
 * Run: gcc -Wall -Wextra -Werror -o /tmp/test_dev_leaves \
 *          tests/test_dev_leaves.c && /tmp/test_dev_leaves
 */
#include <stdio.h>
#include "../kernel/dev_leaves.h"
#include "../kernel/virtio_ident.h"

#define CHECK(c)                                                               \
    do                                                                         \
    {                                                                          \
        if (!(c))                                                              \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                \
            return 1;                                                          \
        }                                                                      \
    } while (0)

/* Resolved live-virtio owner for a window slot: each live virtio catalog row
 * covers exactly one page (never all 8 transports). */
static int test_live_virtio_one_page(void)
{
    int i, live = 0;
    for (i = 0; i < DEV_LEAVES_MAX; i++)
    { /* bound: DEV_LEAVES_MAX */
        const dev_leaf_desc_t *d = &v2_dev_leaves[i];
        if (d->owner == DEV_LEAF_UNOWNED || d->virtio_id == 0)
            continue; /* reserved row, or LFB/ECAM (not a virtio transport) */
        live++;
        CHECK(d->pages == 1); /* was 8 before R1.2: a driver could seize another's device */
    }
    /* net, blk, rng, kbd, mouse = the five live virtio windows. */
    CHECK(live == DEV_LEAF_WINDOWS_MAX);
    return 0;
}

/* Discovered index -> page mapping, and absent/out-of-range -> no device page. */
static int test_page_pa(void)
{
    CHECK(dev_leaf_page_pa(0) == VIRTIO0_BASE);
    CHECK(dev_leaf_page_pa(1) == VIRTIO0_BASE + 0x1000UL);
    CHECK(dev_leaf_page_pa(7) == VIRTIO0_BASE + 7UL * 0x1000UL);
    /* The LAST transport index is the boundary: VIRTIO_NTRANSPORTS is off the end. */
    CHECK(dev_leaf_page_pa(VIRTIO_NTRANSPORTS - 1) == VIRTIO0_BASE + (VIRTIO_NTRANSPORTS - 1) * 0x1000UL);
    CHECK(dev_leaf_page_pa(VIRTIO_NTRANSPORTS) == 0);
    CHECK(dev_leaf_page_pa(DEV_LEAF_ABSENT) == 0);
    return 0;
}

/* Distinct indices never alias; the aliasing mutant is caught. */
static int test_distinctness(void)
{
    unsigned ok[DEV_LEAF_WINDOWS_MAX] = {7, 6, 5, 4, 3};
    unsigned alias[DEV_LEAF_WINDOWS_MAX] = {7, 6, 5, 4, 5}; /* two owners, same index */
    unsigned absent_ok[DEV_LEAF_WINDOWS_MAX] = {DEV_LEAF_ABSENT, DEV_LEAF_ABSENT, 2, 3, 4};
    unsigned oob[DEV_LEAF_WINDOWS_MAX] = {0, 1, 2, 3, VIRTIO_NTRANSPORTS};
    unsigned one[1] = {0};
    int a, b;

    CHECK(dev_leaf_indices_distinct(ok, DEV_LEAF_WINDOWS_MAX));
    /* Every distinct pair maps a DIFFERENT physical page. */
    for (a = 0; a < DEV_LEAF_WINDOWS_MAX; a++)
        for (b = a + 1; b < DEV_LEAF_WINDOWS_MAX; b++)
            CHECK(dev_leaf_page_pa(ok[a]) != dev_leaf_page_pa(ok[b]));
    /* The mutant (two owners naming the same index) is detected, and those
     * two owners' pages are the same page: the isolation break is real. */
    CHECK(!dev_leaf_indices_distinct(alias, DEV_LEAF_WINDOWS_MAX));
    CHECK(dev_leaf_page_pa(alias[2]) == dev_leaf_page_pa(alias[4]));
    /* Absent owners take no page and never spuriously alias. */
    CHECK(dev_leaf_indices_distinct(absent_ok, DEV_LEAF_WINDOWS_MAX));
    /* An index that names no transport (VIRTIO_NTRANSPORTS) fails closed. */
    CHECK(!dev_leaf_indices_distinct(oob, DEV_LEAF_WINDOWS_MAX));
    /* Bad pointer / bad count fail closed. */
    CHECK(!dev_leaf_indices_distinct(0, 1));
    CHECK(!dev_leaf_indices_distinct(one, DEV_LEAF_WINDOWS_MAX + 1));
    return 0;
}

/* dev_leaf_fill (the shared slot policy): a live index writes EXACTLY slot 0
 * and leaves slots 1..511 invalid; the absent sentinel and an out-of-range
 * index write NO valid entry - the kernel then maps its read-only zero page
 * at slot 0 (never a device page it does not own). This is the code path that
 * builds every owner leaf, so a regression that maps more than slot 0 fails
 * here. */
static int test_fill_policy(void)
{
    uint64_t leaf[512];
    int k;
    /* Live index: slot 0 = the discovered transport page, nothing else. */
    CHECK(dev_leaf_fill(leaf, 7) == dev_leaf_page_pa(7));
    CHECK(leaf[0] == (uint64_t)dev_leaf_page_pa(7));
    for (k = 1; k < 512; k++) /* bound: one Sv39 l0 table */
        CHECK(leaf[k] == 0);
    /* Absent sentinel: NO valid entry at all (the kernel adds the zero page). */
    CHECK(dev_leaf_fill(leaf, DEV_LEAF_ABSENT) == 0);
    for (k = 0; k < 512; k++)
        CHECK(leaf[k] == 0);
    /* Out-of-range index: no valid entry either. */
    CHECK(dev_leaf_fill(leaf, VIRTIO_NTRANSPORTS) == 0);
    for (k = 0; k < 512; k++)
        CHECK(leaf[k] == 0);
    /* Non-virtio page policy (UART0): same one-slot contract. */
    CHECK(dev_leaf_fill_pa(leaf, UART_MMIO_PHYS) == UART_MMIO_PHYS);
    CHECK(leaf[0] == (uint64_t)UART_MMIO_PHYS);
    for (k = 1; k < 512; k++)
        CHECK(leaf[k] == 0);
    CHECK(dev_leaf_fill_pa(leaf, 0) == 0);
    for (k = 0; k < 512; k++)
        CHECK(leaf[k] == 0);
    return 0;
}

/* dev_leaf_owned_windows (R1.3): the exact set of l1 rows a tid owns, which
 * vm_clear_device_leaves() zeroes on teardown. One home for "which device
 * windows does tid own", so teardown clears real leaves and nothing else. */
static int test_owned_windows(void)
{
    unsigned char w[DEV_LEAVES_MAX];
    /* GUI (tid 10) owns its LFB/ECAM, the UART serial-input page, the kbd +
     * mouse transports, and the read-only RTC page the tray clock reads. */
    CHECK(dev_leaf_owned_windows(T_GUI, w, DEV_LEAVES_MAX) == 6);
    {
        int saw_uart = 0, saw_kbd = 0, saw_mouse = 0, saw_rtc = 0;
        int i;
        for (i = 0; i < 6; i++)
        {
            if (w[i] == 3)
                saw_uart = 1;
            if (w[i] == 9)
                saw_kbd = 1;
            if (w[i] == 10)
                saw_mouse = 1;
            if (w[i] == 15)
                saw_rtc = 1;
        }
        CHECK(saw_uart && saw_kbd && saw_mouse && saw_rtc);
    }
    /* NET owns exactly one window (its discovered transport). */
    CHECK(dev_leaf_owned_windows(T_NET, w, DEV_LEAVES_MAX) == 1);
    CHECK(w[0] == 5);
    /* A tid with no device window (mem_server, tid 2) owns none. */
    CHECK(dev_leaf_owned_windows(T_MEM, w, DEV_LEAVES_MAX) == 0);
    /* Fail closed: bad tid / NULL out / non-positive max own nothing. */
    CHECK(dev_leaf_owned_windows(-1, w, DEV_LEAVES_MAX) == 0);
    CHECK(dev_leaf_owned_windows(T_GUI + 1, w, DEV_LEAVES_MAX) == 0);
    CHECK(dev_leaf_owned_windows(T_GUI, 0, DEV_LEAVES_MAX) == 0);
    CHECK(dev_leaf_owned_windows(T_GUI, w, 0) == 0);
    /* Bounded output: never writes past max. */
    CHECK(dev_leaf_owned_windows(T_GUI, w, 2) == 2);
    return 0;
}

/* R1.4: the (owner, vpn1) -> transport-page table the read-only-leaf kick and
 * the DMA submit path share (dev_leaves.h). gui owns TWO live transports
 * (kbd vpn1 9, mouse vpn1 10), so a lookup keyed by the faulting vpn1 must
 * disambiguate them; an owner with zero or two live transports cannot be
 * resolved from a single submit and fails closed. */
static int test_transport_table(void)
{
    v2_dev_leaf_pa_t t[V2_DEV_LEAF_PA_MAX];
    unsigned long pa = 0;
    int i;
    for (i = 0; i < V2_DEV_LEAF_PA_MAX; i++)
    { /* bound: V2_DEV_LEAF_PA_MAX */
        t[i].owner = (uint8_t)DEV_LEAF_UNOWNED;
        t[i].vpn1 = 0;
        t[i].pa = 0;
    }
    /* gui: kbd (vpn1 9) + mouse (vpn1 10), both live. */
    t[0].owner = (uint8_t)T_GUI;
    t[0].vpn1 = 9;
    t[0].pa = 0x90000000UL;
    t[1].owner = (uint8_t)T_GUI;
    t[1].vpn1 = 10;
    t[1].pa = 0xA0000000UL;
    /* an owner whose device was not discovered records no live page (pa 0). */
    t[2].owner = (uint8_t)T_CRYPTBLK;
    t[2].vpn1 = 6;
    t[2].pa = 0;

    CHECK(dev_leaf_transport_lookup(t, T_GUI, 9, &pa) == 1 && pa == 0x90000000UL);
    CHECK(dev_leaf_transport_lookup(t, T_GUI, 10, &pa) == 1 && pa == 0xA0000000UL);
    CHECK(dev_leaf_transport_lookup(t, T_GUI, 6, &pa) == 0);      /* wrong vpn1 */
    CHECK(dev_leaf_transport_lookup(t, T_CRYPTBLK, 6, &pa) == 0); /* pa 0 = absent */
    CHECK(dev_leaf_transport_count_for(t, T_GUI) == 2);
    CHECK(dev_leaf_transport_count_for(t, T_CRYPTBLK) == 0);
    CHECK(dev_leaf_transport_count_for(t, T_NET) == 0);
    /* Two live transports: a single submit cannot name the queue, fail closed. */
    CHECK(dev_leaf_transport_for(t, T_GUI) == 0);
    /* Drop the mouse entry: exactly one live transport resolves. */
    t[1].pa = 0;
    CHECK(dev_leaf_transport_count_for(t, T_GUI) == 1);
    CHECK(dev_leaf_transport_for(t, T_GUI) == 0x90000000UL);
    CHECK(dev_leaf_transport_for(t, T_NET) == 0); /* none */
    /* Fail closed: NULL, bad owner, non-positive vpn1, NULL out. */
    CHECK(dev_leaf_transport_lookup(0, T_GUI, 9, &pa) == 0);
    CHECK(dev_leaf_transport_lookup(t, -1, 9, &pa) == 0);
    CHECK(dev_leaf_transport_lookup(t, T_GUI + 1, 9, &pa) == 0);
    CHECK(dev_leaf_transport_lookup(t, T_GUI, 0, &pa) == 0);
    CHECK(dev_leaf_transport_lookup(t, T_GUI, 9, 0) == 0);
    CHECK(dev_leaf_transport_count_for(0, T_GUI) == 0);
    CHECK(dev_leaf_transport_count_for(t, T_GUI + 1) == 0);
    CHECK(dev_leaf_transport_for(0, T_GUI) == 0);
    CHECK(dev_leaf_transport_for(t, T_GUI + 1) == 0);
    return 0;
}

/* D6: the two non-virtio display rows name the exact windows vm.c maps:
 * LFB = the 800x600x32 frame (469 pages), ECAM leaf = the display function's
 * config page + the VBE register page (2 pages). */
static int test_gui_windows(void)
{
    int i, lfb = 0, ecam = 0;
    for (i = 0; i < DEV_LEAVES_MAX; i++)
    { /* bound: DEV_LEAVES_MAX */
        const dev_leaf_desc_t *d = &v2_dev_leaves[i];
        if (d->owner != T_GUI || d->virtio_id != 0)
            continue;
        if (d->vpn1 == 6)
        {
            lfb++;
            CHECK(d->pages == GUI_LFB_PAGES);
        }
        if (d->vpn1 == 7)
        {
            ecam++;
            CHECK(d->pages == GUI_ECAM_PAGES);
        }
    }
    CHECK(lfb == 1 && ecam == 1);
    return 0;
}

static int test_catalog(void)
{
    int i;
    CHECK(v2_virtio_dev_known(VIRTIO_DEV_GPU));
    CHECK(v2_virtio_dev_known(VIRTIO_DEV_SOUND));
    CHECK(!v2_virtio_dev_live(VIRTIO_DEV_GPU));
    CHECK(v2_virtio_dev_live(VIRTIO_DEV_NET));
    CHECK(v2_virtio_owner_tid(VIRTIO_DEV_NET) == T_NET);
    CHECK(v2_virtio_owner_tid(VIRTIO_DEV_GPU) < 0);
    CHECK(virtio_ident_match(VIRTIO_MAGIC, VIRTIO_VERSION_MODERN, 1, VIRTIO_DEV_NET));
    CHECK(!virtio_ident_match(0, 2, 1, VIRTIO_DEV_NET));
    CHECK(virtio_ident_irq(0) == 1);
    CHECK(virtio_ident_irq(8) == VIRTIO_IRQ_NOT_FOUND);
    CHECK(v2_dev_leaves_mapped_count() >= 4);
    for (i = 0; i < DEV_LEAVES_MAX; i++)
    {
        if (v2_dev_leaves[i].owner == DEV_LEAF_UNOWNED)
            CHECK(!v2_dev_leaf_mapped(&v2_dev_leaves[i]));
        else
            CHECK(v2_dev_leaves[i].owner <= (uint8_t)T_GUI);
    }
    return 0;
}

int main(void)
{
    if (test_catalog() != 0)
        return 1;
    if (test_live_virtio_one_page() != 0)
        return 1;
    if (test_gui_windows() != 0)
        return 1;
    if (test_page_pa() != 0)
        return 1;
    if (test_fill_policy() != 0)
        return 1;
    if (test_distinctness() != 0)
        return 1;
    if (test_owned_windows() != 0)
        return 1;
    if (test_transport_table() != 0)
        return 1;
    puts("PASS: test_dev_leaves");
    return 0;
}
