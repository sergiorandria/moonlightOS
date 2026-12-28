/*
 * crypt_api.h - crypt and crypt_r entry points.
 *
 * Verbatim split from crypt.c; included only by crypt.c in the libc
 * single-TU build. Not standalone: shares digest cores, tables and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_CRYPT_API_H
#define LIBC_CRYPT_API_H

char *crypt_r(const char *key, const char *setting,
              struct crypt_data *data) {
    if (!key || !setting || !data) {
        errno = EINVAL;
        return 0;
    }
    data->initialized = 1;
    if (!ml_sha_crypt(key, setting, data->output, sizeof(data->output))) {
        strcpy(data->output, "*0");
        return data->output;
    }
    return data->output;
}

char *crypt(const char *key, const char *setting) {
    static char ml_crypt_out[256];
    struct crypt_data cd;
    if (!key || !setting) {
        errno = EINVAL;
        return 0;
    }
    if (!ml_sha_crypt(key, setting, ml_crypt_out, sizeof(ml_crypt_out))) {
        strcpy(ml_crypt_out, "*0");
        return ml_crypt_out;
    }
    (void)cd;
    return ml_crypt_out;
}

#endif /* LIBC_CRYPT_API_H */
