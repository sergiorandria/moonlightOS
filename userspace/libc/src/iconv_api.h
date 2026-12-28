/*
 * iconv_api.h - descriptor open and close.
 *
 * Verbatim split from iconv.c; included only by iconv.c in the
 * libc single-TU build. Not standalone: shares encoding types and
 * descriptor state defined in earlier unity headers.
 */
#ifndef LIBC_ICONV_API_H
#define LIBC_ICONV_API_H

iconv_t iconv_open(const char *to, const char *from) {
    ml_cd_t *cd;
    if (!to || !from) {
        errno = EINVAL;
        return (iconv_t)-1;
    }
    cd = malloc(sizeof(*cd));
    if (!cd) {
        errno = ENOMEM;
        return (iconv_t)-1;
    }
    if (ml_enc_of(from, &cd->from) != 0 ||
        ml_enc_of(to, &cd->to) != 0) {
        free(cd);
        errno = EINVAL;
        return (iconv_t)-1;
    }
    cd->have_pending = 0;
    cd->pending = 0;
    return cd;
}

int iconv_close(iconv_t cd) {
    if (!cd || cd == (iconv_t)-1) {
        errno = EBADF;
        return -1;
    }
    free(cd);
    return 0;
}

#endif /* LIBC_ICONV_API_H */
