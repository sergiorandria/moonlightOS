/*
 * vnet_transport.h - virtio-mmio transport setup, packet chaining and used-ring drain.
 *
 * Verbatim split from virtio_net.c; included only by that translation
 * unit. Not standalone: shares driver caps, queue state and transport
 * helpers defined in earlier unity headers.
 */
#ifndef DRIVERS_VNET_TRANSPORT_H
#define DRIVERS_VNET_TRANSPORT_H

/* --- Target virtio-mmio transport (__riscv only) ---
 * Real split virtqueues: q0=RX, q1=TX, 2 descriptors per packet
 * ([12B virtio-net header][packet]). Headers live in driver-owned static
 * memory (DMA-visible on the identity-mapped bring-up kernel; a future
 * driver compartment maps the same pages for the device via its IOMMU
 * cap). Host-sim keeps the sim hooks. */
#ifdef __riscv
#define NET_WANT_DESC 128u /* 64 packets x 2 */
#define NET_HDR_LEN 12u
static struct vring_desc *nrx_desc, *ntx_desc;
static struct vring_avail_q *nrx_avail, *ntx_avail;
static volatile struct vring_used_q *nrx_used, *ntx_used;
static uint16_t nrx_ndesc, ntx_ndesc;
static uint16_t nrx_seen, ntx_seen;
static uint16_t nrx_cap, ntx_cap;
static uint8_t nrx_leg[8192] __attribute__((aligned(4096)));
static uint8_t ntx_leg[8192] __attribute__((aligned(4096)));
static struct vring_desc nrx_mod[NET_WANT_DESC] __attribute__((aligned(16)));
static struct vring_avail_q nrx_mod_avail __attribute__((aligned(2)));
static volatile struct vring_used_q nrx_mod_used __attribute__((aligned(4096)));
static struct vring_desc ntx_mod[NET_WANT_DESC] __attribute__((aligned(16)));
static struct vring_avail_q ntx_mod_avail __attribute__((aligned(2)));
static volatile struct vring_used_q ntx_mod_used __attribute__((aligned(4096)));
static uint8_t net_rx_hdr[NET_QSIZE][NET_HDR_LEN];
static uint8_t net_tx_hdr[NET_QSIZE][NET_HDR_LEN];
/* Pair-index freelists + owner tables (pair -> shadow slot, -1 = free). */
static uint8_t nrx_free[NET_QSIZE], ntx_free[NET_QSIZE];
static uint16_t nrx_free_n, ntx_free_n;
static int nrx_owner[NET_QSIZE], ntx_owner[NET_QSIZE];

static uint16_t net_setup_one_queue(uint32_t qsel, int legacy,
                                    struct vring_desc **d,
                                    struct vring_avail_q **a,
                                    volatile struct vring_used_q **u) {
    if (legacy)
        return vmm_setup_leg(virtio_regs, qsel, NET_WANT_DESC,
                             qsel == 0u ? nrx_leg : ntx_leg, d, a, u);
    if (qsel == 0u)
        return vmm_setup_mod(virtio_regs, qsel, NET_WANT_DESC,
                             nrx_mod, &nrx_mod_avail, &nrx_mod_used);
    return vmm_setup_mod(virtio_regs, qsel, NET_WANT_DESC,
                         ntx_mod, &ntx_mod_avail, &ntx_mod_used);
}

static bool net_transport_probe(void) {
    volatile uint32_t *regs = virtio_regs;
    int legacy = 0;
    if (vmm_probe(regs, VIRTIO_DEV_NET, &legacy) != ERR_OK) return false;
    vmm_begin(regs);
    if (vmm_feat_ok(regs, legacy) != ERR_OK) { vmm_fail(regs); return false; }
    nrx_ndesc = net_setup_one_queue(0u, legacy, &nrx_desc, &nrx_avail, &nrx_used);
    if (nrx_ndesc < 2u) { vmm_fail(regs); return false; }
    ntx_ndesc = net_setup_one_queue(1u, legacy, &ntx_desc, &ntx_avail, &ntx_used);
    if (ntx_ndesc < 2u) { vmm_fail(regs); return false; }
    vmm_ready(regs);
    nrx_cap = nrx_ndesc / 2u;
    ntx_cap = ntx_ndesc / 2u;
    if (nrx_cap > NET_QSIZE) nrx_cap = NET_QSIZE;
    if (ntx_cap > NET_QSIZE) ntx_cap = NET_QSIZE;
    nrx_seen = ntx_seen = 0;
    nrx_free_n = ntx_free_n = 0;
    for (uint16_t i = 0; i < nrx_cap; i++) {
        nrx_free[nrx_free_n++] = (uint8_t)i;
        nrx_owner[i] = -1;
    }
    for (uint16_t i = 0; i < ntx_cap; i++) {
        ntx_free[ntx_free_n++] = (uint8_t)i;
        ntx_owner[i] = -1;
    }
    memset(net_rx_hdr, 0, sizeof(net_rx_hdr));
    memset(net_tx_hdr, 0, sizeof(net_tx_hdr));
    return true;
}

/* Program one packet chain on the given queue. Pair p already popped,
 * shadow slot s validated by the caller. is_rx selects direction. */
static void net_chain_program(int is_rx, uint16_t s, uint8_t p,
                              uintptr_t paddr, uint16_t len) {
    struct vring_desc *desc = is_rx ? nrx_desc : ntx_desc;
    struct vring_avail_q *avail = is_rx ? nrx_avail : ntx_avail;
    uint16_t ndesc = is_rx ? nrx_ndesc : ntx_ndesc;
    uint8_t (*hdr)[NET_HDR_LEN] = is_rx ? net_rx_hdr : net_tx_hdr;
    int *owner = is_rx ? nrx_owner : ntx_owner;
    (void)len;
    uint16_t d = (uint16_t)p * 2u;
    desc[d].addr = (uint64_t)(uintptr_t)&hdr[s][0];
    desc[d].len = NET_HDR_LEN;
    desc[d].flags = VRING_DESC_F_NEXT | (is_rx ? VRING_DESC_F_WRITE : 0u);
    desc[d].next = (uint16_t)(d + 1u);
    desc[d + 1].addr = (uint64_t)paddr;
    desc[d + 1].len = is_rx ? net_rxd[s].len : net_txd[s].len;
    desc[d + 1].flags = is_rx ? VRING_DESC_F_WRITE : 0u;
    desc[d + 1].next = 0;
    owner[p] = (int)s;
    vmm_fence();
    avail->ring[avail->idx % ndesc] = d;
    vmm_fence();
    avail->idx++;
    vmm_fence();
    vmm_notify(virtio_regs, is_rx ? 0u : 1u);
}

/* Drain one queue's used ring into shadow completions (bounded). */
static void net_drain_queue(int is_rx) {
    struct vring_used_q *used =
        (struct vring_used_q *)(is_rx ? nrx_used : ntx_used);
    uint16_t ndesc = is_rx ? nrx_ndesc : ntx_ndesc;
    uint16_t *seen = is_rx ? &nrx_seen : &ntx_seen;
    uint8_t *free = is_rx ? nrx_free : ntx_free;
    uint16_t *free_n = is_rx ? &nrx_free_n : &ntx_free_n;
    uint16_t cap = is_rx ? nrx_cap : ntx_cap;
    int *owner = is_rx ? nrx_owner : ntx_owner;
    net_desc_t *slots = is_rx ? net_rxd : net_txd;
    uint32_t n = 0;
    while (*seen != used->idx && n < NET_MAX_DRAIN) {
        struct vring_used_elem e = used->ring[*seen % ndesc];
        vmm_fence();
        uint32_t id = e.id;
        if (id < ndesc && (id % 2u) == 0u) {
            uint8_t p = (uint8_t)(id / 2u);
            if (p < cap) {
                int s = owner[p];
                if (s >= 0 && slots[s].in_use && !slots[s].done) {
                    if (is_rx) {
                        uint32_t paylen = e.len >= NET_HDR_LEN ?
                            e.len - NET_HDR_LEN : 0u;
                        if (paylen == 0 || paylen > slots[s].len) {
                            slots[s].failed = 1;
                            slots[s].len = 0;
                        } else {
                            slots[s].len = (uint16_t)paylen;
                        }
                        slots[s].done = 1;
                    } else {
                        slots[s].done = 1;
                    }
                    if (slots[s].done) {
                        owner[p] = -1;
                        if (*free_n < NET_QSIZE) free[(*free_n)++] = p;
                    }
                }
            }
        }
        (*seen)++;
        n++;
    }
}
#endif /* __riscv */

#endif /* DRIVERS_VNET_TRANSPORT_H */
