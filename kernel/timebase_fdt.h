/*
 * timebase_fdt.h - DTB big-endian reads and bounded name matching.
 *
 * Verbatim split from timebase.c; included only by timebase.c in
 * the kernel single-TU build. Not standalone: shares tick and
 * DTB scan state defined in earlier unity headers.
 */
#ifndef TIMEBASE_FDT_H
#define TIMEBASE_FDT_H

static uint32_t fdt_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int name_eq(const uint8_t *s, unsigned long maxlen, const char *want)
{
    unsigned long i = 0;
    while (want[i] != '\0')
    {
        if (i >= maxlen || s[i] != (uint8_t)want[i])
            return 0;
        i++;
    }
    return 1;
}

#endif /* TIMEBASE_FDT_H */
