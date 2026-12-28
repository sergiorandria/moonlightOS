/*
 * arp_cache_identity.h - self and gateway MAC and runtime IP defaults.
 *
 * Verbatim split from arp_cache.c; included only by arp_cache.c in
 * each including unity build. Not standalone: shares identity,
 * table and reply state defined in earlier unity headers.
 */
#ifndef NET_ARP_CACHE_IDENTITY_H
#define NET_ARP_CACHE_IDENTITY_H

const uint8_t NET_MAC_SELF[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
/* QEMU SLIRP virtual gateway (10.0.2.2). Seeding the ARP entry with our
 * own MAC sent every off-link frame to an address the NIC could equate
 * with itself; the gateway has its own OUI-distinct MAC. */
const uint8_t NET_MAC_GW[6] = {0x52, 0x55, 0x0a, 0x00, 0x02, 0x02};
/* Runtime address state (DHCP lease applies here; boot defaults are the
 * hardcoded SLIRP values). Mutable by design: every builder reads the
 * live value, so no call-site changes are needed on lease apply.
 *
 * These are modified only by DHCP (explicit event boundary) and read by
 * packet builders. The network service is single-threaded, so no
 * synchronization is needed: DHCP runs in the same loop as packet
 * processing, and all reads happen between DHCP updates. This invariant
 * must be preserved if the network service ever becomes multi-threaded. */
uint32_t NET_IP_SELF = 0x0A00020Fu;
uint32_t NET_IP_GW = 0x0A000202u;
uint32_t NET_IP_DNS = 0x0A000202u;
uint32_t NET_IP_SUBNET = 0xFFFFFF00u;

#endif /* NET_ARP_CACHE_IDENTITY_H */
