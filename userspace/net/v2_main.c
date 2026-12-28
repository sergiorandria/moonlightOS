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

#include "v2_main_proto.h"
#include "v2_main_dma.h"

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

#include "v2_main_rpc.h"

#include "v2_main_rx.h"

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
