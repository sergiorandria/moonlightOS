/* userspace/net/v2_main.c - Net ELF (U-mode): firewall RX audit, virtio
 * STAGED: not in `all` or the initrd (see userspace/STAGING.md).
 * TX/RX, UDP datagrams and TCP sockets over one RPC endpoint.
 *
 * Freestanding rv64, V2 UABI only (ecalls 0..7, see kernel/kboot.c). Linked
 * at the frame-window base via userspace/v2_user.ld; entry is _v2_start
 * (net/net_start.S) which sets gp and calls net_main.
 *
 * Role: receive forwarded packets from the firewall (qube 4) and verify
 * byte integrity. Only one message is honored:
 *   T_FWD [6, slot, len, h] from sender_qube == FW_QUBE
 * with slot < NET_CAP_SLOTS and len <= 1514. The slot names the granted cap
 * in our own table (the firewall GRANTed it before announcing, and the kernel
 * picked the index with GRANT_ANY); we MAP it
 * at the scratch vpn, recompute qube_fnv1a over len bytes, and compare to
 * h. Mismatch: UNMAP + silent drop (no reply, no marker -- a corrupt or
 * raced announcement is indistinguishable from noise). Match: print
 * "NET: fwd ok", UNMAP, and SEND [T_DONE, slot, 0, 0] back to the
 * firewall, closing the audit trail. All other tags (including T_CALL,
 * T_DELIVER, stray T_DONE) are silently ignored: nothing ever waits on a
 * net reply, so no reply is ever sent.
 *
 * TX/link logic (Task 4) runs from this same loop; when the link is down it
 * keeps the audit fallback. All state is stack-local; string literals are
 * private rodata (U-mapped).
 *
 * Task 4 (RX + live markers): RX-from-wire reuses the two DMA frames --
 * queue 0 gets one 2-desc chain mirroring the TX layout (12B virtio-net
 * header @2048, 1514B packet buffer @2060). The service loop observes the
 * RX used ring every iteration (level check, not only on IRQ bits: a
 * completion that landed before the first V2_WAIT must still be seen),
 * copies the frame, and feeds net_stack_rx (Tasks 1-3 sources are
 * included single-TU below; they are libc-free). First validated UDP
 * prints "NET: rx ok" once. A Phase-1 live loopback echoes unicast-to-self
 * UDP back to its sender (ports swapped); the send resolves via ARP
 * lookup, else emits ONE request (42B padded to 60B on TX) and parks ONE
 * datagram until reply (sent) or 2s timeout (dropped) -- exactly once.
 * The loop waits with V2_WAIT, which wakes on NIC IRQ (bit 0x1) or queued
 * firewall messages (bit 0x10); the T_FWD audit block itself is unchanged.
 *
 * R1.4 (Task 1.11): both virtio-net queues (0 = RX, 1 = TX) are programmed by
 * the KERNEL through the validated DMA window (V2_INV_DMA_SUBMIT); this driver
 * only READS its transport page (probe + QUEUE_NUM_MAX) and polls its own used
 * rings. See the phase-2 note below for the ring layout and the
 * one-chain-in-flight rule.
 *
 * Socket RPC (net-sockets Task 2, spec Sec 2): tag-switched S_OPEN /
 * S_SEND / S_TRYRECV / S_RECV / S_CLOSE beside T_FWD on the same ep, with S_OK /
 * S_DATA / S_EMPTY / S_TIMEOUT / S_ERR replies via T_DONE-style rendezvous SENDs to
 * the kernel-stamped sender (QX gating is the kernel rendezvous gate, as
 * for T_FWD; unknown tags/senders drop silently). S_SEND is two phases:
 * [S_SEND, sock, ip, port] pins routing (single-flight pending), then a
 * literal [T_FWD, slot, len, h] from the same sender carries the granted
 * payload under the same MAP/verify discipline. S_TRYRECV stages
 * dequeued bytes into a PT_ALLOC'd reply frame granted to the client's
 * RSVP slot. No new threads/endpoints; all state stays stack-local.
 *
 * Boot DNS self-query (net-sockets Task 4): after "NET: tx ok" the
 * server resolves example.com via the gateway once (ephemeral socket,
 * rdtime TXID, ~2s self-polled wait with a wire-RX pump, TXID compared
 * before parsing) and prints "NET: dns <ip>" or "NET: dns err=<code>";
 * any failure falls through to the service loop, never parks.
 */
#include <stdint.h>

#include "../../kernel/qube.h"

/* Provided by userspace/v2_user.ld: the end of the linked image. Used to prove
 * the scratch/ring vpns sit above live code (see net_main). */
extern uint8_t _v2_end[];

/* Tasks 1-3 stack shared single-TU: net.elf builds from this file only
 * (userspace/Makefile build/net.elf), so include the libc-free sources
 * directly instead of linking. Parse views (eth/ip/udp/arp headers) are
 * stdint-only per the Task 4 brief's include rule; the two implementations
 * below use byte loops only, safe for the freestanding U-mode ELF. */
#include "arp_cache.c"
#include "stack.c"
/* Task 3 DNS codec, same single-TU pattern: query builder + first-A
 * parser, libc-free, safe for the freestanding U-mode ELF. */
#include "dns.c"
/* DHCP client codec, same single-TU pattern: DISCOVER/REQUEST builders
 * + OFFER/ACK parser with bounded option scan, libc-free. */
#include "dhcp.c"
/* Task 1 socket table, same single-TU pattern as the host suite
 * (tests/test_net_stack.c includes sock.c beside stack.c): owner is the
 * kernel-stamped sender tid, unforgable by clients. */
#include "sock.c"

/* Log policy: bring-up lines reach the boot terminal, per-packet trace does
 * not. Forward-declared sink first so the header can sit with the includes. */
static void u_puts(const char *s);
#include "services/u_log.h"

#define V2_PUTC 1
#define V2_SEND 3
#define V2_RECV 4
#define V2_INVOKE 7
#define V2_ASEND 8 /* fire-and-forget SEND: queue + return, never blocks (sys_asend) */

#define V2_YIELD 0
#define V2_PARK 2
#define V2_WAIT 6

#define V2_INV_GRANT 2
/* GRANT dst sentinel: the kernel picks the first free slot in the receiver's
 * table and returns it (mirrors kernel/kinternal.h). */
#define V2_GRANT_ANY 0xFFFFU
#define V2_INV_MAP 3
#define V2_INV_UNMAP 4
#define V2_INV_REVOKE 5
#define V2_INV_PT_FREE 19
#define V2_INV_PT_ALLOC 6
#define V2_INV_TIMEBASE 22 /* (): rdtime Hz (DTB-derived in kernel) */
/* V2_INV_DMA_SUBMIT (17) replaces the retired V2_INV_FRAME_PA (16): declared
 * with the R1.4 DMA-window constants below (no raw PA reaches this driver). */
#define T_FWD 6
#define T_DONE 7

/* Net socket RPC tags on ep 6 (spec Sec 2, above T_DONE):
 *   S_OPEN    [S_OPEN, kind, port, 0]  -> [S_OK, id, 0, 0] / [S_ERR, 0,0,0]
 *     (kind TCP binds one entry of the 4-entry per-socket TCB table, CLOSED until the SYN leg arms it;
 *     a second TCP open while the TCB is live answers S_ERR, never
 *     aliasing it)
 *   S_SEND    [S_SEND, sock, ip, port] -> [S_OK, 0,0,0] (routing phase only)
 *     then a literal [T_FWD, slot, len, h] payload announcement from the
 *     same sender ("announced like T_FWD": same MAP/verify discipline).
 *     The payload phase emits via net_stack_udp_send for UDP, or one
 *     in-order segment via the send seam for TCP when ESTABLISHED;
 *     a TCP payload on CLOSED/SYN_SENT answers S_ERR, never a frame.
 *   S_TRYRECV [S_TRYRECV, sock, 0, 0]  -> [S_DATA, len, slot, 0] (+ payload
 *     granted into the kernel-chosen slot, reported in word 2) / [S_EMPTY,
 *     0,0,0]. The
 *     dequeue is kind-aware: UDP sockets read the datagram carve, TCP
 *     sockets the stream queue demuxed by stack.c (cross-kind traffic
 *     stays invisible).
 *   S_RECV [S_RECV, sock, timeout_ticks, 0] -> immediate hit answers S_DATA
 *     at once (waiter never activates, either queue); a miss with timeout
 *     0 answers S_EMPTY (single no-wait check, never parks); a miss with
 *     timeout > 0 arms that socket's waiter and answers later -- S_DATA on
 *     arrival via fire-and-forget ASEND, S_TIMEOUT [S_TIMEOUT, sock, 0, 0]
 *     on rdtime expiry (waiter cleared exactly once, no double reply).
 *   S_CLOSE   [S_CLOSE, sock, 0, 0]    -> [S_OK, sock, 0, 0] / [S_ERR, 0,0,0]
 *     (also discards that socket's queued stream bytes, same drop-if).
 *   S_ABORT   [S_ABORT, sock, 0, 0]    -> [S_OK, sock, 0, 0] / [S_ERR, 0,0,0]
 *     (abortive close: park one header-only RST|ACK for a live TCP entry,
 *     transmit it, then release the entry and drop its queues. A caller
 *     whose protocol is already complete at the application layer - the
 *     browser after the tunnel's authenticated empty terminator - does not
 *     need the FIN handshake, and skipping it means the graceful close's
 *     2MSL TIME_WAIT does not hold a port and one of the four TCB slots
 *     between fetches.)
 * QX gate: the kernel rendezvous already required sender QX cross-qube
 * (same gate as T_FWD; a denied take fails the u_recv itself). The server
 * additionally honors only these known tags with full takes (n >= 4).
 * Unknown tags, short takes, and unowned sockets are silent drops, never
 * replies: a noise sender is owed nothing, and every u_send here blocks
 * until the peer RECVs, so replying to noise could wedge the server.
 * Every honored request gets exactly one reply; the requester is always
 * RECV-waiting per the client protocol. */
#define S_OPEN 8
#define S_SEND 9
#define S_TRYRECV 10
#define S_CLOSE 11
#define S_OK 12
#define S_DATA 13
#define S_EMPTY 14
#define S_ERR 15
#define S_RECV 16
#define S_TIMEOUT 17

/* Read-only link/address report (no frames, no state change):
 *   S_STATUS [S_STATUS, 0, 0, 0] -> [S_OK|S_ERR, ip, gw, dns]
 * A user-facing `net` applet renders these; S_ERR means the address state
 * is not initialised. Nothing is granted, so any same-qube client may ask. */
#define S_STATUS 18

/* One ICMP echo round-trip, executed by the NIC owner (the shell has no
 * device access, so it cannot build the frame itself):
 *   S_PING [S_PING, ip, seq, 0] -> [S_OK, rtt_ms, 0, 0] / [S_ERR, code, 0, 0]
 * The server picks the next hop from its ARP table (a peer with no entry of
 * its own is routed via the gateway), transmits one echo request, and pumps
 * its own RX ring for the reply with
 * the same ~2 s rdtime deadline as the boot probes. It never parks and
 * never drops the request silently: exactly one reply per honored call. */
#define S_PING 19

/* Client-driven active open (a real connect, so a client can use the socket):
 *   S_CONNECT [S_CONNECT, sock, ip, port] -> [S_OK, 0,0,0] / [S_ERR, code, 0,0]
 * The server resolves the next hop, emits the SYN through the socket's bind and
 * pumps its own RX ring until the SYN-ACK completes the handshake (~2 s
 * deadline), so S_OK means ESTABLISHED and S_SEND can follow immediately.
 * codes: 1 no next hop, 2 build/TX failure, 3 timeout, 4 refused (RST). */
#define S_CONNECT 20

/* Abortive close (see the tag block above): release a socket now with one
 * RST|ACK when it has a live TCP connection, skipping the FIN handshake.
 * codes: none - S_OK means the entry is free, S_ERR means the id is not
 * this sender's socket. */
#define S_ABORT 21

#define FW_QUBE 4

/* Cap-table capacity, mirrored from kernel/caps.h: a payload announcement
 * names the slot its grant landed in, and that index is bounded by this. */
#define NET_CAP_SLOTS 64
/* Scratch vpn for MAP-of-granted-frame traffic. It must sit ABOVE both the
 * ELF image and the two DMA frames: this ELF's loadable image is ~16 pages
 * (text 40 KB + rodata/data/bss), TX lives at vpn 16 and RX at vpn 17, so 18
 * is the first free page. The old value (8) predated the stack/socket code
 * and would have mapped over .text. net_main re-checks the image bound at
 * run time (`NET: image overflow`) so image growth fails closed instead of
 * silently corrupting the scratch map. */
#define NET_SCRATCH_MAP_VPN 22

/* Frame-window base (kernel/ipc.h V2_U_FRAME_BASE): vpn N maps VA
 * base + N*4096. */
#define NET_U_FRAME_BASE 0x80800000UL
#define NET_SCRATCH_VA (NET_U_FRAME_BASE + (NET_SCRATCH_MAP_VPN * 4096UL))

/* Wire bound: max Ethernet frame, matches fw.h FW_PKT_MAX. */
#define NET_PKT_MAX 1514UL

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

#include "v2_main_io.h"
#include "v2_main_link.h"
#include "v2_main_boot_dns.h"
#include "v2_main_boot_dhcp.h"
#include "v2_main_diag.h"
#include "v2_main_phase2.h"

void net_main(void)
{
    struct net_wire wire;
    uint8_t rxcopy[NET_PKT_MAX];        /* RX frame copy (max 1514B wire frame) */
    uint8_t park_pay[NET_UDP_PARK_PAY]; /* parked payload: persists across iterations */
    uint32_t park_ip;
    uint16_t park_dport;
    uint16_t park_sport;
    unsigned long park_len;
    uint64_t park_t0;
    int park_valid;
    uint16_t rx_seen;
    int rx_ok_done;
    int pend_valid;         /* S_SEND routing phase outstanding */
    unsigned long pend_snd; /* ... from this kernel-stamped sender */
    int pend_sock;          /* ... for this socket */
    uint32_t pend_ip;       /* ... to this destination */
    uint16_t pend_port;
    uint64_t pend_t0; /* ... armed at S_SEND accept; ~2s expiry, same timebase */
    long reply_slot;  /* PT_ALLOC'd S_DATA reply frame (-1 when none) */

    /* The scratch vpn must sit above the linked image: MAPping a granted frame
     * over .text would replace live code with attacker-supplied bytes. The
     * linker provides _v2_end, so a grown image fails closed here instead of
     * silently corrupting the mapping. */
    /* Scale the model's 10 MHz-domain ages to this timebase (60 s). */
    net_arp_set_timeout_ticks(NET_ARP_TIMEOUT_SEC * net_tick_hz());
    if ((unsigned long)_v2_end > NET_TX_VA)
    {
        u_puts("NET: image overflow\n");
        u_park();
    }

    u_puts("NET: up\n");
    /* Boot-once stack init: reseeds the ARP table (gateway) and flushes
     * the datagram queue. Called exactly once, never per-frame. */
    net_stack_init();
    net_phase2(&wire);

    /* Task 4 boot self-query: one example.com A query to the gateway
     * after "NET: tx ok", rdtime TXID, ~2s self-polled wait. Prints
     * "NET: dns <ip>" or "NET: dns err=<code>"; never parks (falls
     * through to the service loop). rxcopy doubles as scratch (query
     * staging, frame copy, reply buffer, all sequential). */
    rx_seen = 0;
    rx_ok_done = 0;
    /* DHCP first: it may re-point NET_IP_SELF/GW/DNS for everything
     * below (DNS server, ping target, echo self-check all read the
     * live globals). Fallback keeps the hardcoded SLIRP values. */
    net_boot_dhcp(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);
    net_boot_resolve_gw(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);
    net_boot_dns(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);
    net_boot_ping(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);
    net_boot_tcp(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done);

    park_valid = 0;
    park_ip = 0;
    park_dport = 0;
    park_sport = 0;
    park_len = 0;
    park_t0 = 0;
    pend_valid = 0;
    pend_snd = 0;
    pend_sock = 0;
    pend_ip = 0;
    pend_port = 0;
    pend_t0 = 0;
    reply_slot = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    /* PT_ALLOC failure (~impossible: pool-sized): TRYRECV hits answer
     * S_ERR below; the server otherwise runs. The reply frame is never
     * persistently mapped (transient scratch MAP per hit) and never
     * revoked; grants copy the cap, the frame itself persists. */

    for (;;)
    {                         /* bound: inf - service loop */
        long bits = u_wait(); /* wakes on NIC IRQ (0x1), queued message (0x10),
                                 or the 1 Hz tick (0x20: timers/sweep only) */
        uint64_t now = u_rdtime();

        /* ARP-table expiry runs on the same timebase as the IRQ timeout. */
        net_arp_tick(now);

        /* Parked-send timeout: drop exactly once. (The ARP-learn path
         * below sends exactly once; park_valid clears in exactly one of
         * the two places per parked datagram.) */
        if (park_valid && now - park_t0 > (uint64_t)NET_IRQ_TIMEOUT_TICKS)
            park_valid = 0;

        /* S_SEND routing-phase timeout: a payload announcement that never
         * arrives must not wedge later senders (single-flight pending).
         * Same ~2s timebase as the parked datagram above. */
        if (pend_valid && now - pend_t0 > (uint64_t)NET_IRQ_TIMEOUT_TICKS)
            pend_valid = 0;

        /* TCP retransmit (slice Sec 2, RFC 793 section 3.7): per-entry due
         * check over all 4 table entries (Task 2 multi-TCB: 4 x the old
         * bounded cost, so a second entry's expiry never strands while
         * the first holds), on the same pass that pumps RX below. A
         * resend transmits that entry's parked bytes verbatim; exhaustion
         * parks an RST|ACK, aborts that entry's TCB to CLOSED, and wakes
         * that entry's armed waiter once with S_ERR via ASEND (the poll
         * already cleared it, so this fires exactly once; the socket stays
         * open for an explicit close). The wake gates on the aborting
         * entry's own socket (a first-entry check would drop a later
         * entry's wake). A TIME_WAIT linger expires silently here (no
         * frame, no wake: the port frees for rebind). Arming happens on the TX passes
         * above, never here, so resends never reset the retry budget. */
        {
            int rs;
            for (rs = 0; rs < NET_TCP_MAX; rs++) /* bound: 4 */
            {
                int rsid = net_sock_tcp_slot_sid(rs);
                unsigned r_owner = 0;
                int r_wait = 0;
                int trc;
                unsigned long rlen = 0;
                const uint8_t *rtx;
                if (rsid < 0)
                    continue;
                trc = net_sock_tcp_retry_poll_one(rsid, now, (uint64_t)NET_IRQ_TIMEOUT_TICKS, &r_owner, &r_wait);
                if (trc != 1 && trc != 2)
                    continue;
                rtx = net_sock_tcp_tx_for(rsid, &rlen);
                if (rtx && rlen >= 14u && rlen <= (unsigned long)NET_PKT_MAX)
                    (void)net_tx_frame(&wire, rtx, rlen);
                if (trc == 2 && r_wait)
                {
                    if (net_owner_live((long)rsid, r_owner))
                        net_wake_reply((unsigned long)r_owner, (uint64_t)S_ERR, 0);
                }
            }
        }

        /* Queued firewall message. V2_WAIT reports 0x10 without consuming,
         * so this u_recv takes without blocking. The T_FWD audit logic is
         * the unchanged phase-1 block, only nested under the bit (early
         * drops fold into the nesting instead of continue, so the RX drain
         * below still runs every iteration). */
        if (bits & NET_MSG_BIT)
        {
            uint64_t buf[4];
            unsigned long snd = 0;
            unsigned long sqb = 0;
            unsigned long ovf = 0;
            long n = u_recv(6, buf, 4, &snd, &sqb, &ovf);

            /* Tag demultiplex beside T_FWD. Only a full T_FWD from the
             * firewall qube enters the audit block below (byte-unchanged);
             * S_OPEN/S_SEND/S_TRYRECV/S_RECV/S_CLOSE chain after it. Everything
             * else (short takes, unknown tags, unprivileged senders) is a
             * silent drop: no reply is ever sent. */
            if (n >= 4 && (unsigned long)buf[0] == (unsigned long)T_FWD && sqb == (unsigned long)FW_QUBE)
            {
                unsigned long slot = (unsigned long)buf[1];
                unsigned long len = (unsigned long)buf[2];
                uint64_t h = buf[3];
                const uint8_t *pkt;
                uint64_t done[4];
                if (slot < (unsigned long)NET_CAP_SLOTS && len >= 1 && len <= (unsigned long)NET_PKT_MAX)
                {
                    /* Live-grant check: INVALID means no granted cap behind the
                     * announcement (grant-without-announcement race) -> drop. */
                    if (u_invoke(V2_INV_MAP, (long)slot, (long)NET_SCRATCH_MAP_VPN, 0) == 0)
                    {
                        pkt = (const uint8_t *)NET_SCRATCH_VA;
                        if (qube_fnv1a(pkt, len) != h)
                        {
                            net_in_slot_done(slot);
                            /* corrupt/raced bytes: UNMAP + silent drop */
                        }
                        else
                        {
                            u_log_dbg("NET: fwd ok\n");
                            net_in_slot_done(slot);
                            done[0] = (uint64_t)T_DONE;
                            done[1] = (uint64_t)slot;
                            done[2] = 0;
                            done[3] = 0;
                            /* Completion handoff: blocks until the firewall RECVs.
                             * Cross-qube gate needs our QX (Step-5 boot grant); without
                             * it SEND fails INVALID here, fail closed, loop continues. */
                            u_send(5, done, 4);
                        }
                    }
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)T_FWD && sqb != (unsigned long)FW_QUBE &&
                     pend_valid && snd == pend_snd)
            {
                /* S_SEND payload phase: a literal T_FWD announcement
                 * [slot, len, h] from the phase-1 sender ("announced like
                 * T_FWD": same MAP/verify discipline). Firewall T_FWDs can
                 * never land here (first branch + sqb guard); replying is
                 * safe because the phase-1 S_OK promised exactly one
                 * completion reply to this waiter. Anything else shaped
                 * like T_FWD (no pending, other sender) falls through to
                 * the silent drop. */
                unsigned long slot = (unsigned long)buf[1];
                unsigned long len = (unsigned long)buf[2];
                uint64_t h = buf[3];
                int sid = pend_sock;
                uint32_t dip = pend_ip;
                uint16_t dport = pend_port;
                uint16_t sport;
                const uint8_t *pay;
                unsigned long flen = 0;
                int rc;
                pend_valid = 0; /* consume exactly once, before any TX */
                if (!net_sock_owned((long)sid, snd))
                {
                    /* Socket closed or reowned between phases: error,
                     * no cap touched. */
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else if (len < 1 || len > (unsigned long)NET_UDP_PARK_PAY)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else if (u_invoke(V2_INV_MAP, (long)slot, (long)NET_SCRATCH_MAP_VPN, 0) != 0)
                {
                    /* No granted cap behind the announcement (same race
                     * the T_FWD INVALID check drops); here the sender
                     * waits, so answer instead of dropping. */
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    pay = (const uint8_t *)NET_SCRATCH_VA;
                    if (qube_fnv1a(pay, len) != h)
                    {
                        net_in_slot_done(slot);
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    }
                    else if (net_socks[sid].kind == (uint8_t)NET_SOCK_TCP)
                    {
                        /* TCP send seam: the peer is fixed at SYN time, so
                         * the routing phase's ip/port are ignored. The
                         * seam gates ESTABLISHED + MSS 536 + stop-and-wait
                         * (a retry-armed TCB rejects the second send) and
                         * parks one in-order segment; anything else answers
                         * S_ERR with no frame. Runs pre-unmap (pay is mapped). */
                        const uint8_t *txp;
                        unsigned long k;
                        rc = net_sock_send(sid, pay, len);
                        net_in_slot_done(slot);
                        if (rc < 0)
                        {
                            net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                        }
                        else
                        {
                            /* Arm the retry deadline (slice Sec 2): the seam
                             * just parked a fresh in-order segment with a
                             * cleared budget, so the per-pass poll below
                             * resends it verbatim past the deadline until
                             * a covering ACK disarms (same pass) or the
                             * 5th expiry RST-aborts. Arms even when the TX
                             * below misses: the parked frame is what the
                             * poll resends. */
                            (void)net_sock_tcp_retry_arm(sid, now, (uint64_t)NET_IRQ_TIMEOUT_TICKS);
                            txp = net_sock_tcp_tx_for(sid, &flen);
                            if (!txp || flen == 0 || flen > (unsigned long)NET_PKT_MAX)
                            {
                                net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                            }
                            else
                            {
                                for (k = 0; k < flen; k++) /* bound: 1514 */
                                    (wire.txf + NET_TX_PAY_OFF)[k] = txp[k];
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen);
                                net_rpc_reply(snd, (uint64_t)S_OK, 0);
                            }
                        }
                    }
                    else
                    {
                        sport = net_socks[sid].port;
                        rc = net_stack_udp_send(dip, dport, sport, pay, len, wire.txf + NET_TX_PAY_OFF, &flen);
                        net_in_slot_done(slot);
                        if (rc != 0)
                        {
                            /* ARP miss (-1) or oversize (-2, unreachable
                             * by the len bound): fail closed, no park --
                             * the single park slot belongs to the RX
                             * loopback path below, never to RPC. */
                            net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                        }
                        else
                        {
                            /* TX-completion timeout stays silent
                             * (loopback precedent); acceptance is the
                             * reply. */
                            (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen);
                            net_rpc_reply(snd, (uint64_t)S_OK, 0);
                        }
                    }
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_STATUS)
            {
                /* S_STATUS: read-only address report for a user-facing client.
                 * No frames, no state change, so any same-qube caller may ask;
                 * S_ERR means the address state was never initialised (the
                 * link never came up and the boot probe parked). */
                if (NET_IP_SELF == 0u)
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                else
                {
                    uint64_t st[4];
                    st[0] = (uint64_t)S_OK;
                    st[1] = (uint64_t)NET_IP_SELF;
                    st[2] = (uint64_t)NET_IP_GW;
                    st[3] = (uint64_t)NET_IP_DNS;
                    u_send(snd, st, 4);
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_PING)
            {
                /* S_PING [S_PING, ip, seq, 0]: one echo round-trip executed
                 * here, because a client compartment has no NIC access. The
                 * handler blocks for at most the shared ~2 s deadline while it
                 * pumps its own RX ring (other queued traffic waits; the
                 * server stays single-threaded by design). One reply per
                 * honored call: S_OK + rtt in milliseconds, or S_ERR + a
                 * distinct code (1 no route, 2 build/tx, 3 timeout) so the
                 * client can print a real reason instead of guessing. */
                uint64_t ipw = buf[1];
                uint64_t seqw = buf[2];
                unsigned long ms = 0;
                int prc;
                if ((ipw >> 32) != 0 || (uint32_t)ipw == 0 || (seqw >> 16) != 0)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 2);
                }
                else
                {
                    prc = net_ping_once(&wire, rxcopy, sizeof(rxcopy), &rx_seen, &rx_ok_done, (uint32_t)ipw,
                                        (uint16_t)seqw, &ms);
                    if (prc == 0)
                        net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)ms);
                    else
                        net_rpc_reply(snd, (uint64_t)S_ERR, (uint64_t)(0 - prc));
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_CONNECT)
            {
                /* S_CONNECT [S_CONNECT, sock, ip, port]: the active open.
                 * Ownership + shape are checked before anything touches the
                 * wire; the handshake itself runs in the server (only the NIC
                 * owner can pump the ring), and S_OK means ESTABLISHED, so the
                 * client's next S_SEND has a live TCB. A refused port leaves
                 * the TCB CLOSED and the client closes the socket. */
                long sid = (long)buf[1];
                uint64_t ipw = buf[2];
                uint64_t ptw = buf[3];
                if (!net_sock_owned(sid, snd) || (ipw >> 32) != 0 || (uint32_t)ipw == 0 || (ptw >> 16) != 0 ||
                    (uint16_t)ptw == 0 || net_socks[(int)sid].kind != (uint8_t)NET_SOCK_TCP)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    int crc = net_tcp_connect_once(&wire, (int)sid, rxcopy, sizeof(rxcopy), &rx_seen,
                                                   (uint32_t)ipw, (uint16_t)ptw);
                    if (crc == 0)
                        net_rpc_reply(snd, (uint64_t)S_OK, 0);
                    else
                        net_rpc_reply(snd, (uint64_t)S_ERR, (uint64_t)(0 - crc));
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_OPEN)
            {
                /* S_OPEN [S_OPEN, kind, port, 0]: UDP or TCP table entry;
                 * duplicate bind and a full fair-share pool fail via
                 * error reply, never a wedge. A TCP open binds the
                 * one table entry (CLOSED until the SYN leg arms it); a
                 * second TCP open while the TCB is live fails closed.
                 * Owner is the kernel-stamped sender tid. */
                uint64_t kind = buf[1];
                uint64_t portw = buf[2];
                int id;
                if ((kind != (uint64_t)NET_SOCK_UDP && kind != (uint64_t)NET_SOCK_TCP) || (portw >> 16) != 0)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    id = net_sock_open((unsigned)kind, (uint16_t)portw, (unsigned)snd);
                    if (id < 0)
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    else
                        net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)id);
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_SEND)
            {
                /* S_SEND routing phase [S_SEND, sock, ip, port]: validate
                 * ownership now; the payload follows as a T_FWD
                 * announcement (branch above). Exactly one reply. A
                 * single-flight pending held by another sender is kept;
                 * the newcomer gets S_ERR and sends no payload. */
                long sid = (long)buf[1];
                uint64_t ipw = buf[2];
                uint64_t ptw = buf[3];
                if (!net_sock_owned(sid, snd) || (ipw >> 32) != 0 || (uint32_t)ipw == 0 || (ptw >> 16) != 0 ||
                    (uint16_t)ptw == 0)
                {
                    /* Unknown/foreign socket or malformed route: error,
                     * pending untouched, never a wedge. */
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else if (pend_valid && pend_snd != snd)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    pend_valid = 1;
                    pend_snd = snd;
                    pend_sock = (int)sid;
                    pend_ip = (uint32_t)ipw;
                    pend_port = (uint16_t)ptw;
                    pend_t0 = now;
                    net_rpc_reply(snd, (uint64_t)S_OK, 0);
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_TRYRECV)
            {
                /* S_TRYRECV [S_TRYRECV, sock, 0, 0]: only the owner's own
                 * socket drains, via its bound port (per-socket carve:
                 * foreign datagrams are invisible here). Hit: dequeue into
                 * rxcopy (free for reuse here: the RX block below runs
                 * later in the iteration), stage into the reply frame,
                 * grant it to the client's RSVP slot, answer S_DATA. Miss:
                 * S_EMPTY, no grant touched. The source address has no
                 * room in [S_DATA, len, 0, 0] and is dropped (single-peer
                 * DNS needs none). */
                long sid = (long)buf[1];
                if (!net_sock_owned(sid, snd))
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else if (reply_slot < 0)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    int trunc = 0;
                    long ngot;
                    /* Kind-aware dequeue (Task 3 demux): TCP sockets
                     * read the stream queue, UDP the datagram carve. */
                    if (net_socks[(int)sid].kind == (uint8_t)NET_SOCK_TCP)
                        ngot = net_tcp_recv_from(net_socks[(int)sid].port, rxcopy, sizeof(rxcopy), 0, 0, &trunc);
                    else
                        ngot = net_udp_recv_from(net_socks[(int)sid].port, rxcopy, sizeof(rxcopy), 0, 0, &trunc);
                    if (ngot == -(NET_ERR_EMPTY))
                    {
                        net_rpc_reply(snd, (uint64_t)S_EMPTY, 0);
                    }
                    else if (ngot < 0 || trunc)
                    {
                        /* TRUNC is unreachable (1514 cap > 1472 max);
                         * defensive error. */
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    }
                    else if (net_sdata_send(snd, reply_slot, rxcopy, (unsigned long)ngot, 0) != 0)
                    {
                        /* MAP failure (~impossible: our own frame) or
                         * client RSVP slot occupied (protocol violation:
                         * datagram already dequeued, dropped fail-closed). */
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    }
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_RECV)
            {
                /* S_RECV [S_RECV, sock, timeout_ticks, 0]: blocking recv.
                 * Owner-checked like TRYRECV. Immediate hit (a datagram
                 * already queued for the socket's bound port) answers
                 * S_DATA at once via rendezvous, waiter never activates.
                 * Miss with timeout 0 is a single no-wait check (S_EMPTY,
                 * never parks). Miss with timeout > 0 arms that socket's
                 * waiter (replacing any prior one) and answers later:
                 * the per-pass match below ASENDs S_DATA on arrival, the
                 * expiry sweep ASENDs S_TIMEOUT. No reply is sent at arm
                 * time: the requester stays RECV-blocked for it. */
                long sid = (long)buf[1];
                uint64_t to = buf[2];
                if (!net_sock_owned(sid, snd))
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else if (reply_slot < 0)
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    int trunc = 0;
                    long ngot;
                    /* Kind-aware immediate hit (Task 3 demux): TCP
                     * sockets poll the stream queue, UDP the carve. */
                    if (net_socks[(int)sid].kind == (uint8_t)NET_SOCK_TCP)
                        ngot = net_tcp_recv_from(net_socks[(int)sid].port, rxcopy, sizeof(rxcopy), 0, 0, &trunc);
                    else
                        ngot = net_udp_recv_from(net_socks[(int)sid].port, rxcopy, sizeof(rxcopy), 0, 0, &trunc);
                    if (ngot == -(NET_ERR_EMPTY))
                    {
                        struct net_tcp_conn *tw = net_sock_tcp((int)sid);
                        if (tw && tw->state == NET_TCP_TIME_WAIT)
                        {
                            /* Linger (spec Sec 2): waiters never arm in
                             * TIME_WAIT; a drained S_RECV answers S_EMPTY. */
                            net_rpc_reply(snd, (uint64_t)S_EMPTY, 0);
                        }
                        else if (to == 0)
                        {
                            net_rpc_reply(snd, (uint64_t)S_EMPTY, 0);
                        }
                        else if (net_waiter_arm((int)sid, (unsigned)snd, now, to) == 0)
                        {
                            /* Parked: no reply yet (S_DATA/S_TIMEOUT
                             * later). */
                        }
                        else
                        {
                            /* Unreachable (ownership just checked);
                             * defensive error. */
                            net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                        }
                    }
                    else if (ngot < 0 || trunc)
                    {
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    }
                    else if (net_sdata_send(snd, reply_slot, rxcopy, (unsigned long)ngot, 0) != 0)
                    {
                        net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                    }
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_CLOSE)
            {
                /* S_CLOSE [S_CLOSE, sock, 0, 0]: four legs. A TCP socket
                 * in ESTABLISHED closes gracefully (one FIN, FIN_WAIT held,
                 * socket stays open for the RX-leg peer-ACK close); in
                 * CLOSE_WAIT it closes passively (one FIN|ACK, LAST_ACK
                 * held, queued stream bytes still drainable). A TCP
                 * socket already in FIN_WAIT or LAST_ACK answers S_OK
                 * idempotently (no second FIN). Anything else (UDP,
                 * SYN_SENT/CLOSED TCP) takes the abort release: disarm the
                 * socket's waiter, free the entry, and discard only that
                 * socket's queued datagrams / stream bytes (bound-port
                 * drop-if on both queues) so the fair-share pool slot
                 * returns; other sockets' traffic is untouched. */
                long sid = (long)buf[1];
                if (!net_sock_owned(sid, snd))
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    struct net_tcp_conn *ct = net_sock_tcp((int)sid);
                    if (net_socks[(int)sid].kind == (uint8_t)NET_SOCK_TCP && ct != 0 &&
                        (ct->state == NET_TCP_ESTABLISHED || ct->state == NET_TCP_CLOSE_WAIT))
                    {
                        /* Graceful close (slice Sec 2: active on
                         * ESTABLISHED, passive on CLOSE_WAIT): the socket
                         * stays open, so no queue is drained and the waiter
                         * is untouched. A parked unacked segment still owns
                         * the entry's TX slot (fin_close rejects while the
                         * retry is armed), as does an ARP miss: both answer
                         * S_ERR with the connection untouched. Otherwise
                         * the parked FIN transmits now and the retry arms,
                         * mirroring the S_SEND TCP leg above. */
                        const uint8_t *txp;
                        unsigned long flen = 0;
                        unsigned long k;
                        if (net_sock_fin_close((int)sid) != 0)
                        {
                            net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                        }
                        else
                        {
                            (void)net_sock_tcp_retry_arm((int)sid, now, (uint64_t)NET_IRQ_TIMEOUT_TICKS);
                            txp = net_sock_tcp_tx_for((int)sid, &flen);
                            if (txp && flen >= 14u && flen <= (unsigned long)NET_PKT_MAX)
                            {
                                for (k = 0; k < flen; k++) /* bound: 1514 */
                                    (wire.txf + NET_TX_PAY_OFF)[k] = txp[k];
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen);
                            }
                            net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)sid);
                        }
                    }
                    else if (net_socks[(int)sid].kind == (uint8_t)NET_SOCK_TCP && ct != 0 &&
                             (ct->state == NET_TCP_FIN_WAIT || ct->state == NET_TCP_LAST_ACK))
                    {
                        /* Idempotent close: already FIN_WAIT/LAST_ACK (a
                         * FIN is in flight or the peer-ACK race is
                         * settling); a repeat S_CLOSE emits no second FIN
                         * and changes nothing. */
                        net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)sid);
                    }
                    else
                    {
                        unsigned kkind = net_socks[(int)sid].kind;
                        net_drop_port = net_socks[(int)sid].port; /* before close zeroes it */
                        net_waiter_clear((int)sid);
                        net_sock_close((int)sid);
                        if (kkind == (unsigned)NET_SOCK_TCP)
                            net_tcp_drop_if(net_drop_port_eq);
                        else
                            net_udp_drop_if(net_drop_port_eq);
                        net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)sid);
                    }
                }
            }
            else if (n >= 4 && (unsigned long)buf[0] == (unsigned long)S_ABORT)
            {
                /* S_ABORT [S_ABORT, sock, 0, 0]: abortive close. Exactly
                 * one reply, like every honored tag. The RST is parked and
                 * transmitted BEFORE the entry is released, so the frame is
                 * still addressable through the socket's TX slot; a socket
                 * with no live connection (UDP, CLOSED) simply skips it and
                 * is still released. */
                long sid = (long)buf[1];
                if (!net_sock_owned(sid, snd))
                {
                    net_rpc_reply(snd, (uint64_t)S_ERR, 0);
                }
                else
                {
                    unsigned kkind = net_socks[(int)sid].kind;
                    const uint8_t *txp;
                    unsigned long flen = 0;
                    unsigned long k;
                    if (net_sock_abort((int)sid) == 0)
                    {
                        txp = net_sock_tcp_tx_for((int)sid, &flen);
                        if (txp && flen >= 14u && flen <= (unsigned long)NET_PKT_MAX)
                        {
                            for (k = 0; k < flen; k++) /* bound: 1514 */
                                (wire.txf + NET_TX_PAY_OFF)[k] = txp[k];
                            (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen);
                        }
                    }
                    net_drop_port = net_socks[(int)sid].port; /* before close zeroes it */
                    net_waiter_clear((int)sid);
                    net_sock_close((int)sid);
                    if (kkind == (unsigned)NET_SOCK_TCP)
                        net_tcp_drop_if(net_drop_port_eq);
                    else
                        net_udp_drop_if(net_drop_port_eq);
                    net_rpc_reply(snd, (uint64_t)S_OK, (uint64_t)sid);
                }
            }
            /* else: unknown tag/sender or short take: silent drop. */
        }

        /* Wire RX: level-check the RX used ring every iteration (not only
         * when an IRQ bit is set: a completion that landed before this
         * loop's first V2_WAIT must still be observed). Completions are
         * counted, not edge-compared: completion i lands at ring[i % qnum]
         * with used len = 12 (virtio header) + pktlen, packet bytes at
         * rxf+2060. Each completion re-posts the single RX chain (the window
         * keeps one chain in flight). */
        if (wire.rxu->idx != rx_seen)
        {
            unsigned long wlen = (unsigned long)wire.rxu->ring[rx_seen % wire.rx_qnum].len;
            uint32_t isr;
            net_fence(); /* acquire: DMA bytes land before the idx bump */
            rx_seen++;   /* consume one completion (wrap-safe uint16_t count) */
            /* Ack the device latch on every RX observation, even drops:
             * pure-RX iterations (foreign/broadcast, non-UDP, invalid
             * wlen) must not leave ISTATUS asserted or the device may
             * suppress further interrupts. */
            isr = net_r(wire.regs, NET_R_ISTATUS);
            if (isr)
                net_w(wire.regs, NET_R_IACK, isr);
            net_fence();
            if (wlen >= (unsigned long)NET_VIRTIO_HDR + 14u &&
                wlen <= (unsigned long)NET_VIRTIO_HDR + (unsigned long)NET_PKT_MAX)
            {
                unsigned long pktlen = wlen - (unsigned long)NET_VIRTIO_HDR;
                unsigned long i;
                int cls;
                for (i = 0; i < pktlen; i++) /* bound: 1514 */
                    rxcopy[i] = wire.rxf[NET_RX_PAY_OFF + i];
                cls = net_stack_rx(rxcopy, pktlen);
                if (cls == NET_CLASS_UDP)
                {
                    /* Live-wire proof: first validated UDP only. */
                    if (!rx_ok_done)
                    {
                        u_puts("NET: rx ok\n");
                        rx_ok_done = 1;
                    }
                    /* Phase-1 live loopback: echo the datagram to its
                     * sender with ports swapped, exercising the UDP send
                     * path on live traffic. Reflected only when addressed
                     * to us (never broadcast/foreign floods). Per-socket
                     * carve: unbound-port datagrams are purged by the same
                     * demux gate above (never park, never echo); the echo
                     * below reads only this frame's bound socket slot via
                     * recv_from. A waiter armed on that port wins the new
                     * arrival (S_DATA via ASEND, waiter cleared); the echo
                     * takes only the leftover. rxcopy is free for reuse as
                     * the dequeue buffer (classification is done). */
                    {
                        uint32_t sip = 0;
                        uint16_t sport = 0;
                        uint16_t local = 0;
                        unsigned ihl;
                        uint32_t dip;
                        int trunc = 0;
                        int ngot;
                        int consumed = 0; /* waiter took this arrival: skip echo */
                        unsigned long flen = 0;
                        int rc;
                        ihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                        dip = (uint32_t)(((uint32_t)rxcopy[30] << 24) | ((uint32_t)rxcopy[31] << 16) |
                                         ((uint32_t)rxcopy[32] << 8) | (uint32_t)rxcopy[33]);
                        /* N1 gate: purge unbound-port datagrams dropped by
                         * the demux (no socket bound there). Port/addr
                         * views are captured before any dequeue overwrites
                         * rxcopy with the payload. */
                        net_udp_drop_if(net_port_unbound);
                        if (ihl >= 20u)
                            local = (uint16_t)(((unsigned)rxcopy[14 + ihl + 2] << 8) | (unsigned)rxcopy[14 + ihl + 3]);
                        /* Waiter match for the new arrival (design Sec 2):
                         * an armed waiter on this frame's port consumes
                         * exactly one queued datagram and is cleared, so a
                         * late duplicate can never double-reply. Stale
                         * waiter (socket closed or re-owned since the arm)
                         * is cleared with the datagram dropped, never
                         * SENDing. Reply path is ASEND: even a vanished
                         * owner cannot wedge the loop. */
                        if (ihl >= 20u)
                        {
                            unsigned wowner = 0;
                            int wsid = net_waiter_match_kind(local, (unsigned)NET_SOCK_UDP, &wowner);
                            if (wsid >= 0)
                            {
                                if (!net_owner_live((long)wsid, wowner))
                                {
                                    net_waiter_clear(wsid);
                                }
                                else
                                {
                                    int wtrunc = 0;
                                    long wgot;
                                    wgot = net_udp_recv_from(local, rxcopy, sizeof(rxcopy), 0, 0, &wtrunc);
                                    if (wgot == -(NET_ERR_EMPTY))
                                    {
                                        /* Lost race (queue full dropped the
                                         * arrival, or a poller took it):
                                         * waiter stays armed for the next
                                         * arrival; echo still skipped this
                                         * pass so nothing is misdelivered. */
                                        consumed = 1;
                                    }
                                    else if (wgot >= 0 && !wtrunc)
                                    {
                                        net_waiter_clear(wsid);
                                        consumed = 1;
                                        if (net_sdata_send((unsigned long)wowner, reply_slot, rxcopy,
                                                           (unsigned long)wgot, 1) != 0)
                                        {
                                            /* MAP failure (~impossible) or
                                             * RSVP occupied: datagram
                                             * already dequeued, dropped
                                             * fail-closed; tell the waiter
                                             * without blocking. */
                                            net_wake_reply((unsigned long)wowner, (uint64_t)S_ERR, 0);
                                        }
                                    }
                                    else
                                    {
                                        /* TRUNC unreachable (1514 cap >
                                         * 1472 max); waiter already
                                         * cleared, datagram dropped,
                                         * echo skipped. */
                                        net_waiter_clear(wsid);
                                        consumed = 1;
                                    }
                                }
                            }
                        }
                        if (!consumed)
                            ngot = net_udp_recv_from(local, rxcopy, sizeof(rxcopy), &sip, &sport, &trunc);
                        else
                        {
                            ngot = -(NET_ERR_EMPTY);
                            trunc = 0;
                        }
                        if (ihl >= 20u && dip == NET_IP_SELF && ngot >= 0 && !trunc)
                        {
                            rc = net_stack_udp_send(sip, sport, local, rxcopy, (unsigned long)ngot,
                                                    wire.txf + NET_TX_PAY_OFF, &flen);
                            if (rc == 0)
                            {
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen);
                            }
                            else if (rc == -1 && !park_valid)
                            {
                                /* ARP miss with a free park slot: emit
                                 * ONE request, park ONE datagram. While
                                 * parked, further misses drop newest
                                 * (same discipline as the RX queue). */
                                unsigned long k;
                                for (k = 0; k < (unsigned long)ngot; k++) /* bound: 1472 */
                                    park_pay[k] = rxcopy[k];
                                park_ip = sip;
                                park_dport = sport;
                                park_sport = local;
                                park_len = (unsigned long)ngot;
                                park_t0 = now;
                                park_valid = 1;
                                if (net_arp_build_request(sip, wire.txf + NET_TX_PAY_OFF) != (int)NET_ARP_FRAME_LEN)
                                    park_valid = 0; /* build failed: drop at once */
                                else
                                    (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF,
                                                       (unsigned long)NET_ARP_FRAME_LEN);
                            }
                            /* rc == -2 is impossible (ngot <= 1472);
                             * occupied park: drop newest, silent. */
                        }
                    }
                }
                else if (cls == NET_CLASS_ICMP)
                {
                    /* Answer echo requests for our IP (reply built from
                     * the copied request; checksums recomputed). */
                    unsigned long replen = 0;
                    if (net_stack_icmp_reply(rxcopy, pktlen, wire.txf + NET_TX_PAY_OFF, &replen) == 0)
                        (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, replen);
                }
                else if (cls == NET_CLASS_TCP)
                {
                    /* Per-entry feed (multi-TCB Task 3 demux): net_stack_rx above
                     * already classified + demuxed by dport -- unbound
                     * ports never queue (silent drop), in-order
                     * ESTABLISHED data is queued with an ACK parked, and
                     * OOO/duplicates park a duplicate ACK. While the TCB
                     * is not ESTABLISHED the handshake/RST/close leg below runs
                     * (SYN-ACK check, RST abort, and FIN_WAIT/LAST_ACK
                     * peer-ACK closes live in tcp.h via the seam, with a
                     * single S_ERR waiter
                     * wake on the way to CLOSED); the ESTABLISHED leg feeds FIN
                     * frames to the seam (passive-close entry to CLOSE_WAIT),
                     * then flushes the parked
                     * ACK and wakes an armed waiter (S_DATA via ASEND on
                     * one dequeue, waiter cleared -- a late duplicate can
                     * never double-reply). An RST abort back to CLOSED
                     * disarms the waiter via the seam; the socket stays
                     * for an explicit close (a CLOSED bind never blocks
                     * the next TCP open). The owning entry is demuxed by
                     * dport (ports are table-unique, so the match is
                     * exact); unbound dports and TCP frames for UDP ports
                     * drop silently here, exactly as the stack left them. */
                    int bs = -1;
                    /* Demux parse, mirrored by the t_loop_feed replicas in
                     * tests/test_tcp.c + tests/test_net_stack.c: keep the
                     * length floor, guard order, and gates identical
                     * across the three sites. */
                    if (pktlen >= 14u + 20u + 14u)
                    {
                        unsigned dihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                        unsigned doff = 14u + dihl;
                        if (dihl >= 20u && pktlen >= (unsigned long)(doff + 4u))
                        {
                            uint16_t dport = (uint16_t)(((unsigned)rxcopy[doff + 2] << 8) | (unsigned)rxcopy[doff + 3]);
                            int dsid = net_sock_demux(dport);
                            if (dsid >= 0 && net_sock_tcp(dsid) != 0)
                                bs = dsid;
                        }
                    }
                    if (bs >= 0)
                    {
                        struct net_tcp_conn *bt = net_sock_tcp(bs);
                        if (bt && bt->state != NET_TCP_ESTABLISHED)
                        {
                            /* TIME_WAIT entry + abort wake (linger Task 3,
                             * slice Sec 2): capture the armed waiter BEFORE
                             * the call (ports are table-unique, so a port
                             * match on the bound socket is exact). A graceful
                             * peer-ACK/FIN-ACK close enters TIME_WAIT holding
                             * the waiter: wake it exactly once with S_ERR via
                             * ASEND (a blocked reader must not hang on a
                             * closed connection) and clear, gated on the
                             * dead-owner check (a waiter whose socket closed
                             * or re-owned since the arm clears without
                             * SENDing); the graceful completion prints the
                             * close here (QEMU proof: the expiry is silent).
                             * The seam's RST abort to CLOSED clears the
                             * waiter; the edge below wakes it if still armed,
                             * staying silent (the boot probe owns
                             * "NET: tcp rst"). */
                            int was_live = (bt->state != NET_TCP_CLOSED);
                            int was_tw = (bt->state == NET_TCP_TIME_WAIT);
                            unsigned wowner = 0;
                            int wcap = (net_waiter_match(bt->lport, &wowner) == bs);
                            unsigned long replen = 0;
                            int trc =
                                net_sock_tcp_input_at(bs, rxcopy, pktlen, wire.txf + NET_TX_PAY_OFF, &replen, now);
                            if (trc == 1)
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, replen);
                            if (!was_tw && bt->state == NET_TCP_TIME_WAIT)
                            {
                                /* Linger entry (RFC 793 section 3.5): the
                                 * close completes here; duplicates from here
                                 * re-ACK through the seam above. Entry frames
                                 * are ACK/FIN by construction (RST aborts to
                                 * CLOSED through the seam instead). */
                                u_log_dbg("NET: tcp close\n");
                                if (wcap)
                                {
                                    if (net_owner_live((long)bs, wowner))
                                        net_wake_reply((unsigned long)wowner, (uint64_t)S_ERR, 0);
                                    net_waiter_clear(bs);
                                }
                            }
                            if (was_live && bt->state == NET_TCP_CLOSED)
                            {
                                /* RST abort: silent, disarmed by the seam,
                                 * woken here if still armed (defensive: the
                                 * entry branch above normally cleared it, and
                                 * S_RECV never arms in TIME_WAIT). */
                                if (wcap && net_owner_live((long)bs, wowner))
                                    net_wake_reply((unsigned long)wowner, (uint64_t)S_ERR, 0);
                            }
                        }
                        else if (bt)
                        {
                            /* RST-first (slice Sec 2, RFC 793 section 3.5):
                             * an RST arriving in ESTABLISHED must abort at
                             * once, not converge later via retry exhaustion.
                             * Check the flags byte first (bounds-checked,
                             * same pattern as the non-ESTABLISHED leg) and
                             * feed RST frames to the seam: a genuine RST
                             * aborts to CLOSED and disarms the waiter (woken
                             * here exactly once with S_ERR, dead owner
                             * clears without SENDing); a spoofed RST fails
                             * the seam's peer/checksum gates with the state
                             * held. Fall-through below is then a no-op after
                             * a genuine abort (ack_cover rejects
                             * non-ESTABLISHED, no ACK parks for RST frames,
                             * the waiter is cleared) and the normal flow
                             * after a spoofed one. Silent either way (the
                             * boot probe owns "NET: tcp rst"). */
                            {
                                unsigned rihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                                unsigned roff = 14u + rihl;
                                int is_rst = 0;
                                if (rihl >= 20u && pktlen >= (unsigned long)(roff + 14u) &&
                                    (rxcopy[roff + 13] & (uint8_t)TCP_RST) != 0)
                                    is_rst = 1;
                                if (is_rst)
                                {
                                    int was_live = (bt->state != NET_TCP_CLOSED);
                                    unsigned wowner = 0;
                                    int wcap = (net_waiter_match(bt->lport, &wowner) == bs);
                                    unsigned long replen = 0;
                                    (void)net_sock_tcp_input_at(bs, rxcopy, pktlen, wire.txf + NET_TX_PAY_OFF, &replen,
                                                                now);
                                    if (was_live && bt->state == NET_TCP_CLOSED)
                                    {
                                        if (wcap && net_owner_live((long)bs, wowner))
                                            net_wake_reply((unsigned long)wowner, (uint64_t)S_ERR, 0);
                                        /* Defensive: the seam clears on
                                         * CLOSED, so this is a no-op today;
                                         * it keeps the loop self-sufficient
                                         * if that contract ever changes. */
                                        net_waiter_clear(bs);
                                    }
                                }
                            }
                            /* Passive-close entry (slice Sec 2, RFC 793 section 3.5):
                             * a FIN arriving in ESTABLISHED belongs to the seam,
                             * not the data queue (stack.c already kept it out of
                             * the stream queue), so feed it via net_sock_tcp_input
                             * like the RST-first path above. An in-order FIN enters
                             * CLOSE_WAIT with a pure ACK parked (trc 1: transmit it
                             * from the TX staging area, which doubles as the seam's
                             * out buffer); an off-window FIN drops with ESTABLISHED
                             * held (trc 0: the cover/flush/waiter flow below runs on
                             * normally). The covering-ACK disarm runs first while
                             * still ESTABLISHED: the seam's FIN leg leaves the retry
                             * alone, and after entry ack_cover would reject as
                             * non-ESTABLISHED, stranding the budget and failing the
                             * app's S_CLOSE. Entry leaves the waiter armed (queued
                             * bytes still drain through the wake block below). */
                            {
                                unsigned fihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                                unsigned foff = 14u + fihl;
                                int is_fin = 0;
                                if (fihl >= 20u && pktlen >= (unsigned long)(foff + 14u) &&
                                    (rxcopy[foff + 13] & (uint8_t)TCP_FIN) != 0)
                                    is_fin = 1;
                                if (is_fin && bt->state == NET_TCP_ESTABLISHED)
                                {
                                    unsigned long replen = 0;
                                    int trc;
                                    if (pktlen >= (unsigned long)(foff + 12u))
                                    {
                                        uint32_t ftack = (uint32_t)(((uint32_t)rxcopy[foff + 8] << 24) |
                                                                    ((uint32_t)rxcopy[foff + 9] << 16) |
                                                                    ((uint32_t)rxcopy[foff + 10] << 8) |
                                                                    (uint32_t)rxcopy[foff + 11]);
                                        (void)net_sock_tcp_ack_cover(bs, ftack,
                                            stack_ip_at(rxcopy, 14u + 12u),
                                            (uint16_t)(((unsigned)rxcopy[foff] << 8) |
                                                       (unsigned)rxcopy[foff + 1]));
                                    }
                                    trc = net_sock_tcp_input_at(bs, rxcopy, pktlen, wire.txf + NET_TX_PAY_OFF, &replen,
                                                                now);
                                    if (trc == 1)
                                        (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, replen);
                                }
                            }
                            /* Covering-ACK disarm (slice Sec 2): the frame's
                             * ack field covers our one outstanding segment
                             * (ack == snd_nxt) iff the peer got it, so the
                             * retry disarms and the connection stops
                             * retransmitting. Parses before the waiter
                             * dequeue below reuses rxcopy as scratch.
                             * FIN_WAIT ACKs are Task 3 (peer-ACK close). */
                            {
                                unsigned tihl0 = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                                unsigned toff = 14u + tihl0;
                                if (tihl0 >= 20u && pktlen >= (unsigned long)(toff + 12u))
                                {
                                    uint32_t tack =
                                        (uint32_t)(((uint32_t)rxcopy[toff + 8] << 24) |
                                                   ((uint32_t)rxcopy[toff + 9] << 16) |
                                                   ((uint32_t)rxcopy[toff + 10] << 8) | (uint32_t)rxcopy[toff + 11]);
                                    (void)net_sock_tcp_ack_cover(bs, tack,
                                            stack_ip_at(rxcopy, 14u + 12u),
                                            (uint16_t)(((unsigned)rxcopy[toff] << 8) |
                                                       (unsigned)rxcopy[toff + 1]));
                                }
                            }
                            unsigned long alen = 0;
                            const uint8_t *ackf = 0;
                            unsigned tihl;
                            uint16_t tlocal = 0;
                            {
                                /* Per-dport flush (back-to-back arrivals for
                                 * different ports must not clobber; the
                                 * legacy global readout stays for tests). */
                                unsigned fihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                                unsigned foff = 14u + fihl;
                                if (fihl >= 20u && pktlen >= (unsigned long)(foff + 4u))
                                    tlocal = (uint16_t)(((unsigned)rxcopy[foff + 2] << 8) |
                                                        (unsigned)rxcopy[foff + 3]);
                                ackf = net_tcp_ack_tx_for(tlocal, &alen);
                            }
                            if (ackf &&
                                alen >=
                                    (unsigned long)ETH_HDR_LEN + (unsigned long)IP_MIN + (unsigned long)TCP_HDR_MIN &&
                                alen <= (unsigned long)NET_PKT_MAX)
                            {
                                unsigned long k;
                                for (k = 0; k < alen; k++) /* bound: 1514 */
                                    (wire.txf + NET_TX_PAY_OFF)[k] = ackf[k];
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, alen);
                            }
                            net_tcp_ack_clear_for(tlocal);
                            /* Waiter wakeup for the new arrival (the UDP
                             * discipline above, TCP queue): an armed
                             * waiter on this frame's port consumes exactly
                             * one queued segment and is cleared. A stale
                             * waiter (socket closed or re-owned since the
                             * arm) is cleared with the segment left
                             * queued, never SENDing. The reply path is
                             * ASEND: even a vanished owner cannot wedge
                             * the loop. */
                            tihl = (unsigned)(rxcopy[14] & 0x0Fu) * 4u;
                            if (tihl >= 20u)
                                tlocal = (uint16_t)(((unsigned)rxcopy[14 + tihl + 2] << 8) |
                                                    (unsigned)rxcopy[14 + tihl + 3]);
                            if (tihl >= 20u)
                            {
                                unsigned wowner = 0;
                                int wsid = net_waiter_match_kind(tlocal, (unsigned)NET_SOCK_TCP, &wowner);
                                if (wsid >= 0)
                                {
                                    if (!net_owner_live((long)wsid, wowner))
                                    {
                                        net_waiter_clear(wsid);
                                    }
                                    else
                                    {
                                        int wtrunc = 0;
                                        long wgot;
                                        wgot = net_tcp_recv_from(tlocal, rxcopy, sizeof(rxcopy), 0, 0, &wtrunc);
                                        if (wgot == -(NET_ERR_EMPTY))
                                        {
                                            /* Lost race (queue full dropped
                                             * the arrival): waiter stays
                                             * armed for the next arrival;
                                             * nothing is misdelivered. */
                                        }
                                        else if (wgot >= 0 && !wtrunc)
                                        {
                                            net_waiter_clear(wsid);
                                            if (net_sdata_send((unsigned long)wowner, reply_slot, rxcopy,
                                                               (unsigned long)wgot, 1) != 0)
                                            {
                                                net_wake_reply((unsigned long)wowner, (uint64_t)S_ERR, 0);
                                            }
                                        }
                                        else
                                        {
                                            /* TRUNC unreachable (1514 cap >
                                             * 536 max); waiter cleared,
                                             * segment dropped. */
                                            net_waiter_clear(wsid);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                else if (cls == NET_CLASS_ARP)
                {
                    uint32_t rip = 0;
                    uint8_t rmac[6];
                    /* Answer requests for our IP (reply built from the
                     * copied request; 42B padded to 60B on TX). */
                    if (net_arp_need_reply(&rip, rmac) &&
                        net_arp_build_reply(rxcopy, pktlen, wire.txf + NET_TX_PAY_OFF) == (int)NET_ARP_FRAME_LEN)
                        (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, (unsigned long)NET_ARP_FRAME_LEN);
                    /* Parked-send flush: this learn may have resolved it.
                     * The flag clears before TX so the datagram sends
                     * (here) or times out (above) exactly once. A -1 here
                     * is impossible (lookup just hit, no tick between on
                     * one thread); -2 is impossible by length. */
                    if (park_valid)
                    {
                        uint8_t dmac[6];
                        if (net_arp_lookup(park_ip, dmac) == 0)
                        {
                            unsigned long flen2 = 0;
                            park_valid = 0;
                            if (net_stack_udp_send(park_ip, park_dport, park_sport, park_pay, park_len,
                                                   wire.txf + NET_TX_PAY_OFF, &flen2) == 0)
                                (void)net_tx_frame(&wire, wire.txf + NET_TX_PAY_OFF, flen2);
                        }
                    }
                }
                /* All other classes: classify-and-drop preserved (no marker). */
            }
            /* Repost the RX chain for the next frame (one chain in flight). */
            if (!net_rx_post(&wire))
                u_puts("NET: rx post fail\n");
        }

        /* Waiter expiry sweep, every pass (design Sec 4): each armed
         * waiter whose rdtime deadline has passed fires exactly once --
         * net_waiter_expire clears it on return, so a late RX can never
         * double-reply. Stale owners (socket closed/re-owned since the
         * arm) are skipped without SENDing; live ones get S_TIMEOUT via
         * ASEND, which cannot wedge the loop even if the owner vanished
         * without closing. Same rdtime timebase as NET_IRQ_TIMEOUT_TICKS;
         * wrap-safe unsigned compare lives in net_waiter_expire. */
        for (;;)
        {
            int esid;
            int esock = -1;
            unsigned eowner = 0;
            esid = net_waiter_expire(now, &esock, &eowner);
            if (esid < 0)
                break;
            if (!net_owner_live((long)esock, eowner))
                continue; /* already cleared by expire: nothing owed */
            net_wake_reply((unsigned long)eowner, (uint64_t)S_TIMEOUT, (uint64_t)esock);
        }
    }
}
