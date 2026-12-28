/*
 * v2_main_format.h - decimal and hex audit formatters and notify helper.
 *
 * Verbatim split from qrexec_server/v2_main.c; included only by v2_main.c in the qrexec single-TU build.
 */
#ifndef QREXEC_FORMAT_H
#define QREXEC_FORMAT_H

/* u_ecall3/u_putc/u_puts/u_send/u_recv/u_reply live in services/v2_uabi.h;
 * the decimal and hex formatters below are this file's audit-line helpers. */
static void u_putdec(long v)
{
    if (v < 0) {
        u_putc('-');
        v = -v;
    }
    if (v >= 10)
        u_putdec(v / 10); /* bound: <=20 digits */
    u_putc((char)('0' + (v % 10)));
}

static void u_puthex64(uint64_t v)
{
    int i;
    u_putc('0');
    u_putc('x');
    for (i = 15; i >= 0; i--) { /* bound: 16 (hex digits) */
        unsigned d = (unsigned)((v >> (unsigned)(i * 4)) & 0xFUL);
        u_putc((char)(d < 10 ? '0' + d : 'a' + (d - 10)));
    }
}

static long u_notify(unsigned long t, unsigned long bits)
{
    return u_ecall3(V2_NOTIFY, (long)t, (long)bits, 0);
}

#endif /* QREXEC_FORMAT_H */
