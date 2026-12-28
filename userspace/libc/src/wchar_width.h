/*
 * wchar_width.h - Unicode display width helpers.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_WIDTH_H
#define LIBC_WCHAR_WIDTH_H

/* ---- character width (Unicode 15 ranges, condensed) ---- */

static int ml_is_combining(unsigned c) {
    /* Combining marks / zero-width (representative blocks). */
    return (c >= 0x300 && c <= 0x36F) || (c >= 0x1AB0 && c <= 0x1AFF) ||
           (c >= 0x1DC0 && c <= 0x1DFF) || (c >= 0x20D0 && c <= 0x20FF) ||
           (c >= 0xFE20 && c <= 0xFE2F) || c == 0x200B || c == 0x200C ||
           c == 0x200D || c == 0xFEFF || (c >= 0xE0100 && c <= 0xE01EF);
}

static int ml_is_wide(unsigned c) {
    return (c >= 0x1100 && c <= 0x115F) || c == 0x2329 || c == 0x232A ||
           (c >= 0x2E80 && c <= 0x303E) || (c >= 0x3041 && c <= 0x33FF) ||
           (c >= 0x3400 && c <= 0x4DBF) || (c >= 0x4E00 && c <= 0xA4CF) ||
           (c >= 0xA960 && c <= 0xA97F) || (c >= 0xAC00 && c <= 0xD7FF) ||
           (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE10 && c <= 0xFE19) ||
           (c >= 0xFE30 && c <= 0xFE4F) || (c >= 0xFF00 && c <= 0xFF60) ||
           (c >= 0xFFE0 && c <= 0xFFE6) || (c >= 0x20000 && c <= 0x3FFFD);
}

int wcwidth(wchar_t c) {
    unsigned u = (unsigned)c;
    if (u == 0) return 0;
    if (u < 32 || (u >= 0x7F && u < 0xA0)) return -1;
    if (ml_is_combining(u)) return 0;
    if (ml_is_wide(u)) return 2;
    return 1;
}

int wcswidth(const wchar_t *s, size_t n) {
    size_t i;
    int w = 0;
    if (!s) return -1;
    for (i = 0; i < n && s[i]; i++) {
        int c = wcwidth(s[i]);
        if (c < 0) return -1;
        w += c;
    }
    return w;
}


#endif /* LIBC_WCHAR_WIDTH_H */
