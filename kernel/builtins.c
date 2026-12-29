/* kernel/builtins.c - freestanding memcpy/memmove/memset.
 *
 * Stock clang inlines these; the CHERI clang (purecap leg) lowers some
 * aggregate copies to libcalls instead, which a -nostdlib kernel must
 * answer itself. Plain byte loops: correct for every alignment, and
 * compiled purecap they walk capability pointers normally. */
#include <stdint.h>

void *memcpy(void *dst, const void *src, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    unsigned long i;
    for (i = 0; i < n; i++) /* bound: caller length */
        d[i] = s[i];
    return dst;
}

void *memmove(void *dst, const void *src, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    unsigned long i;
    if (d < s)
    {
        for (i = 0; i < n; i++) /* bound: caller length */
            d[i] = s[i];
    }
    else
    {
        for (i = n; i > 0; i--) /* bound: caller length */
            d[i - 1] = s[i - 1];
    }
    return dst;
}

void *memset(void *dst, int c, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    unsigned long i;
    for (i = 0; i < n; i++) /* bound: caller length */
        d[i] = (uint8_t)c;
    return dst;
}
