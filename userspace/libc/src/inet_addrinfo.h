/*
 * inet_addrinfo.h - service parsing, host resolution and getaddrinfo.
 *
 * Verbatim split from inet.c; included only by inet.c in the libc
 * single-TU build. Not standalone: shares byte-order and address
 * conversion helpers defined in earlier unity headers.
 */
#ifndef LIBC_INET_ADDRINFO_H
#define LIBC_INET_ADDRINFO_H

/* ---- netdb ---- */

static int ml_parse_service(const char *s, int socktype, int *port_out) {
    static const struct {
        const char *name;
        int port;
    } well_known[] = {{"echo", 7},   {"daytime", 13}, {"ftp", 21},
                      {"ssh", 22},   {"telnet", 23},  {"smtp", 25},
                      {"http", 80},  {"pop3", 110},   {"ntp", 123},
                      {"https", 443}, {0, 0}};
    int i;
    unsigned long v;
    char *end;
    (void)socktype;
    if (!s || !*s) return -1;
    v = strtoul(s, &end, 10);
    if (*end == '\0' && v <= 65535) {
        *port_out = (int)v;
        return 0;
    }
    for (i = 0; well_known[i].name; i++) {
        if (strcmp(s, well_known[i].name) == 0) {
            *port_out = well_known[i].port;
            return 0;
        }
    }
    return -1;
}

static int ml_resolve_host(const char *node, uint32_t *ip_out,
                           char *canon, size_t canon_n) {
    uint8_t b[4];
    if (!node || !*node) return -1;
    if (strcmp(node, "localhost") == 0) {
        *ip_out = htonl(INADDR_LOOPBACK);
        if (canon && canon_n > 0) {
            strncpy(canon, "localhost", canon_n - 1);
            canon[canon_n - 1] = '\0';
        }
        return 0;
    }
    if (ml_parse_ip4(node, b) == 0) {
        *ip_out = htonl((uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 |
                        (uint32_t)b[2] << 8 | b[3]);
        if (canon && canon_n > 0) {
            strncpy(canon, node, canon_n - 1);
            canon[canon_n - 1] = '\0';
        }
        return 0;
    }
    return -1; /* no DNS transport: only numeric + localhost */
}

int getaddrinfo(const char *node, const char *service,
                const struct addrinfo *hints, struct addrinfo **res) {
    struct addrinfo *ai = 0;
    uint32_t ip = htonl(INADDR_LOOPBACK);
    int port = 0, family = AF_INET, socktype = SOCK_STREAM, proto = 0;
    char canon[64] = "";
    if (!res) return EAI_SYSTEM;
    *res = 0;
    if (hints) {
        if (hints->ai_family != 0 && hints->ai_family != AF_INET &&
            hints->ai_family != AF_UNSPEC)
            return EAI_FAMILY;
        if (hints->ai_socktype != 0 &&
            hints->ai_socktype != SOCK_STREAM &&
            hints->ai_socktype != SOCK_DGRAM)
            return EAI_SOCKTYPE;
        if (hints->ai_socktype) socktype = hints->ai_socktype;
        if (hints->ai_flags & ~(AI_PASSIVE | AI_CANONNAME |
                                AI_NUMERICHOST | AI_NUMERICSERV))
            return EAI_BADFLAGS;
    }
    if (!node && !service) return EAI_NONAME;
    if (service && ml_parse_service(service, socktype, &port) != 0)
        return EAI_SERVICE;
    if (node) {
        if (ml_resolve_host(node, &ip, canon, sizeof(canon)) != 0)
            return EAI_NONAME;
    } else if (hints && (hints->ai_flags & AI_PASSIVE)) {
        ip = htonl(INADDR_ANY);
    }
    ai = calloc(1, sizeof(*ai) + sizeof(struct sockaddr_in) +
                       (canon[0] ? 64 : 0));
    if (!ai) return EAI_MEMORY;
    {
        struct sockaddr_in *sin =
            (struct sockaddr_in *)(ai + 1);
        sin->sin_family = (sa_family_t)family;
        sin->sin_port = htons((uint16_t)port);
        sin->sin_addr = ip;
        ai->ai_family = family;
        ai->ai_socktype = socktype;
        ai->ai_protocol = proto;
        ai->ai_addrlen = sizeof(*sin);
        ai->ai_addr = (struct sockaddr *)sin;
        if (canon[0] && hints && (hints->ai_flags & AI_CANONNAME)) {
            char *c = (char *)(sin + 1);
            memcpy(c, canon, 64);
            ai->ai_canonname = c;
        }
    }
    *res = ai;
    return 0;
}

void freeaddrinfo(struct addrinfo *res) {
    while (res) {
        struct addrinfo *n = res->ai_next;
        free(res);
        res = n;
    }
}

int getnameinfo(const struct sockaddr *addr, unsigned addrlen, char *host,
                unsigned hostlen, char *serv, unsigned servlen,
                int flags) {
    if (!addr) return EAI_FAMILY;
    if (addr->sa_family == AF_INET && addrlen >= sizeof(struct sockaddr_in)) {
        const struct sockaddr_in *sin =
            (const struct sockaddr_in *)addr;
        if (host && hostlen > 0) {
            if (flags & NI_NUMERICHOST) {
                if (!inet_ntop(AF_INET, &sin->sin_addr, host, hostlen))
                    return EAI_SYSTEM;
            } else {
                uint32_t ip = ntohl(sin->sin_addr);
                const char *name =
                    ip == INADDR_LOOPBACK ? "localhost" : 0;
                if (!name) {
                    if (flags & NI_NAMEREQD) return EAI_NONAME;
                    if (!inet_ntop(AF_INET, &sin->sin_addr, host,
                                   hostlen))
                        return EAI_SYSTEM;
                } else {
                    size_t n = strlen(name) + 1;
                    if (n > hostlen) return EAI_MEMORY;
                    memcpy(host, name, n);
                }
            }
        }
        if (serv && servlen > 0) {
            /* Numeric service always (no reverse table beyond ports). */
            unsigned p = ntohs(sin->sin_port);
            char tmp[8];
            int len = 0, k;
            if (p == 0) tmp[len++] = '0';
            else {
                while (p > 0) {
                    tmp[len++] = (char)('0' + p % 10);
                    p /= 10;
                }
            }
            if ((unsigned)len + 1 > servlen) return EAI_MEMORY;
            for (k = 0; k < len; k++) serv[k] = tmp[len - 1 - k];
            serv[len] = '\0';
        }
        return 0;
    }
    if (addr->sa_family == AF_UNIX) {
        if (host && hostlen > 0) {
            if (hostlen < 8) return EAI_MEMORY;
            memcpy(host, "localhost", 10);
        }
        return 0;
    }
    return EAI_FAMILY;
}

#endif /* LIBC_INET_ADDRINFO_H */
