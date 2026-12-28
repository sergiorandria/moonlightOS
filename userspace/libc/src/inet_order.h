/*
 * inet_order.h - network byte order conversions.
 *
 * Verbatim split from inet.c; included only by inet.c in the libc
 * single-TU build. Not standalone: shares byte-order and address
 * conversion helpers defined in earlier unity headers.
 */
#ifndef LIBC_INET_ORDER_H
#define LIBC_INET_ORDER_H

uint16_t htons(uint16_t x) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return (uint16_t)((x << 8) | (x >> 8));
#else
    return x;
#endif
}

uint16_t ntohs(uint16_t x) { return htons(x); }

uint32_t htonl(uint32_t x) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return ((x & 0xFF) << 24) | ((x & 0xFF00) << 8) |
           ((x & 0xFF0000) >> 8) | ((x & 0xFF000000) >> 24);
#else
    return x;
#endif
}

uint32_t ntohl(uint32_t x) { return htonl(x); }

#endif /* LIBC_INET_ORDER_H */
