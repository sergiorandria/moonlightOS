/*
 * inet_db.h - host, protocol and network database lookups.
 *
 * Verbatim split from inet.c; included only by inet.c in the libc
 * single-TU build. Not standalone: shares byte-order and address
 * conversion helpers defined in earlier unity headers.
 */
#ifndef LIBC_INET_DB_H
#define LIBC_INET_DB_H

/* ---- host/protocol/network databases ---- */

static int ml_h_errno = 0;
int h_errno = 0;

struct hostent *gethostbyaddr(const void *addr, unsigned len, int type) {
    char canon[64];
    if (!addr || len != 4 || type != AF_INET) {
        h_errno = ml_h_errno = NO_RECOVERY;
        return 0;
    }
    {
        uint32_t ip;
        memcpy(&ip, addr, 4);
        if (ip == htonl(INADDR_LOOPBACK)) {
            memcpy(ml_he_ip, &ip, 4);
            ml_he_addrs[0] = ml_he_ip;
            ml_he_addrs[1] = 0;
            ml_he.h_name = "localhost";
            ml_he.h_aliases = ml_alias_none;
            ml_he.h_addrtype = AF_INET;
            ml_he.h_length = 4;
            ml_he.h_addr_list = ml_he_addrs;
            h_errno = ml_h_errno = 0;
            return &ml_he;
        }
        /* Reverse-resolve numerically (no DNS transport). */
        snprintf(canon, sizeof(canon), "%u.%u.%u.%u",
                 ((unsigned char *)&ip)[0], ((unsigned char *)&ip)[1],
                 ((unsigned char *)&ip)[2], ((unsigned char *)&ip)[3]);
        memcpy(ml_he_ip, &ip, 4);
        ml_he_addrs[0] = ml_he_ip;
        ml_he_addrs[1] = 0;
        ml_he.h_name = canon;
        ml_he.h_aliases = ml_alias_none;
        ml_he.h_addrtype = AF_INET;
        ml_he.h_length = 4;
        ml_he.h_addr_list = ml_he_addrs;
        h_errno = ml_h_errno = 0;
        return &ml_he;
    }
}

const char *hstrerror(int code) {
    switch (code) {
    case 0:
        return "Success";
    case HOST_NOT_FOUND:
        return "Host not found";
    case TRY_AGAIN:
        return "Try again";
    case NO_RECOVERY:
        return "Non-recoverable error";
    case NO_DATA:
        return "No data";
    default:
        return "Unknown resolver error";
    }
}

struct hostent *gethostent(void) {
    /* Single static entry: localhost (no enumerator source). */
    return gethostbyname("localhost");
}

void sethostent(int stayopen) { (void)stayopen; }

void endhostent(void) {}

static char *ml_proto_alias[] = {0};
static struct protoent ml_pe;

struct protoent *getprotobyname(const char *name) {
    static const struct {
        const char *n;
        int p;
    } tab[] = {{"ip", 0},     {"icmp", 1},   {"tcp", 6},
               {"udp", 17},   {"ipv6", 41},  {"icmpv6", 58},
               {"raw", 255},  {0, 0}};
    int i;
    if (!name) return 0;
    for (i = 0; tab[i].n; i++) {
        if (strcmp(name, tab[i].n) == 0) {
            ml_pe.p_name = (char *)tab[i].n;
            ml_pe.p_aliases = ml_proto_alias;
            ml_pe.p_proto = tab[i].p;
            return &ml_pe;
        }
    }
    return 0;
}

struct protoent *getprotobynumber(int proto) {
    static const struct {
        const char *n;
        int p;
    } tab[] = {{"ip", 0},     {"icmp", 1},   {"tcp", 6},
               {"udp", 17},   {"ipv6", 41},  {"icmpv6", 58},
               {"raw", 255},  {0, 0}};
    int i;
    for (i = 0; tab[i].n; i++) {
        if (tab[i].p == proto) {
            ml_pe.p_name = (char *)tab[i].n;
            ml_pe.p_aliases = ml_proto_alias;
            ml_pe.p_proto = tab[i].p;
            return &ml_pe;
        }
    }
    return 0;
}

struct protoent *getprotoent(void) { return getprotobyname("tcp"); }

void setprotoent(int stayopen) { (void)stayopen; }

void endprotoent(void) {}

static char *ml_net_alias[] = {0};
static struct netent ml_ne;

struct netent *getnetbyname(const char *name) {
    if (!name) return 0;
    if (strcmp(name, "loopback") == 0 || strcmp(name, "loopback-net") == 0) {
        ml_ne.n_name = "loopback";
        ml_ne.n_aliases = ml_net_alias;
        ml_ne.n_addrtype = AF_INET;
        ml_ne.n_net = htonl(0x7F000000u);
        return &ml_ne;
    }
    return 0;
}

struct netent *getnetbyaddr(uint32_t net, int type) {
    if (type != AF_INET) return 0;
    if (net == htonl(0x7F000000u) || net == 0x7F000000u) {
        ml_ne.n_name = "loopback";
        ml_ne.n_aliases = ml_net_alias;
        ml_ne.n_addrtype = AF_INET;
        ml_ne.n_net = htonl(0x7F000000u);
        return &ml_ne;
    }
    return 0;
}

struct netent *getnetent(void) { return getnetbyname("loopback"); }

void setnetent(int stayopen) { (void)stayopen; }

void endnetent(void) {}

#endif /* LIBC_INET_DB_H */
