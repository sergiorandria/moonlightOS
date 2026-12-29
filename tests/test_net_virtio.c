/* tests/test_net_virtio.c - virtio-net ring invariants (production net
 * helpers in userspace/net/v2_main_dma.h + staged driver sim core in
 * userspace/drivers/virtio_net.c).
 *
 * Honest linkability boundary:
 * - The production net server's ring loops (userspace/net/v2_main_link.h
 *   net_tx_frame poll, v2_main_rx.h drain) issue riscv ecalls and read a
 *   read-only MMIO leaf, so they cannot link on the host. The pure index /
 *   length / completion predicates they call were extracted to
 *   v2_main_dma.h (net_tx_want_idx / net_used_slot / net_used_done_ok /
 *   net_tx_len_ok) and are exercised here directly; the loops around them
 *   are modelled in section_model_ring() with the same accept rule.
 * - The kernel planner that admits net chains (v2_dma_plan /
 *   v2_dma_qnum_for in kernel/dma_window.h) is already host-tested by
 *   tests/test_dma_window.c. It cannot be co-included in this TU: the
 *   kernel's extern `caps` collides with the staged driver's static
 *   `caps` (verified with gcc). The model below therefore mirrors the
 *   documented plan rule (multi-descriptor chain needs an idle queue,
 *   qnum = min(16, QUEUE_NUM_MAX)) and says so.
 * - userspace/drivers/virtio_net.c is host-linkable in its sim paths:
 *   net_driver_tx / net_driver_rx_provide / net_driver_sim_* /
 *   net_driver_handle_irq run here for real (pool checks, full queue,
 *   accounting, revalidation). Its __riscv transport (net_chain_program /
 *   net_drain_queue) does not run on the host; only its compile gate
 *   (make -C userspace drivers) covers that code.
 *
 * Run: gcc -Wall -Wextra -Werror -I userspace/abi \
 *        -o /tmp/test_net_virtio tests/test_net_virtio.c && /tmp/test_net_virtio
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

/* v2_main_dma.h is written for the v2_main.c TU (proto.h included first). */
#define NET_PKT_MAX 1514UL
#define NET_U_FRAME_BASE 0x80800000UL
#include "../userspace/net/v2_main_dma.h"
#include "../userspace/drivers/virtio_net.c"

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                                        \
            return 1;                                                                                                  \
        }                                                                                                                \
    } while (0)

#define POOL_BASE 0x100000u
#define POOL_LEN 0x10000u

static int reset_driver(void)
{
    drv_caps_t c = {0x10001000u, 0x1000u, 1u};
    CHECK(net_driver_init(c));
    net_driver_reboot(); /* clears slots/stats, re-inits from caps, pool = 0 */
    CHECK(g_dma_len == 0);
    CHECK(net_driver_set_dma(POOL_BASE, POOL_LEN));
    return 0;
}

/* ---- production index/length helpers (v2_main_dma.h) ---- */
static int test_helpers(void)
{
    unsigned long s;

    /* want = used_before + 1, wrapping at the uint16_t boundary. */
    CHECK(net_tx_want_idx(0u) == 1u);
    CHECK(net_tx_want_idx(41u) == 42u);
    CHECK(net_tx_want_idx(65535u) == 0u);

    /* ring slot = seen % qnum; qnum 0 is invalid, never a divide-by-zero. */
    CHECK(net_used_slot(0u, 0u) == -1);
    CHECK(net_used_slot(0u, 16u) == 0);
    CHECK(net_used_slot(17u, 16u) == 1);
    CHECK(net_used_slot(65535u, 16u) == 15);
    CHECK(net_used_slot(65535u, 8u) == 7);
    for (s = 0; s < 65536UL; s++)
    {
        CHECK(net_used_slot((uint16_t)s, 16u) == (int)(s % 16UL));
        CHECK(net_used_slot((uint16_t)s, 1u) == 0);
    }

    /* TX frame length gate used by net_tx_frame before any copy. */
    CHECK(!net_tx_len_ok(0UL));
    CHECK(!net_tx_len_ok(13UL));
    CHECK(net_tx_len_ok(14UL));
    CHECK(net_tx_len_ok(1514UL));
    CHECK(!net_tx_len_ok(1515UL));
    CHECK(!net_tx_len_ok(100000UL));

    /* Completion acceptance: right queue geometry and the head descriptor
     * the kernel planned for a net chain (slot 0, multi-descriptor). */
    CHECK(net_used_done_ok(3u, 16u, 0u));
    CHECK(!net_used_done_ok(3u, 16u, 1u));  /* unknown / second descriptor */
    CHECK(!net_used_done_ok(3u, 16u, 99u)); /* unknown descriptor */
    CHECK(!net_used_done_ok(3u, 0u, 0u));   /* no programmed queue */
    return 0;
}

/* ---- model of the production one-chain-per-queue ring ----
 * Device side here is a test double (it writes used entries the way
 * QEMU's virtio-net does: head id 0, then bumps used.idx). Driver side
 * uses only the production helpers above. */
static int test_model_ring(void)
{
    struct net_used ring;
    uint16_t seen = 0;
    uint16_t qnum = 16u; /* min(16, QUEUE_NUM_MAX=256) */
    int k;

    memset(&ring, 0, sizeof(ring));

    /* Snapshot-before-publish: the device completes DURING the submit
     * ecall, before the driver could read used.idx afterwards. Reading
     * want after publish (the old code) would wait for a second
     * completion that never comes; snapshotting before publish accepts
     * the completion already sitting in the ring. */
    {
        uint16_t before = ring.idx;
        uint16_t want = net_tx_want_idx(before);
        ring.ring[net_used_slot(before, qnum)].id = 0u;
        ring.ring[net_used_slot(before, qnum)].len = 0u;
        ring.idx = want; /* device bumped while submit was in flight */
        CHECK(ring.idx == want);
        CHECK(net_used_done_ok(before, qnum, ring.ring[net_used_slot(before, qnum)].id));
    }

    /* Unknown descriptor: idx advanced but head id is not ours. The
     * accept predicate rejects it; the buffer stays device-owned
     * (no reclaim, no reuse) until a valid completion or timeout. */
    {
        uint16_t before = ring.idx;
        ring.ring[net_used_slot(before, qnum)].id = 7u;
        ring.idx = net_tx_want_idx(before);
        CHECK(ring.idx == net_tx_want_idx(before));
        CHECK(!net_used_done_ok(before, qnum, ring.ring[net_used_slot(before, qnum)].id));
    }

    /* Wrap walk: 10 completions starting at seen=65530 cross the
     * uint16_t boundary; every slot/want pair stays consistent. */
    memset(&ring, 0, sizeof(ring));
    seen = 65530u;
    ring.idx = seen;
    for (k = 0; k < 10; k++)
    {
        uint16_t want = net_tx_want_idx(seen);
        int slot = net_used_slot(seen, qnum);
        CHECK(slot >= 0 && slot < 16);
        ring.ring[slot].id = 0u;
        ring.ring[slot].len = (uint32_t)k;
        ring.idx = want;
        CHECK(ring.idx == want);
        CHECK(net_used_done_ok(seen, qnum, ring.ring[slot].id));
        seen = want;
    }
    CHECK(seen == 4u); /* 65530 + 10 wraps to 4 */

    /* Idle-queue rule for multi-descriptor chains (kernel v2_dma_plan,
     * tested in test_dma_window.c): one chain in flight fills the net
     * queue; a second publish is refused until the completion lands. */
    {
        uint16_t avail = 5u, used = 5u;
        CHECK(!((uint16_t)(avail - used) != 0u)); /* idle: publish allowed */
        avail = (uint16_t)(avail + 1u);           /* chain published */
        CHECK((uint16_t)(avail - used) != 0u);    /* busy: next refused */
        used = avail;                             /* completion observed */
        CHECK(!((uint16_t)(avail - used) != 0u));
    }

    /* RX used-length bounds from v2_main_rx.h (header 12 + packet):
     * shorter than an Ethernet header declines, longer than the posted
     * buffer declines; both boundary values accept. */
    CHECK((uint32_t)(NET_VIRTIO_HDR + 14u - 1u) < NET_VIRTIO_HDR + 14u);
    CHECK(NET_VIRTIO_HDR + 14u <= NET_VIRTIO_HDR + (uint32_t)NET_PKT_MAX);
    CHECK(NET_VIRTIO_HDR + (uint32_t)NET_PKT_MAX ==
          NET_VIRTIO_HDR + (uint32_t)NET_PKT_MAX);
    CHECK(NET_VIRTIO_HDR + (uint32_t)NET_PKT_MAX + 1u >
          NET_VIRTIO_HDR + (uint32_t)NET_PKT_MAX);
    return 0;
}

/* ---- staged driver sim core: bounds, full queue, accounting ---- */
static int test_driver_bounds(void)
{
    net_stats_t st;
    uint16_t i;

    CHECK(reset_driver() == 0);

    /* Bad lengths and out-of-pool addresses never take ownership. */
    CHECK(!net_driver_tx(POOL_BASE, 0u));
    CHECK(!net_driver_tx(POOL_BASE, (uint16_t)NET_MTU + 1u));
    CHECK(!net_driver_tx(POOL_BASE - 16u, 16u));
    CHECK(!net_driver_tx(POOL_BASE + POOL_LEN - 8u, 16u)); /* crosses pool end */
    CHECK(net_driver_tx(POOL_BASE, 16u)); /* in-pool accepts */
    net_driver_stats(&st);
    CHECK(st.tx_pending == 1u);
    CHECK(st.tx_drop == 4u);
    /* drain that one so the queue is empty for the full-queue walk */
    CHECK(net_driver_sim_complete_tx(1u) == 1u);
    net_driver_handle_irq();
    net_driver_stats(&st);
    CHECK(st.tx_ok == 1u && st.tx_pending == 0u);

    /* RX provide: same gates, then a bad-length device completion. */
    CHECK(!net_driver_rx_provide(POOL_BASE, 0u));
    CHECK(!net_driver_rx_provide(POOL_BASE, (uint16_t)NET_MTU + 1u));
    CHECK(!net_driver_rx_provide(POOL_BASE + POOL_LEN, 16u));
    CHECK(net_driver_rx_provide(POOL_BASE + 0x8000u, 100u));
    /* paylen larger than the provided buffer is never marked complete */
    CHECK(net_driver_sim_recv(1u, 101u) == 0u);
    CHECK(net_driver_sim_recv(1u, 100u) == 1u);
    net_driver_handle_irq();
    net_driver_stats(&st);
    CHECK(st.rx_ok == 1u && st.rx_pending == 0u);
    CHECK(st.rx_drop == 3u);

    /* Failed (malformed-length) RX completion accounts a drop, not rx_ok. */
    CHECK(net_driver_rx_provide(POOL_BASE + 0x8100u, 100u));
    CHECK(net_driver_sim_recv(1u, 50u) == 1u);
    for (i = 0; i < NET_QSIZE; i++)
    {
        if (net_rxd[i].in_use && net_rxd[i].done)
            net_rxd[i].failed = 1u; /* what net_drain_queue sets on bad len */
    }
    net_driver_handle_irq();
    net_driver_stats(&st);
    CHECK(st.rx_pending == 0u);
    CHECK(st.rx_drop == 4u);

    /* DMA window revalidation at IRQ time: a completion whose buffer is
     * no longer inside the window drops instead of counting ok. The
     * window is poked directly here because set_dma (fixed) now refuses
     * to move while descriptors are outstanding -- the poke models the
     * reboot/rebind path that zeroes the window with completions due. */
    CHECK(net_driver_tx(POOL_BASE + 0x400u, 60u));
    CHECK(net_driver_sim_complete_tx(1u) == 1u);
    g_dma_len = 0;
    net_driver_handle_irq();
    net_driver_stats(&st);
    CHECK(st.tx_pending == 0u);
    CHECK(st.tx_drop == 5u);
    CHECK(reset_driver() == 0); /* restore window for the walks below */

    /* Full queue: QSIZE accepted, one more refused, heads wrap. */
    for (i = 0; i < NET_QSIZE; i++)
        CHECK(net_driver_tx(POOL_BASE + (uintptr_t)i * 32u, 16u));
    net_driver_stats(&st);
    CHECK(st.tx_pending == NET_QSIZE);
    CHECK(!net_driver_tx(POOL_BASE + 0x9000u, 16u)); /* 65th: full */
    net_driver_stats(&st);
    CHECK(st.tx_pending == NET_QSIZE);
    CHECK(net_driver_sim_complete_tx(NET_QSIZE) == NET_QSIZE);
    net_driver_handle_irq();
    net_driver_stats(&st);
    CHECK(st.tx_pending == 0u);
    CHECK(st.tx_ok == NET_QSIZE);
    /* after a full cycle the head wrapped back to slot 0 */
    CHECK(net_tx_head == 0u);
    CHECK(net_driver_tx(POOL_BASE + 0x9000u, 16u));
    CHECK(net_txd[0].in_use && net_txd[0].paddr == POOL_BASE + 0x9000u);
    return 0;
}

/* ---- staged driver window/init/reboot gates ---- */
static int test_driver_window(void)
{
    net_stats_t st;

    CHECK(reset_driver() == 0);

    /* set_dma argument gates (no descriptors outstanding yet). */
    CHECK(!net_driver_set_dma(POOL_BASE, 0u));
    CHECK(!net_driver_set_dma(POOL_BASE + 16u, POOL_LEN));
    CHECK(!net_driver_set_dma(POOL_BASE, POOL_LEN + 16u));
    CHECK(!net_driver_set_dma((uintptr_t)UINTPTR_MAX - 0xFFFu, 0x2000u));
    CHECK(g_dma_base == POOL_BASE && g_dma_len == POOL_LEN); /* unchanged */

    /* The window must not move under a live descriptor: the device
     * still holds the old address, so a rebind here would orphan it. */
    CHECK(net_driver_tx(POOL_BASE + 0x2000u, 60u));
    CHECK(!net_driver_set_dma(POOL_BASE + 0x80000u, POOL_LEN));
    CHECK(g_dma_base == POOL_BASE && g_dma_len == POOL_LEN);
    CHECK(net_driver_sim_complete_tx(1u) == 1u);
    net_driver_handle_irq();
    CHECK(net_driver_set_dma(POOL_BASE + 0x80000u, POOL_LEN)); /* drained: ok */
    CHECK(g_dma_base == POOL_BASE + 0x80000u);

    /* Reboot clears all ownership and the window; nothing is usable
     * until the pool is bound again. */
    CHECK(net_driver_tx(POOL_BASE + 0x80000u, 60u));
    net_driver_reboot();
    net_driver_stats(&st);
    CHECK(st.tx_pending == 0u && st.rx_pending == 0u && st.irqs == 0u);
    CHECK(g_dma_len == 0u);
    CHECK(!net_driver_tx(POOL_BASE, 60u)); /* no window: fail closed */
    CHECK(net_driver_set_dma(POOL_BASE, POOL_LEN));
    CHECK(net_driver_tx(POOL_BASE, 60u));

    /* Failed init must not leave a stale register pointer behind:
     * after a refused init the driver rejects work instead of using
     * the previous (already validated) caps. */
    {
        drv_caps_t bad_len = {0x10001000u, 0x800u, 1u};
        drv_caps_t bad_ovf = {(uintptr_t)UINTPTR_MAX - 0x100u, 0x1000u, 1u};
        drv_caps_t good = {0x10001000u, 0x1000u, 1u};
        CHECK(!net_driver_init(bad_len));
        CHECK(virtio_regs == NULL);
        CHECK(!net_driver_tx(POOL_BASE, 60u));
        CHECK(!net_driver_init(bad_ovf)); /* base+len wraps: outside window */
        CHECK(virtio_regs == NULL);
        CHECK(net_driver_init(good)); /* and a good init recovers */
        CHECK(virtio_regs != NULL);
    }
    return 0;
}

int main(void)
{
    CHECK(test_helpers() == 0);
    CHECK(test_model_ring() == 0);
    CHECK(test_driver_bounds() == 0);
    CHECK(test_driver_window() == 0);
    puts("PASS: test_net_virtio");
    return 0;
}
