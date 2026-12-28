/*
 * iconv_convert.h - iconv conversion loop and error handling.
 *
 * Verbatim split from iconv.c; included only by iconv.c in the
 * libc single-TU build. Not standalone: shares encoding types and
 * descriptor state defined in earlier unity headers.
 */
#ifndef LIBC_ICONV_CONVERT_H
#define LIBC_ICONV_CONVERT_H

size_t iconv(iconv_t cd0, char **inbuf, size_t *inleft, char **outbuf,
             size_t *outleft) {
    ml_cd_t *cd = cd0;
    size_t irrevs = 0;
    if (!cd || cd == (iconv_t)-1) {
        errno = EBADF;
        return (size_t)-1;
    }
    if (!inbuf || !*inbuf) {
        cd->have_pending = 0;
        return 0;
    }
    if (!inleft || !outbuf || !outleft) {
        errno = EINVAL;
        return (size_t)-1;
    }
    while (*inleft > 0) {
        const unsigned char *p =
            (const unsigned char *)*inbuf;
        const unsigned char *end = p + *inleft;
        const unsigned char *q = p;
        unsigned cp;
        int dr;
        size_t need;
        if (*outleft == 0) {
            errno = E2BIG;
            return (size_t)-1;
        }
        dr = ml_decode(cd, &q, end, &cp);
        if (dr == -EINVAL) {
            errno = EINVAL;
            return (size_t)-1;
        }
        if (dr == -EILSEQ) {
            errno = EILSEQ;
            return (size_t)-1;
        }
        need = ml_enc_len(cd, cp);
        if (need == 0) {
            errno = EILSEQ;
            return (size_t)-1;
        }
        if (*outleft < need) {
            errno = E2BIG;
            return (size_t)-1;
        }
        ml_encode(cd, cp, (unsigned char *)*outbuf);
        *inbuf += (q - p);
        *inleft -= (size_t)(q - p);
        *outbuf += need;
        *outleft -= need;
        (void)irrevs;
    }
    return irrevs;
}

#endif /* LIBC_ICONV_CONVERT_H */
