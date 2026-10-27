/* tests/test_dma_window.c - R1.4 validated DMA window + ring builder
 * (kernel/dma_window.h). Host-only: no MMIO, no page tables.
 *
 * R1.4 (docs/PRODUCTION_READINESS.md, finding K3): no driver may program a
 * device with an arbitrary physical address. The caller names device-visible
 * buffers as (vpn, off, len, dir) pairs in ITS OWN VSpace; the kernel
 * validates every entry against the caller's mappings and chooses each
 * device-visible PA itself. The helpers exercised here (v2_dma_prepare /
 * v2_dma_frame_eligible / v2_dma_busy / dev_leaf_readonly_owner) are the SAME
 * ones syscall_dma_invoke() and vm_wire_device_leaves() consume, so this is
 * the real policy, not a parallel copy.
 *
 * Run: gcc -Wall -Wextra -Werror -o /tmp/test_dma_window \
 *          tests/test_dma_window.c && /tmp/test_dma_window
 */
#include <stdio.h>

#include "../kernel/dma_window.h"

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                                        \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

/* The demo owner's VSpace: a ring frame and a payload frame. */
#define RING_VPN 5UL
#define RING_FRAME 10UL
#define PAY_VPN 6UL
#define PAY_FRAME 11UL
#define FOREIGN_VPN 7UL /* never mapped */

/* bound: V2_VPN_SLOTS (fills the first empty table slot) */
static void addmap(v2_caps_t *c, unsigned long tid, unsigned long vpn, unsigned long frame, unsigned long rights)
{
    int i;
    for (i = 0; i < V2_VPN_SLOTS; i++)
    {
        if (!c->vm[tid][i].valid)
        {
            c->vm[tid][i].valid = 1;
            c->vm[tid][i].vpn = vpn;
            c->vm[tid][i].frame = frame;
            c->vm[tid][i].rights = rights;
            return;
        }
    }
}

static void setup(v2_caps_t *c)
{
    v2_caps_init(c, V2_CAP_THREADS);
    addmap(c, T_CRYPTBLK, RING_VPN, RING_FRAME, V2_RIGHT_RW);
    addmap(c, T_CRYPTBLK, PAY_VPN, PAY_FRAME, V2_RIGHT_RW);
}

static int test_op_number(void)
{
    /* Policy: the brief pins the invoke number; 14/15 are QCREATE/QDESTROY. */
    CHECK(V2_INV_DMA_SUBMIT == 17);
    CHECK(sizeof(v2_dma_desc) == 16); /* vpn/off/len/dir, 4 x uint32 */
    return 0;
}

/* A submit naming a vpn the caller does not own is denied (K3: the raw-PA
 * path V2_INV_FRAME_PA lacked exactly this ownership check). */
static int test_foreign_vpn_denied(void)
{
    v2_caps_t c;
    v2_dma_desc d[1];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    setup(&c);
    d[0].vpn = (uint32_t)FOREIGN_VPN;
    d[0].off = 0;
    d[0].len = 16;
    d[0].dir = V2_DMA_DIR_TO_DEV;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    /* The same vpn IS accepted for a tid that really maps it (the check is
     * ownership, not a blanket rejection). */
    addmap(&c, T_VAULT, 9UL, 20UL, V2_RIGHT_RW); /* T_VAULT's own ring */
    addmap(&c, T_VAULT, FOREIGN_VPN, 12UL, V2_RIGHT_RW);
    CHECK(v2_dma_prepare(&c, T_VAULT, 9UL, d, 1, ent, &rpa) == V2_DMA_OK);
    return 0;
}

/* A submit whose off+len exceeds the mapped 4K page is denied. */
static int test_page_bounds(void)
{
    v2_caps_t c;
    v2_dma_desc d[1];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    setup(&c);
    d[0].vpn = (uint32_t)PAY_VPN;
    d[0].dir = V2_DMA_DIR_TO_DEV;
    /* off + len == 4097: one byte past the page. */
    d[0].off = 4080;
    d[0].len = 17;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    /* off == page size. */
    d[0].off = 4096;
    d[0].len = 1;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    /* zero length. */
    d[0].off = 0;
    d[0].len = 0;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    /* boundary: off + len == 4096 is accepted. */
    d[0].off = 4088;
    d[0].len = 8;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_OK);
    return 0;
}

/* A submit whose entries overlap the ring's own metadata is denied; the
 * driver's header area past the metadata (blk/vault demos use offset 1024)
 * is allowed. */
static int test_ring_overlap(void)
{
    v2_caps_t c;
    v2_dma_desc d[1];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    setup(&c);
    d[0].vpn = (uint32_t)RING_VPN;
    d[0].off = 0; /* the desc table itself */
    d[0].len = 16;
    d[0].dir = V2_DMA_DIR_TO_DEV;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    d[0].off = 512; /* the used ring */
    d[0].len = 8;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    d[0].off = V2_DMA_RING_RESERVED; /* the driver's own header area: allowed */
    d[0].len = 16;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_OK);
    return 0;
}

/* A valid submit produces exactly one ring entry per descriptor, in order,
 * with the kernel-chosen device-visible address (frame PA + off), the
 * direction-mapped flag, and a NEXT chain; the ring PAs are derived from the
 * caller's ring frame. */
static int test_valid_ring(void)
{
    v2_caps_t c;
    v2_dma_desc d[2];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    setup(&c);
    d[0].vpn = (uint32_t)PAY_VPN;
    d[0].off = 64;
    d[0].len = 512;
    d[0].dir = V2_DMA_DIR_FROM_DEV; /* device writes -> F_WRITE */
    d[1].vpn = (uint32_t)RING_VPN;
    d[1].off = V2_DMA_RING_RESERVED;
    d[1].len = 16;
    d[1].dir = V2_DMA_DIR_TO_DEV;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 2, ent, &rpa) == V2_DMA_OK);
    CHECK(ent[0].addr == (uint64_t)V2_FRAME_PHYS_BASE + (uint64_t)PAY_FRAME * 4096UL + 64UL);
    CHECK(ent[0].len == 512);
    CHECK(ent[0].flags == (V2_DMA_F_WRITE | V2_DMA_F_NEXT));
    CHECK(ent[0].next == 1);
    CHECK(ent[1].addr == (uint64_t)V2_FRAME_PHYS_BASE + (uint64_t)RING_FRAME * 4096UL + V2_DMA_RING_RESERVED);
    CHECK(ent[1].len == 16);
    CHECK(ent[1].flags == 0); /* last descriptor: no NEXT, plain read */
    CHECK(ent[1].next == 0);
    CHECK(rpa.desc_pa == (unsigned long)V2_FRAME_PHYS_BASE + RING_FRAME * 4096UL + V2_DMA_DESC_OFF);
    CHECK(rpa.avail_pa == (unsigned long)V2_FRAME_PHYS_BASE + RING_FRAME * 4096UL + V2_DMA_AVAIL_OFF);
    CHECK(rpa.used_pa == (unsigned long)V2_FRAME_PHYS_BASE + RING_FRAME * 4096UL + V2_DMA_USED_OFF);
    return 0;
}

/* Every device-visible PA the ring names comes from a frame the caller has
 * mapped: the device-visible PA set is a subset of the caller's DMA-eligible
 * frames. */
static int test_pa_subset_of_eligible(void)
{
    v2_caps_t c;
    v2_dma_desc d[2];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    int i;
    setup(&c);
    d[0].vpn = (uint32_t)PAY_VPN;
    d[0].off = 0;
    d[0].len = 128;
    d[0].dir = V2_DMA_DIR_FROM_DEV;
    d[1].vpn = (uint32_t)RING_VPN;
    d[1].off = V2_DMA_RING_RESERVED;
    d[1].len = 32;
    d[1].dir = V2_DMA_DIR_TO_DEV;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 2, ent, &rpa) == V2_DMA_OK);
    for (i = 0; i < 2; i++)
    {
        unsigned long f = (unsigned long)((ent[i].addr - (uint64_t)V2_FRAME_PHYS_BASE) / 4096UL);
        CHECK(v2_dma_frame_eligible(&c, T_CRYPTBLK, f));
    }
    /* A frame the caller does not map is NOT eligible (the mutant the fault
     * injection below flips in): frame 77 is never mapped for T_CRYPTBLK. */
    CHECK(!v2_dma_frame_eligible(&c, T_CRYPTBLK, 77UL));
    return 0;
}

/* Bad arguments fail closed. */
static int test_bad_args(void)
{
    v2_caps_t c;
    v2_dma_desc d[V2_DMA_DESC_MAX];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    unsigned i;
    setup(&c);
    for (i = 0; i < V2_DMA_DESC_MAX; i++)
    {
        d[i].vpn = (uint32_t)PAY_VPN;
        d[i].off = 0;
        d[i].len = 16;
        d[i].dir = V2_DMA_DIR_TO_DEV;
    }
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 0, ent, &rpa) == V2_DMA_ERR);
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, V2_DMA_DESC_MAX + 1, ent, &rpa) == V2_DMA_ERR);
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_OK);
    /* ring vpn not owned by the caller. */
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, FOREIGN_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    /* unknown direction. */
    d[0].dir = 2;
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    d[0].dir = V2_DMA_DIR_TO_DEV;
    /* NULL guards. */
    CHECK(v2_dma_prepare(0, T_CRYPTBLK, RING_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, 0, 1, ent, &rpa) == V2_DMA_ERR);
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, 0, &rpa) == V2_DMA_ERR);
    CHECK(v2_dma_prepare(&c, T_CRYPTBLK, RING_VPN, d, 1, ent, 0) == V2_DMA_ERR);
    return 0;
}

/* One outstanding request per queue: the previous chain must have completed
 * (used index == the avail index the kernel last published) before the next
 * submit is accepted. */
static int test_one_outstanding(void)
{
    CHECK(!v2_dma_busy(0, 0));
    CHECK(!v2_dma_busy(5, 5));
    CHECK(v2_dma_busy(5, 4));
    CHECK(v2_dma_busy(0, 1));
    return 0;
}

/* A single-descriptor chain is a device's own buffer, and it ROTATES through
 * the descriptor table so up to qnum may be outstanding at once: the input
 * device needs a POOL of event buffers, because one host event batch (a key
 * press AND its release) is a single SYN_REPORT carrying several events, and
 * the device pops one descriptor per event and rolls the WHOLE batch back
 * unless every event has a buffer (QEMU: virtio_input_queue_full). A
 * multi-descriptor chain is one logical request (virtio-blk's header/data/
 * status) and keeps the head of the table, so it still requires an idle
 * queue - the behaviour every converted multi-descriptor driver already
 * relies on. */
static int test_chain_plan(void)
{
    unsigned slot = 99u;
    /* First single-buffer chain takes slot 0; the next rotates to slot 1. */
    CHECK(v2_dma_plan(0, 0, 16u, 1u, &slot) == 1);
    CHECK(slot == 0u);
    CHECK(v2_dma_plan(1, 0, 16u, 1u, &slot) == 1);
    CHECK(slot == 1u);
    /* The whole table can be filled (16 outstanding buffers). */
    CHECK(v2_dma_plan(15, 0, 16u, 1u, &slot) == 1);
    CHECK(slot == 15u);
    /* Full queue: fail closed, no room for one more. */
    CHECK(v2_dma_plan(16, 0, 16u, 1u, &slot) == 0);
    /* One completion frees exactly one slot and the rotation wraps modulo the
     * REAL queue length the kernel programmed. */
    CHECK(v2_dma_plan(16, 1, 16u, 1u, &slot) == 1);
    CHECK(slot == 0u);
    /* A device that caps its queue below our bound (rng: 8) rotates on 8. */
    CHECK(v2_dma_plan(8, 1, 8u, 1u, &slot) == 1);
    CHECK(slot == 0u);
    /* Multi-descriptor chains keep the head of the table... */
    CHECK(v2_dma_plan(0, 0, 16u, 3u, &slot) == 1);
    CHECK(slot == 0u);
    /* ...and are refused while any chain is outstanding (busy), because a
     * second chain would overwrite the first one's slots. */
    CHECK(v2_dma_plan(1, 0, 16u, 3u, &slot) == 0);
    CHECK(v2_dma_plan(3, 2, 16u, 2u, &slot) == 0);
    /* Degenerate geometry fails closed. */
    CHECK(v2_dma_plan(0, 0, 16u, 17u, &slot) == 0); /* chain longer than queue */
    CHECK(v2_dma_plan(0, 0, 0u, 1u, &slot) == 0);   /* no queue */
    CHECK(v2_dma_plan(0, 0, 16u, 0u, &slot) == 0);  /* empty chain */
    CHECK(v2_dma_in_flight(3, 1) == 2u);
    CHECK(v2_dma_in_flight(0, 1) == 0xffffu); /* 16-bit wrap stays exact */
    return 0;
}

/* Per-owner read-only leaf capability (R-A): an owner whose driver no longer
 * programs its own queue maps its transport page(s) read-only. After Task
 * 1.11 that is cryptblk (1.5), vault (1.11) and gui (1.11, both input
 * transports); net stays RW until its own conversion lands, so its live boot
 * writes keep working. */
static int test_readonly_policy(void)
{
    CHECK(dev_leaf_readonly_owner(T_CRYPTBLK) == 1);
    CHECK(dev_leaf_readonly_owner(T_VAULT) == 1);
    CHECK(dev_leaf_readonly_owner(T_GUI) == 1);
    CHECK(dev_leaf_readonly_owner(T_NET) == 1);
    CHECK(dev_leaf_readonly_owner(T_MEM) == 0);
    CHECK(dev_leaf_readonly_owner(T_DEMO_A) == 0);
    return 0;
}

/* Vault's converted submission (Task 1.11): one FROM_DEV descriptor on the
 * driver's own ring frame at offset 2048 (past V2_DMA_RING_RESERVED), the
 * shape vault_read_hw now hands the kernel. The NEGATIVE vector is the same
 * descriptor at offset 0, naming the ring frame's own metadata (the
 * descriptor table) - a buffer the device must never be told to write. */
static int test_vault_shape(void)
{
    v2_caps_t c;
    v2_dma_desc d[1];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    v2_caps_init(&c, V2_CAP_THREADS);
    addmap(&c, T_VAULT, RING_VPN, RING_FRAME, V2_RIGHT_RW); /* vault's rng ring */
    d[0].vpn = (uint32_t)RING_VPN;
    d[0].off = 2048; /* the 32B sample buffer */
    d[0].len = 32;
    d[0].dir = V2_DMA_DIR_FROM_DEV;
    CHECK(v2_dma_prepare(&c, T_VAULT, RING_VPN, d, 1, ent, &rpa) == V2_DMA_OK);
    CHECK(ent[0].flags == V2_DMA_F_WRITE); /* FROM_DEV -> device-writable */
    CHECK(ent[0].len == 32);
    CHECK(ent[0].addr == (uint64_t)V2_FRAME_PHYS_BASE + RING_FRAME * V2_DMA_PAGE + 2048);
    d[0].off = 0; /* the negative: ring metadata, not a device buffer */
    CHECK(v2_dma_prepare(&c, T_VAULT, RING_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    return 0;
}

/* a3 packs the ring vpn in the low 16 bits, the chosen transport's l1 index
 * above bit 16 and the queue index above bit 25; vpn1 0 means "infer the single
 * live transport" and qidx 0 means that transport's queue 0. The gui (kbd vpn1
 * 9, mouse vpn1 10) must be able to name either; net must be able to name its
 * RX (qidx 0) and TX (qidx 1) queues on one transport. The three fields must
 * never overlap. */
static int test_a3_transport(void)
{
    unsigned long both = (1UL << V2_DMA_A3_QIDX_SHIFT) | (9UL << V2_DMA_A3_VPN1_SHIFT) | 17UL;
    CHECK(v2_dma_a3_ring_vpn(16u) == 16UL);
    CHECK(v2_dma_a3_transport_vpn1(16u) == 0UL); /* vault/cryptblk fallback */
    CHECK(v2_dma_a3_qidx(16u) == 0UL);           /* single-queue fallback */
    CHECK(v2_dma_a3_ring_vpn((9UL << V2_DMA_A3_VPN1_SHIFT) | 16UL) == 16UL);
    CHECK(v2_dma_a3_transport_vpn1((9UL << V2_DMA_A3_VPN1_SHIFT) | 16UL) == 9UL);
    CHECK(v2_dma_a3_transport_vpn1((10UL << V2_DMA_A3_VPN1_SHIFT) | 17UL) == 10UL);
    /* net's TX submit: qidx 1 on vpn1 0 (inferred) with ring vpn 16. */
    CHECK(v2_dma_a3_qidx((1UL << V2_DMA_A3_QIDX_SHIFT) | 16UL) == 1UL);
    CHECK(v2_dma_a3_ring_vpn((1UL << V2_DMA_A3_QIDX_SHIFT) | 16UL) == 16UL);
    CHECK(v2_dma_a3_transport_vpn1((1UL << V2_DMA_A3_QIDX_SHIFT) | 16UL) == 0UL);
    /* All three fields at once must decode without overlap. */
    CHECK(v2_dma_a3_ring_vpn(both) == 17UL);
    CHECK(v2_dma_a3_transport_vpn1(both) == 9UL);
    CHECK(v2_dma_a3_qidx(both) == 1UL);
    CHECK(V2_DMA_Q_SLOTS >= 4u); /* gui 2 transports x 1 queue, or net 1 x 2 */
    return 0;
}

/* Gui's converted submission (Task 1.11): one FROM_DEV descriptor on the
 * driver's own ring frame at offset 1024 (the first device-writable event
 * buffer, past V2_DMA_RING_RESERVED). The NEGATIVE vector is the same
 * descriptor at offset 0, naming the ring frame's own metadata. */
static int test_gui_shape(void)
{
    v2_caps_t c;
    v2_dma_desc d[1];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    v2_caps_init(&c, V2_CAP_THREADS);
    addmap(&c, T_GUI, RING_VPN, RING_FRAME, V2_RIGHT_RW); /* gui's input ring page */
    d[0].vpn = (uint32_t)RING_VPN;
    d[0].off = 1024; /* the 8B event buffer */
    d[0].len = 8;
    d[0].dir = V2_DMA_DIR_FROM_DEV;
    CHECK(v2_dma_prepare(&c, T_GUI, RING_VPN, d, 1, ent, &rpa) == V2_DMA_OK);
    CHECK(ent[0].flags == V2_DMA_F_WRITE); /* FROM_DEV -> device-writable */
    CHECK(ent[0].len == 8);
    CHECK(ent[0].addr == (uint64_t)V2_FRAME_PHYS_BASE + RING_FRAME * V2_DMA_PAGE + 1024);
    d[0].off = 0; /* the negative: ring metadata, not a device buffer */
    CHECK(v2_dma_prepare(&c, T_GUI, RING_VPN, d, 1, ent, &rpa) == V2_DMA_ERR);
    return 0;
}

/* Net's converted submission (Task 1.11): TWO queues on ONE transport, each a
 * 2-descriptor chain on the driver's own ring frame at 2048 (the 12B virtio-net
 * header) + 2060 (up to 1514B of packet), both past V2_DMA_RING_RESERVED. RX
 * (queue 0) is device-WRITABLE in both descriptors; TX (queue 1) is
 * device-readable in both. The chains are identical in geometry, so the
 * negative vector (offset 0, the ring frame's own metadata) covers both. */
static int test_net_shape(void)
{
    v2_caps_t c;
    v2_dma_desc rx[2];
    v2_dma_desc tx[2];
    v2_dma_ring_entry_t ent[V2_DMA_DESC_MAX];
    v2_dma_ring_pa_t rpa;
    v2_caps_init(&c, V2_CAP_THREADS);
    /* net's TX and RX ring frames: one demo vpn stands in for both here. */
    addmap(&c, T_NET, RING_VPN, RING_FRAME, V2_RIGHT_RW);
    /* RX (queue 0): header @2048 + 1514B buffer @2060, both FROM_DEV. */
    rx[0].vpn = (uint32_t)RING_VPN;
    rx[0].off = 2048;
    rx[0].len = 12;
    rx[0].dir = V2_DMA_DIR_FROM_DEV;
    rx[1].vpn = (uint32_t)RING_VPN;
    rx[1].off = 2060;
    rx[1].len = 1514;
    rx[1].dir = V2_DMA_DIR_FROM_DEV;
    CHECK(v2_dma_prepare(&c, T_NET, RING_VPN, rx, 2, ent, &rpa) == V2_DMA_OK);
    CHECK(ent[0].flags == (V2_DMA_F_WRITE | V2_DMA_F_NEXT));
    CHECK(ent[1].flags == V2_DMA_F_WRITE);
    CHECK(ent[0].len == 12 && ent[1].len == 1514);
    CHECK(ent[0].addr == (uint64_t)V2_FRAME_PHYS_BASE + RING_FRAME * V2_DMA_PAGE + 2048);
    CHECK(ent[1].addr == (uint64_t)V2_FRAME_PHYS_BASE + RING_FRAME * V2_DMA_PAGE + 2060);
    CHECK(rpa.used_pa == (unsigned long)V2_FRAME_PHYS_BASE + RING_FRAME * V2_DMA_PAGE + 512u);
    /* net mirrors the kernel's ring layout with its own hardcoded constants
     * (NET_USED_OFF 512, header @2048, payload @2060): pin the kernel side so a
     * layout change cannot silently desynchronize the never-linked driver. */
    CHECK(V2_DMA_DESC_OFF == 0u && V2_DMA_AVAIL_OFF == 256u && V2_DMA_USED_OFF == 512u);
    CHECK(V2_DMA_RING_RESERVED == 1024u && V2_DMA_DESC_MAX == 16u);
    /* TX (queue 1): same offsets, both TO_DEV (the device reads them). */
    tx[0].vpn = (uint32_t)RING_VPN;
    tx[0].off = 2048;
    tx[0].len = 12;
    tx[0].dir = V2_DMA_DIR_TO_DEV;
    tx[1].vpn = (uint32_t)RING_VPN;
    tx[1].off = 2060;
    tx[1].len = 60; /* the padded gratuitous ARP */
    tx[1].dir = V2_DMA_DIR_TO_DEV;
    CHECK(v2_dma_prepare(&c, T_NET, RING_VPN, tx, 2, ent, &rpa) == V2_DMA_OK);
    CHECK(ent[0].flags == V2_DMA_F_NEXT);
    CHECK(ent[1].flags == 0);
    /* The negative: a chain at offset 0 names the ring frame's metadata. */
    tx[0].off = 0;
    CHECK(v2_dma_prepare(&c, T_NET, RING_VPN, tx, 2, ent, &rpa) == V2_DMA_ERR);
    /* The used ring must fit before the driver's first buffer at 2048. */
    CHECK(V2_DMA_USED_OFF + 4u + 16u * 8u <= 2048u);
    return 0;
}

/* D7: a modern virtio transport must negotiate VIRTIO_F_VERSION_1. */
static int test_version_1(void)
{
    uint32_t drv_hi = 0xDEADBEEFu;
    CHECK(!v2_dma_negotiate_features(0u, &drv_hi));
    CHECK(drv_hi == 0xDEADBEEFu); /* unchanged on refusal */
    CHECK(v2_dma_negotiate_features(V2_VIRTIO_F_VERSION_1, &drv_hi));
    CHECK(drv_hi == V2_VIRTIO_F_VERSION_1);
    CHECK(v2_dma_negotiate_features(0xFFFFFFFFu, &drv_hi));
    CHECK(drv_hi == V2_VIRTIO_F_VERSION_1); /* no optional features offered */
    CHECK(!v2_dma_negotiate_features(V2_VIRTIO_F_VERSION_1, 0));
    return 0;
}

int main(void)
{
    if (test_op_number() != 0)
        return 1;
    if (test_foreign_vpn_denied() != 0)
        return 1;
    if (test_page_bounds() != 0)
        return 1;
    if (test_ring_overlap() != 0)
        return 1;
    if (test_valid_ring() != 0)
        return 1;
    if (test_pa_subset_of_eligible() != 0)
        return 1;
    if (test_bad_args() != 0)
        return 1;
    if (test_one_outstanding() != 0)
        return 1;
    if (test_chain_plan() != 0)
        return 1;
    if (test_readonly_policy() != 0)
        return 1;
    if (test_vault_shape() != 0)
        return 1;
    if (test_a3_transport() != 0)
        return 1;
    if (test_gui_shape() != 0)
        return 1;
    if (test_net_shape() != 0)
        return 1;
    if (test_version_1() != 0)
        return 1;
    puts("PASS: test_dma_window");
    return 0;
}
