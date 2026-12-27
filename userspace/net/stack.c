/* userspace/net/stack.c - Net stack: UDP send builder + RX queue + dispatch.
 * Pure C, host-testable, libc-free (stdint.h only, byte loops) so the
 * freestanding net ELF may share it. Canonical addrs/ARP via arp_cache.h,
 * checksums via cksum.h. */
#include "stack.h"

#include "arp_cache.h"
#include "cksum.h"
#include "eth.h"
#include "sock.h" /* TCP demux: net_sock_demux (bound-socket gate) */

/* sock.c owns the 4-entry per-socket TCB table; sock.h intentionally omits the bind API
 * (Task 2 single-TU rationale: both consumers include sock.c), so the
 * one accessor used here is declared locally. */
struct net_tcp_conn *net_sock_tcp(int id);

#include "stack_state.h"
#include "stack_init.h"
#include "stack_helpers.h"
#include "stack_tcp_rx.h"
#include "stack_udp_send.h"
#include "stack_rx.h"
#include "stack_icmp.h"
#include "stack_udp_recv.h"
#include "stack_tcp_recv.h"
