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
 * Boot bring-up leases the address via DHCP only; DNS resolution and
 * ping/TCP connects happen on demand through the socket RPC. No
 * boot-time self-probes run.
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
#include "v2_main_boot_dhcp.h"
#include "v2_main_diag.h"
#include "v2_main_phase2.h"

void net_main(void)
{
#include "v2_main_locals.h"

#include "v2_main_bootseq.h"

#include "v2_main_state.h"

    for (;;)
    {                         /* bound: inf - service loop */
#include "v2_main_tick.h"

#include "v2_main_retry.h"


#include "v2_main_rpc.h"

#include "v2_main_rx.h"

        /* Waiter expiry sweep, every pass (design Sec 4): each armed
         * waiter whose rdtime deadline has passed fires exactly once --
         * net_waiter_expire clears it on return, so a late RX can never
         * double-reply. Stale owners (socket closed/re-owned since the
         * arm) are skipped without SENDing; live ones get S_TIMEOUT via
         * ASEND, which cannot wedge the loop even if the owner vanished
         * without closing. Same rdtime timebase as NET_IRQ_TIMEOUT_TICKS;
         * wrap-safe unsigned compare lives in net_waiter_expire. Refresh
         * the clock first: a blocking S_PING/S_CONNECT leg above can run
         * ~2 s inside this iteration, and expiring against the stale
         * iteration-start `now` would strand a waiter past its deadline
         * for a whole extra pass. */
        now = u_rdtime();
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
