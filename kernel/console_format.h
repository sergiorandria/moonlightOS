/*
 * console_format.h - hex and decimal formatting and rdtime read.
 *
 * Verbatim split from console.c; included only by console.c in the
 * kernel single-TU build. Not standalone: shares SBI helper, log
 * ring and boot-log flag defined in earlier unity headers.
 */
#ifndef CONSOLE_FORMAT_H
#define CONSOLE_FORMAT_H

void kputhex(uint64_t v)
{
    for (int i = 60; i >= 0; i -= 4)
    {
        int n = (v >> i) & 0xF;
        sbi_putchar(n < 10 ? '0' + n : 'a' + n - 10);
    }
}

void kputdec(unsigned long v)
{
    char buf[24];
    int i = 0;
    if (v == 0)
    {
        sbi_putchar('0');
        return;
    }
    while (v > 0 && i < 23)
    {
        buf[i++] = '0' + (v % 10);
        v /= 10;
    }
    while (i-- > 0)
        sbi_putchar(buf[i]);
}

uint64_t rdtime(void)
{
    uint64_t t;
    asm volatile("rdtime %0" : "=r"(t));
    return t;
}

#endif /* CONSOLE_FORMAT_H */
