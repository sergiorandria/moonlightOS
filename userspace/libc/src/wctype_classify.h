/*
 * wctype_classify.h - flag derivation and named wide classification predicates.
 *
 * Verbatim split from wctype.c; included only by wctype.c in the
 * libc single-TU build. Not standalone: shares classification table
 * and flag helper defined in earlier unity headers.
 */
#ifndef LIBC_WCTYPE_CLASSIFY_H
#define LIBC_WCTYPE_CLASSIFY_H

static unsigned ml_wc_flags(wint_t c) {
    if (c < 0 || c > 0x10FFFF) return 0;
    if (c < 256) return ml_wc_tab[c];
    /* Unicode White_Space past Latin-1 (explicit list). */
    switch (c) {
    case 0x1680:
    case 0x2000:
    case 0x2001:
    case 0x2002:
    case 0x2003:
    case 0x2004:
    case 0x2005:
    case 0x2006:
    case 0x2007:
    case 0x2008:
    case 0x2009:
    case 0x200A:
    case 0x2028:
    case 0x2029:
    case 0x202F:
    case 0x205F:
    case 0x3000:
        return 0x84; /* space + blank */
    default:
        return 0;
    }
}

int iswalpha(wint_t c) { return (ml_wc_flags(c) & 0x01) != 0; }
int iswdigit(wint_t c) { return (ml_wc_flags(c) & 0x02) != 0; }
int iswalnum(wint_t c) { return (ml_wc_flags(c) & 0x03) != 0; }
int iswspace(wint_t c) { return (ml_wc_flags(c) & 0x04) != 0; }
int iswupper(wint_t c) { return (ml_wc_flags(c) & 0x08) != 0; }
int iswlower(wint_t c) { return (ml_wc_flags(c) & 0x10) != 0; }
int iswxdigit(wint_t c) { return (ml_wc_flags(c) & 0x20) != 0; }
int iswprint(wint_t c) { return (ml_wc_flags(c) & 0x40) != 0; }
int iswblank(wint_t c) { return (ml_wc_flags(c) & 0x80) != 0; }

int iswcntrl(wint_t c) {
    if (c < 0 || c > 0x10FFFF) return 0;
    if (c < 256) return (ml_wc_tab[c] & 0x40) == 0;
    return 0;
}

int iswpunct(wint_t c) {
    unsigned f = ml_wc_flags(c);
    return (f & 0x40) && !(f & 0x03) && !(f & 0x04);
}

int iswgraph(wint_t c) {
    unsigned f = ml_wc_flags(c);
    return (f & 0x40) && !(f & 0x04) && c != ' ';
}

#endif /* LIBC_WCTYPE_CLASSIFY_H */
