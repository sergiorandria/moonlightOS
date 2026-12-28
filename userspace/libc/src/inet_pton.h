/*
 * inet_pton.h - IPv4 parser, presentation formatters and legacy helpers.
 *
 * Verbatim split from inet.c; included only by inet.c in the libc
 * single-TU build. Not standalone: shares byte-order and address
 * conversion helpers defined in earlier unity headers.
 */
#ifndef LIBC_INET_PTON_H
#define LIBC_INET_PTON_H

static int ml_parse_ip4(const char *s, uint8_t out[4]) {
    int i;
    for (i = 0; i < 4; i++) {
        unsigned v = 0;
        int digits = 0;
        if (!*s) return -1;
        while (*s >= '0' && *s <= '9') {
            v = v * 10 + (unsigned)(*s - '0');
            if (v > 255) return -1;
            s++;
            digits++;
        }
        if (digits == 0) return -1;
        out[i] = (uint8_t)v;
        if (i < 3) {
            if (*s != '.') return -1;
            s++;
        }
    }
    return *s == '\0' ? 0 : -1;
}

int inet_pton(int af, const char *src, void *dst) {
    uint8_t b[4];
    if (!src || !dst) {
        errno = EFAULT;
        return -1;
    }
    if (af == AF_INET) {
        uint32_t v;
        if (ml_parse_ip4(src, b) != 0) return 0;
        v = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 |
            (uint32_t)b[2] << 8 | b[3];
        *(uint32_t *)dst = htonl(v);
        return 1;
    }
    errno = EAFNOSUPPORT;
    return -1;
}

const char *inet_ntop(int af, const void *src, char *dst, unsigned n) {
    uint32_t v;
    char tmp[16];
    int i, pos = 0;
    if (!src || !dst) {
        errno = EFAULT;
        return 0;
    }
    if (af != AF_INET) {
        errno = EAFNOSUPPORT;
        return 0;
    }
    if (n < 16) {
        errno = ENOSPC;
        return 0;
    }
    v = ntohl(*(const uint32_t *)src);
    for (i = 3; i >= 0; i--) {
        unsigned o = (v >> (i * 8)) & 0xFF;
        char num[4];
        int len = 0, k;
        if (o == 0) num[len++] = '0';
        else {
            while (o > 0) {
                num[len++] = (char)('0' + o % 10);
                o /= 10;
            }
        }
        if (i != 3) tmp[pos++] = '.';
        for (k = len - 1; k >= 0; k--) tmp[pos++] = num[k];
    }
    tmp[pos] = '\0';
    memcpy(dst, tmp, (size_t)pos + 1);
    return dst;
}

uint32_t inet_addr(const char *s) {
    uint8_t b[4];
    if (!s || ml_parse_ip4(s, b) != 0) return INADDR_NONE;
    return htonl((uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 |
                 (uint32_t)b[2] << 8 | b[3]);
}

char *inet_ntoa(struct in_addr a) {
    static char buf[16];
    inet_ntop(AF_INET, &a, buf, sizeof(buf));
    return buf;
}

#endif /* LIBC_INET_PTON_H */
