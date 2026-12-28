/* userspace/net/arp_cache.c - 8-entry ARP table with 60s expiry.
 * Pure C, host-testable, libc-free (byte loops only, no string.h) so the
 * freestanding net ELF can share it. Frame offsets follow arp.h/eth.h.
 * Layout (42B): eth dst[0..5] src[6..11] type[12..13], then ARP payload
 * htype[14..15] ptype[16..17] hlen[18] plen[19] op[20..21] sha[22..27]
 * spa[28..31] tha[32..37] tpa[38..41]. */
#include "arp_cache.h"

#include "arp.h"
#include "eth.h"

#include "arp_cache_identity.h"

#include "arp_cache_table.h"

#include "arp_cache_insert.h"

#include "arp_cache_api.h"

#include "arp_cache_learn.h"

#include "arp_cache_build.h"

#include "arp_cache_tick.h"
