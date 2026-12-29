/*
 * v2_main_dma.h - phase-2 DMA, virtqueue and RX wire constants and structs.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the net
 * server's single-TU build. Not standalone: it relies on types,
 * constants and helpers defined above the include site in v2_main.c.
 */
#ifndef NET_V2_MAIN_DMA_H
#define NET_V2_MAIN_DMA_H

/* ---- Phase-2 TX/link prologue (S3 Task 4) ----
 * Transport: virtio-net on an MMIO transport. The kernel maps EXACTLY the
 * virtio-net transport page it discovered at boot at NET_UVA (R1.2; the
 * tid-6 U-leaf at VPN[1]=5, RW never X), so the driver confirms that one
 * page with an identity read instead of scanning. If no net transport was
 * discovered the kernel maps a read-only zero page here, so the probe reads
 * zeros and the link parks without faulting.
 *
 * R1.4 (Task 1.11): the driver no longer programs its own queue. Both
 * virtio-net queues (0 = RX, 1 = TX) are programmed by the KERNEL through the
 * validated DMA window (kernel/dma_window.c): V2_INV_DMA_SUBMIT names each
 * device-visible buffer as a (vpn, off, len, dir) tuple in OUR OWN VSpace, the
 * kernel validates it, writes the descriptor chain + available entry into our
 * own ring frame, programs the queue registers and kicks. The transport leaf is
 * wired READ-ONLY (kernel/dma_window.h dev_leaf_readonly_owner), so this driver
 * only READS it (probe + queue geometry) and never writes STATUS, a feature
 * selector or a queue register. No V2_INV_FRAME_PA: no caller-supplied address
 * reaches a device.
 *
 * Ring layout (kernel/dma_window.h owns it): the kernel writes desc[16] @0 and
 * the avail ring @256 into our ring frame; the device writes the used ring
 * @512. Our own buffers stay where they were, at 2048 (12B virtio-net header)
 * and 2060 (payload), past the metadata region. The window keeps ONE
 * outstanding chain per (transport, queue), so RX posts one chain and re-posts
 * it after every completion, while TX serializes (one server thread).
 * Completion is observed in the used ring with an rdtime deadline (~2s, DTB-scaled)
 * + V2_YIELD between polls, never a spin; then a single V2_WAIT consumes the
 * kernel IRQ notify bit. Any failure before the link parks via "NET: no link";
 * a completion timeout parks via "NET: irq timeout". All loops bounded; DMA
 * frames are RW, the MMIO page is never executed. */
#define NET_IRQ_BIT 0x1L
#define NET_UVA 0x80A00000UL

/* virtio-mmio register offsets this driver still READS. The queue registers
 * (QSEL/QNUM/QREADY/QDESC/QDRV/QDEV/STATUS/QNOTIFY) are the kernel's alone
 * now, so this file no longer names them. */
#define NET_R_MAGIC 0x000u
#define NET_R_VERSION 0x004u
#define NET_R_DEVICE_ID 0x008u
#define NET_R_QMAX 0x034u /* QUEUE_NUM_MAX of the selected queue */
#define NET_R_ISTATUS 0x060u
#define NET_R_IACK 0x064u
#define NET_R_CONFIG 0x100u

#define NET_MAGIC_VAL 0x74726976u
#define NET_DEV_NET 1u

/* V2_INV_DMA_SUBMIT (R1.4): a1 = VA of our v2_dma_desc[], a2 = count, a3 packs
 * our ring frame's vpn in the low 16 bits, the transport's l1 index above bit
 * 16 (0 = infer the single transport) and the QUEUE INDEX above bit 25 (net
 * programs two queues on one transport: 0 = RX, 1 = TX). Mirrors
 * kernel/kinternal.h + kernel/dma_window.h V2_DMA_A3_*_SHIFT. */
#define V2_INV_DMA_SUBMIT 17
#define NET_RX_QIDX 0u
#define NET_TX_QIDX 1u
#define V2_DMA_A3_VPN1_SHIFT 16
#define V2_DMA_A3_QIDX_SHIFT 25

/* One device-visible buffer, mirroring kernel/kinternal.h v2_dma_desc (16B). */
#define NET_DMA_DIR_TO_DEV 0u
#define NET_DMA_DIR_FROM_DEV 1u
struct net_dma_desc
{
    uint32_t vpn;
    uint32_t off;
    uint32_t len;
    uint32_t dir;
};
_Static_assert(sizeof(struct net_dma_desc) == 16u, "net_dma_desc must mirror v2_dma_desc");

/* Runtime window vpns, all ABOVE the linked image (which ends ~vpn 16 with the
 * current stack/socket/DHCP code: text 0..10, rodata 11, data 12, bss 13..16).
 * The kernel maps whole pages, so the image's last .bss page counts even when
 * it is only partly used; net_main's `_v2_end` guard fails closed if growth
 * ever reaches TX again. */
#define NET_TX_VPN 20
#define NET_RX_VPN 21
#define NET_TX_VA (NET_U_FRAME_BASE + ((unsigned long)NET_TX_VPN * 4096UL))
#define NET_RX_VA (NET_U_FRAME_BASE + ((unsigned long)NET_RX_VPN * 4096UL))

/* ~2s (scaled from the DTB timebase, net_tick_hz) + iteration backstop. */
#define NET_IRQ_TIMEOUT_TICKS (2UL * net_tick_hz())
#define NET_POLL_BOUND 2000000
/* The two boot probes that leave the guest's own subnet - DHCP and DNS -
 * run under a longer ceiling. DHCP is answered by slirp itself, but DNS is
 * forwarded to the HOST resolver, and a cold lookup on a distant or busy
 * resolver can easily outlive the in-guest 2 s round-trip budget while the
 * answer is still on its way; a timed-out probe is a hard verify failure,
 * not a retry. Both probes return the moment a usable answer lands, so the
 * longer limit costs nothing on the common path. */
#define NET_BOOT_PROBE_TICKS (6UL * net_tick_hz()) /* ~6s, DTB-scaled */
/* A client-driven active open crosses the same host path DNS does: slirp
 * opens a real host socket, and on a distant route the first SYN can be lost
 * and retransmitted a second later, so the handshake can outlive the in-guest
 * 2 s round trip. Give S_CONNECT the boot probes' ceiling; a reachable peer
 * returns the moment its SYN-ACK lands, so the longer limit costs nothing on
 * the common path and turns a slow-but-working connect into a success instead
 * of a retry. */
#define NET_CONNECT_TICKS (6UL * net_tick_hz()) /* ~6s, DTB-scaled */

/* Used ring, written by the DEVICE at NET_USED_OFF inside our ring frame
 * (the kernel writes desc[16] @0 and avail @256; kernel/dma_window.h owns the
 * layout). The window programs qnum = min(V2_DMA_DESC_MAX, QUEUE_NUM_MAX)
 * entries, so size the ring for the kernel's upper bound and index it with the
 * queue length this driver mirrors from QUEUE_NUM_MAX (net_qnum). */
#define NET_USED_OFF 512u
#define NET_QNUM_MAX 16u /* V2_DMA_DESC_MAX (kernel/dma_window.h) */

struct net_used_elem
{
    uint32_t id;
    uint32_t len;
};

struct net_used
{
    uint16_t flags;
    uint16_t idx;
    /* The device appends completion i at ring[i % qnum] (precedent:
     * drivers/virtio_net.c drain uses ring[seen % ndesc]); consumers must
     * index, never assume ring[0]. */
    struct net_used_elem ring[NET_QNUM_MAX];
};

/* The used ring must fit before our own TX header at 2048:
 * 512 + 4 + 16*8 = 644. */
_Static_assert(NET_USED_OFF + 4u + NET_QNUM_MAX * 8u <= 2048u, "net used ring overlaps the TX header");

/* Pure used-ring index helpers (host-tested in tests/test_net_virtio.c).
 * The kernel plans every net chain at descriptor slot 0 (multi-descriptor
 * chains need an idle queue), so a valid completion carries head id 0. */
static inline uint16_t net_tx_want_idx(uint16_t used_before)
{
    return (uint16_t)(used_before + 1u);
}

static inline int net_used_slot(uint16_t seen, uint16_t qnum)
{
    if (qnum == 0u)
        return -1;
    return (int)(seen % qnum);
}

static inline int net_used_done_ok(uint16_t used_before, uint16_t qnum, uint32_t head_id)
{
    return net_used_slot(used_before, qnum) >= 0 && head_id == 0u;
}

static inline int net_tx_len_ok(unsigned long len)
{
    return len >= 14u && len <= (unsigned long)NET_PKT_MAX;
}

/* ---- Task 4 RX/wire constants ----
 * RX chain mirrors the TX layout inside the RX DMA frame: 12B virtio-net
 * header @2048, 1514B packet buffer @2060 (2060 + 1514 = 3574 < 4096).
 * TX frames shorter than 60B (ARP builds 42B) are zero-padded to the
 * Ethernet minimum, matching the phase-2 gratuitous ARP.
 * NET_MSG_BIT is the V2_WAIT return bit for a queued ep-6 message
 * (kernel/ipc.h V2_NOTIFY_MSG, bit 4). Backpressure rides
 * V2_NOTIFY_FLOW (bit 62) and is not an IRQ badge, so it is ignored by
 * this loop. */
#define NET_MSG_BIT 0x10L
/* NET_TICK_BIT is the 1 Hz scheduler wake (kernel/platform.h NET_TICK_BIT,
 * sched.c net_tick_wake): it returns WAIT with no IRQ/message pending so
 * the expiry sweep and timers below run against a silent peer. */
#define NET_TICK_BIT 0x20L
#define NET_VIRTIO_HDR 12u
#define NET_TX_HDR_OFF 2048u
#define NET_TX_PAY_OFF 2060u
#define NET_RX_HDR_OFF 2048u
#define NET_RX_PAY_OFF 2060u
#define NET_ETH_MIN 60u
#define NET_UDP_PARK_PAY 1472u /* max UDP payload: 1514 - 14 (eth) - 20 (IP) - 8 (UDP) */

/* Buffers sit past the kernel-owned ring metadata ([0,1024) reserved) and
 * the packet buffer ends inside the frame page. */
_Static_assert(NET_TX_HDR_OFF >= 1024u && NET_RX_HDR_OFF >= 1024u, "net buffers must sit past ring metadata");
_Static_assert(NET_TX_PAY_OFF + (unsigned long)NET_PKT_MAX <= 4096u, "net TX packet overruns its frame");
_Static_assert(NET_RX_PAY_OFF + (unsigned long)NET_PKT_MAX <= 4096u, "net RX packet overruns its frame");

/* Device context filled once by net_phase2; owned by net_main's stack
 * frame (no .bss state -- the file's stack-local discipline holds). */
struct net_wire
{
    volatile uint32_t *regs;
    uint8_t *txf;
    volatile uint8_t *rxf; /* device-written: volatile loads + fence on observe */
    volatile struct net_used *txu;
    volatile struct net_used *rxu;
    uint16_t tx_qnum;     /* programmed queue length this driver mirrors */
    uint16_t rx_qnum;     /* (min(V2_DMA_DESC_MAX, QUEUE_NUM_MAX)) */
    unsigned long tx_vpn; /* TX ring frame vpn (a3 low bits) */
    unsigned long rx_vpn; /* RX ring frame vpn */
};

/* Stack budget: net_main's frame lives in the 8KB ustack_net (kernel/user.c,
 * no guard page): rxcopy 1514 + park_pay 1472 + wire and scalars ≈ 3.1KB, and
 * the receive helpers add a `struct udp_slot` (≈1.4KB) plus the DHCP/DNS
 * locals on top — that call chain overflowed a 4KB window. Enforced at build
 * time with 640B slack; shrink locals if this ever fires. */
_Static_assert(sizeof(struct net_wire) + (unsigned long)NET_PKT_MAX + (unsigned long)NET_UDP_PARK_PAY + 5120u <= 8192u,
               "net_main call chain exceeds ustack_net");

#endif /* NET_V2_MAIN_DMA_H */
