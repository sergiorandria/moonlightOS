/*
 * inet_host.h - hostent lookup, gai_strerror and service database.
 *
 * Verbatim split from inet.c; included only by inet.c in the libc
 * single-TU build. Not standalone: shares byte-order and address
 * conversion helpers defined in earlier unity headers.
 */
#ifndef LIBC_INET_HOST_H
#define LIBC_INET_HOST_H

static char *ml_alias_none[] = {0};

static struct hostent ml_he;
static char *ml_he_addrs[2];
static char ml_he_ip[4];

struct hostent *gethostbyname(const char *name) {
    uint32_t ip;
    char canon[64];
    if (!name || ml_resolve_host(name, &ip, canon, sizeof(canon)) != 0)
        return 0;
    memcpy(ml_he_ip, &ip, 4);
    ml_he_addrs[0] = ml_he_ip;
    ml_he_addrs[1] = 0;
    ml_he.h_name = canon[0] ? "localhost" : (char *)name;
    ml_he.h_aliases = ml_alias_none;
    ml_he.h_addrtype = AF_INET;
    ml_he.h_length = 4;
    ml_he.h_addr_list = ml_he_addrs;
    return &ml_he;
}

const char *gai_strerror(int code) {
    switch (code) {
    case 0:
        return "Success";
    case EAI_BADFLAGS:
        return "Bad flags";
    case EAI_NONAME:
        return "Name or service not known";
    case EAI_FAMILY:
        return "Family not supported";
    case EAI_SOCKTYPE:
        return "Socket type not supported";
    case EAI_SERVICE:
        return "Service not supported";
    case EAI_MEMORY:
        return "Memory allocation failure";
    default:
        return "System error";
    }
}

static char *ml_serv_alias[] = {0};
static struct servent ml_se;

struct servent *getservbyname(const char *name, const char *proto) {
    int port;
    (void)proto;
    if (!name || ml_parse_service(name, 0, &port) != 0) return 0;
    ml_se.s_name = (char *)name;
    ml_se.s_aliases = ml_serv_alias;
    ml_se.s_port = (int)htons((uint16_t)port);
    ml_se.s_proto = 0;
    return &ml_se;
}

struct servent *getservbyport(int port, const char *proto) {
    static const struct {
        const char *name;
        int p;
    } tab[] = {{"echo", 7},  {"ftp", 21},   {"ssh", 22},
               {"smtp", 25}, {"http", 80},  {"https", 443},
               {0, 0}};
    int i, want = (int)ntohs((uint16_t)port);
    (void)proto;
    for (i = 0; tab[i].name; i++) {
        if (tab[i].p == want) {
            ml_se.s_name = (char *)tab[i].name;
            ml_se.s_aliases = ml_serv_alias;
            ml_se.s_port = port;
            ml_se.s_proto = 0;
            return &ml_se;
        }
    }
    return 0;
}

#endif /* LIBC_INET_HOST_H */
