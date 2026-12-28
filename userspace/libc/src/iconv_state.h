/*
 * iconv_state.h - encoding enum and conversion descriptor type.
 *
 * Verbatim split from iconv.c; included only by iconv.c in the
 * libc single-TU build. Not standalone: shares encoding types and
 * descriptor state defined in earlier unity headers.
 */
#ifndef LIBC_ICONV_STATE_H
#define LIBC_ICONV_STATE_H

typedef enum { ML_ENC_UTF8, ML_ENC_ASCII, ML_ENC_LATIN1, ML_ENC_UTF16LE,
               ML_ENC_UTF16BE, ML_ENC_UTF32LE, ML_ENC_UTF32BE } ml_enc_t;

typedef struct {
    ml_enc_t from;
    ml_enc_t to;
    unsigned pending; /* high surrogate held across calls (UTF-16) */
    int have_pending;
} ml_cd_t;

#endif /* LIBC_ICONV_STATE_H */
