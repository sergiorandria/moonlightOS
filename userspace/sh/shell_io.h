/*
 * shell_io.h - output primitives, formatting, hexdump, Base64 and CRC-32.
 *
 * Verbatim split from shell_core.h; included only by shell_core.h after
 * the engine state and helpers it depends on. Not standalone.
 */
#ifndef SHELL_IO_H
#define SHELL_IO_H

/* Platform output hooks */
extern void shell_platform_write(const char *s, int len);

/* noinline on clang only: GCC rejects `inline` + `noinline`.  The target
 * build (clang) needs it so the output primitives are emitted once instead
 * of inlined into hundreds of call sites — that inlining cost ~23 KiB of
 * .text and the user image window is a hard 32 pages. */
#ifdef __clang__
#define SH_NOINLINE __attribute__((noinline))
#else
#define SH_NOINLINE
#endif

/* Output primitives */
static inline SH_NOINLINE void sh_putc(char c)
{
    if (sh_out_active.mode == OUT_TTY)
    {
        shell_platform_write(&c, 1);
    }
    else if (sh_out_active.mode == OUT_BUFFER)
    {
        if (sh_out_active.buf && sh_out_active.buf_pos < sh_out_active.buf_max - 1)
        {
            sh_out_active.buf[sh_out_active.buf_pos++] = c;
            sh_out_active.buf[sh_out_active.buf_pos] = '\0';
        }
    }
    else if (sh_out_active.mode == OUT_VFS_FILE)
    {
        if (sh_out_active.vfs_fd >= 0)
        {
            vfs_write_file(sh_out_active.vfs_fd, &c, 1, 1);
        }
    }
}

static inline SH_NOINLINE void sh_puts(const char *s)
{
    if (!s)
        return;
    if (sh_out_active.mode == OUT_TTY)
    {
        shell_platform_write(s, vfs_strlen(s));
    }
    else
    {
        while (*s)
            sh_putc(*s++);
    }
}

static inline void sh_print_ulong(unsigned long v)
{
    char buf[24];
    int i = 0;
    if (v == 0)
    {
        sh_putc('0');
        return;
    }
    while (v > 0 && i < 23)
    {
        buf[i++] = '0' + (v % 10);
        v /= 10;
    }
    while (i-- > 0)
        sh_putc(buf[i]);
}

static inline void sh_print_long(long v)
{
    if (v < 0)
    {
        sh_putc('-');
        sh_print_ulong((unsigned long)(-v));
    }
    else
    {
        sh_print_ulong((unsigned long)v);
    }
}

static inline void sh_print_hex(unsigned long v, int width)
{
    for (int i = width - 1; i >= 0; i--)
    {
        unsigned d = (v >> (i * 4)) & 0xF;
        sh_putc(d < 10 ? (char)('0' + d) : (char)('a' + d - 10));
    }
}

/* --- Buffer-oriented number formatting (printf, sort -n, ...) -----------
 * Render into a caller buffer and return the length. Kept separate from the
 * sh_print_* family so a field can be measured before it is padded.
 *
 * noinline: these are called from several printf specifier arms; inlining
 * each copy costs several KiB of .text and the user image window is a hard
 * 32 pages. */
static inline SH_NOINLINE int sh_fmt_ulong(char *buf, unsigned long v)
{
    char tmp[24];
    int n = 0, i = 0;
    if (v == 0)
        tmp[n++] = '0';
    while (v > 0 && n < 23)
    {
        tmp[n++] = (char)('0' + (v % 10));
        v /= 10;
    }
    while (n > 0)
        buf[i++] = tmp[--n];
    buf[i] = '\0';
    return i;
}

static inline SH_NOINLINE int sh_fmt_long(char *buf, long v)
{
    int i = 0;
    unsigned long u;
    if (v < 0)
    {
        buf[i++] = '-';
        u = (unsigned long)(-(v + 1)) + 1ul;
    }
    else
    {
        u = (unsigned long)v;
    }
    return i + sh_fmt_ulong(buf + i, u);
}

static inline SH_NOINLINE int sh_fmt_hex(char *buf, unsigned long v, int upper)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[17];
    int n = 0, i = 0;
    if (v == 0)
        tmp[n++] = '0';
    while (v > 0 && n < 16)
    {
        tmp[n++] = digits[v & 0xFu];
        v >>= 4;
    }
    while (n > 0)
        buf[i++] = tmp[--n];
    buf[i] = '\0';
    return i;
}

/* Emit `s` (length `len`) in a field of `width`, honouring printf's '-'
 * (left align) and '0' (zero pad) flags.  A leading sign stays left of the
 * zero padding. */
static inline SH_NOINLINE void sh_emit_field(const char *s, int len, int width, int left, int zero)
{
    int pad = width > len ? width - len : 0;
    int sign = (len > 0 && (s[0] == '-' || s[0] == '+')) ? 1 : 0;
    if (left)
    {
        for (int i = 0; i < len; i++)
            sh_putc(s[i]);
        for (int i = 0; i < pad; i++)
            sh_putc(' ');
        return;
    }
    if (sign)
        sh_putc(s[0]);
    char pc = zero ? '0' : ' ';
    for (int i = 0; i < pad; i++)
        sh_putc(pc);
    for (int i = sign; i < len; i++)
        sh_putc(s[i]);
}

static inline void sh_print_size(uint32_t bytes)
{
    if (bytes < 1024)
    {
        sh_print_ulong(bytes);
        sh_putc('B');
    }
    else if (bytes < 1024 * 1024)
    {
        sh_print_ulong(bytes / 1024);
        sh_putc('.');
        sh_print_ulong((bytes % 1024) * 10 / 1024);
        sh_putc('K');
    }
    else
    {
        sh_print_ulong(bytes / (1024 * 1024));
        sh_putc('.');
        sh_print_ulong(((bytes % (1024 * 1024)) * 10) / (1024 * 1024));
        sh_putc('M');
    }
}

/* Classic hexdump */
static inline void sh_hexdump(const char *data, int len)
{
    int off = 0;
    while (off < len)
    {
        int row = len - off > 16 ? 16 : len - off;
        sh_print_hex((unsigned long)off, 4);
        sh_puts(": ");
        for (int i = 0; i < 16; i++)
        {
            if (i < row)
            {
                sh_print_hex((unsigned char)data[off + i], 2);
            }
            else
            {
                sh_puts("  ");
            }
            sh_putc(i == 7 ? '-' : ' ');
        }
        sh_puts(" |");
        for (int i = 0; i < row; i++)
        {
            char c = data[off + i];
            sh_putc(c >= 0x20 && c < 0x7f ? c : '.');
        }
        sh_puts("|\n");
        off += row;
    }
}

/* Base64 encoding / decoding table */
static const char b64_table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static inline int sh_base64_encode(const char *src, int len, char *out, int max_out)
{
    int i = 0, j = 0;
    while (i < len && j < max_out - 4)
    {
        uint32_t a = (unsigned char)src[i++];
        uint32_t b = i < len ? (unsigned char)src[i++] : 0;
        uint32_t c = i < len ? (unsigned char)src[i++] : 0;
        uint32_t triple = (a << 16) | (b << 8) | c;

        out[j++] = b64_table[(triple >> 18) & 0x3F];
        out[j++] = b64_table[(triple >> 12) & 0x3F];
        out[j++] = (i > len + 1) ? '=' : b64_table[(triple >> 6) & 0x3F];
        out[j++] = (i > len) ? '=' : b64_table[triple & 0x3F];
    }
    out[j] = '\0';
    return j;
}

static inline int sh_b64_val(char c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (c >= '0' && c <= '9')
        return c - '0' + 52;
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}

static inline int sh_base64_decode(const char *src, int len, char *out, int max_out)
{
    int i = 0, j = 0;
    while (i < len && j < max_out - 3)
    {
        while (i < len && (src[i] == ' ' || src[i] == '\n' || src[i] == '\r'))
            i++;
        if (i >= len)
            break;
        int a = sh_b64_val(src[i++]);
        int b = i < len ? sh_b64_val(src[i++]) : -1;
        int c = i < len ? sh_b64_val(src[i++]) : -1;
        int d = i < len ? sh_b64_val(src[i++]) : -1;
        if (a < 0 || b < 0)
            break;

        out[j++] = (char)((a << 2) | (b >> 4));
        if (c >= 0 && j < max_out)
            out[j++] = (char)(((b & 0xF) << 4) | (c >> 2));
        if (d >= 0 && j < max_out)
            out[j++] = (char)(((c & 0x3) << 6) | d);
    }
    out[j] = '\0';
    return j;
}

/* IEEE 802.3 CRC-32 calculation */
static inline uint32_t sh_crc32(const char *data, int len)
{
    uint32_t crc = 0xFFFFFFFF;
    for (int i = 0; i < len; i++)
    {
        uint8_t byte = (uint8_t)data[i];
        crc ^= byte;
        for (int j = 0; j < 8; j++)
        {
            uint32_t mask = -(crc & 1);
            crc = (crc >> 1) ^ (0xEDB88320 & mask);
        }
    }
    return ~crc;
}

#endif /* SHELL_IO_H */
