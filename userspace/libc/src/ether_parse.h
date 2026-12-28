/*
 * ether_parse.h - hex digit decoding and text-to-address parsing.
 *
 * Verbatim split from ether.c; included only by ether.c in the libc
 * single-TU build. Not standalone: shares hex helper defined in
 * earlier unity headers.
 */
#ifndef LIBC_ETHER_PARSE_H
#define LIBC_ETHER_PARSE_H

static int ml_hexdig(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

struct ether_addr *ether_aton_r(const char *asc, struct ether_addr *addr) {
    int i;
    if (!asc || !addr) return 0;
    for (i = 0; i < 6; i++) {
        int hi, lo;
        if (!isxdigit((unsigned char)asc[0])) return 0;
        hi = ml_hexdig(asc[0]);
        if (isxdigit((unsigned char)asc[1]) && asc[1] != ':' &&
            asc[1] != '-' && asc[1] != 0) {
            lo = ml_hexdig(asc[1]);
            addr->ether_addr_octet[i] = (uint8_t)((hi << 4) | lo);
            asc += 2;
        } else {
            addr->ether_addr_octet[i] = (uint8_t)hi;
            asc += 1;
        }
        if (i < 5) {
            if (*asc != ':' && *asc != '-') return 0;
            asc++;
        }
    }
    if (*asc != '\0' && !isspace((unsigned char)*asc)) return 0;
    return addr;
}

struct ether_addr *ether_aton(const char *asc) {
    static struct ether_addr a;
    return ether_aton_r(asc, &a);
}

#endif /* LIBC_ETHER_PARSE_H */
