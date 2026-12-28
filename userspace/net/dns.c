/* userspace/net/dns.c - RFC 1035 query builder + first-A parser.
 * Pure C, host-testable, libc-free (byte loops only, no string.h) so the
 * freestanding net ELF can share it. See dns.h for the contract. */
#include "dns.h"

#include "dns_name.h"

#include "dns_query.h"

#include "dns_parse.h"
