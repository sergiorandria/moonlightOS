/*
 * wctype_case.h - Latin-1 case conversion.
 *
 * Verbatim split from wctype.c; included only by wctype.c in the
 * libc single-TU build. Not standalone: shares classification table
 * and flag helper defined in earlier unity headers.
 */
#ifndef LIBC_WCTYPE_CASE_H
#define LIBC_WCTYPE_CASE_H

/* Latin-1 case pairs (ASCII handled inline for speed). */
wint_t towlower(wint_t c) {
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 32;
    return c;
}

wint_t towupper(wint_t c) {
    if (c >= 'a' && c <= 'z') return c - 32;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;
    if (c == 0xFF) return 0x178; /* ÿ -> Ÿ (only Latin-1 growth) */
    return c;
}

#endif /* LIBC_WCTYPE_CASE_H */
