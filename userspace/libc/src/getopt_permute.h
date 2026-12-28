/*
 * getopt_permute.h - pending non-option exchange and option test.
 *
 * Verbatim split from getopt.c; included only by getopt.c in the
 * libc single-TU build. Not standalone: shares getopt globals and
 * permutation state defined in earlier unity headers.
 */
#ifndef LIBC_GETOPT_PERMUTE_H
#define LIBC_GETOPT_PERMUTE_H

/* Rotate: [first,last) are pending non-options, [last,optind) scanned
 * options; swap the blocks so the non-options move after the options.
 * Unscanned argv[optind..] never moves (option/argument adjacency kept). */
static void go_exchange(char **argv, int optind) {
    int npre = go_last - go_first; /* pending non-options */
    int npost = optind - go_last;  /* scanned options */
    int i;
    if (npre == 0 || npost == 0) return;
    /* Three-reversal rotation over [go_first, optind). */
    for (i = 0; i < npre / 2; i++) {
        char *t = argv[go_first + i];
        argv[go_first + i] = argv[go_first + npre - 1 - i];
        argv[go_first + npre - 1 - i] = t;
    }
    for (i = 0; i < npost / 2; i++) {
        char *t = argv[go_last + i];
        argv[go_last + i] = argv[go_last + npost - 1 - i];
        argv[go_last + npost - 1 - i] = t;
    }
    for (i = 0; i < (npre + npost) / 2; i++) {
        char *t = argv[go_first + i];
        argv[go_first + i] = argv[go_first + npre + npost - 1 - i];
        argv[go_first + npre + npost - 1 - i] = t;
    }
    go_first += npost;
    go_last = optind;
}

static int go_isopt(const char *a) {
    return a[0] == '-' && a[1] != '\0';
}

#endif /* LIBC_GETOPT_PERMUTE_H */
