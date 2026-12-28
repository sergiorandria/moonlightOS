/*
 * wctype_names.h - named class table, wctype lookup and translation descriptors.
 *
 * Verbatim split from wctype.c; included only by wctype.c in the
 * libc single-TU build. Not standalone: shares classification table
 * and flag helper defined in earlier unity headers.
 */
#ifndef LIBC_WCTYPE_NAMES_H
#define LIBC_WCTYPE_NAMES_H

static const struct {
    const char *name;
    int bit;
} ml_wc_names[] = {
    {"alnum", 0x03}, {"alpha", 0x01}, {"blank", 0x80}, {"cntrl", 0x100},
    {"digit", 0x02}, {"graph", 0x200}, {"lower", 0x10}, {"print", 0x40},
    {"punct", 0x400}, {"space", 0x04}, {"upper", 0x08}, {"xdigit", 0x20},
};

wctype_t wctype(const char *name) {
    size_t i;
    if (!name) return 0;
    for (i = 0; i < sizeof(ml_wc_names) / sizeof(ml_wc_names[0]); i++)
        if (strcmp(name, ml_wc_names[i].name) == 0)
            return ml_wc_names[i].bit;
    return 0;
}

int iswctype(wint_t c, wctype_t d) {
    unsigned f;
    if (d == 0) return 0;
    if (d == 0x100) return iswcntrl(c);
    if (d == 0x200) return iswgraph(c);
    if (d == 0x400) return iswpunct(c);
    f = ml_wc_flags(c);
    if (d == 0x03) return (f & 0x03) != 0;
    return (f & (unsigned)d) != 0;
}

wctrans_t wctrans(const char *name) {
    if (!name) return 0;
    if (strcmp(name, "tolower") == 0) return 1;
    if (strcmp(name, "toupper") == 0) return 2;
    return 0;
}

wint_t towctrans(wint_t c, wctrans_t d) {
    if (d == 1) return towlower(c);
    if (d == 2) return towupper(c);
    return c;
}

#endif /* LIBC_WCTYPE_NAMES_H */
