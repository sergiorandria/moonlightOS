/*
 * ether_format.h - glibc-shaped address formatting.
 *
 * Verbatim split from ether.c; included only by ether.c in the libc
 * single-TU build. Not standalone: shares hex helper defined in
 * earlier unity headers.
 */
#ifndef LIBC_ETHER_FORMAT_H
#define LIBC_ETHER_FORMAT_H

char *ether_ntoa_r(const struct ether_addr *addr, char *buf) {
    static const char dig[] = "0123456789abcdef";
    int i, o = 0;
    uint8_t b;
    if (!addr || !buf) return 0;
    /* glibc format: first octet unpadded (%x), the rest zero-padded
     * (%02x), colon-separated. */
    b = addr->ether_addr_octet[0];
    if (b >= 16) buf[o++] = dig[b >> 4];
    buf[o++] = dig[b & 15];
    for (i = 1; i < 6; i++) {
        b = addr->ether_addr_octet[i];
        buf[o++] = ':';
        buf[o++] = dig[b >> 4];
        buf[o++] = dig[b & 15];
    }
    buf[o] = '\0';
    return buf;
}

char *ether_ntoa(const struct ether_addr *addr) {
    static char b[18];
    return ether_ntoa_r(addr, b);
}

#endif /* LIBC_ETHER_FORMAT_H */
