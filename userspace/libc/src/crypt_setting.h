/*
 * crypt_setting.h - SHA-crypt setting parser.
 *
 * Verbatim split from crypt.c; included only by crypt.c in the libc
 * single-TU build. Not standalone: shares digest cores, tables and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_CRYPT_SETTING_H
#define LIBC_CRYPT_SETTING_H

/* Parse "$5$rounds=N$salt$" / "$5$salt$" / "$6$...". Returns 0 on
 * success, filling sha512 flag, rounds, salt and salt length. */
static int ml_parse_setting(const char *setting, int *is512,
                            unsigned long *rounds, char *salt,
                            size_t *saltlen) {
    const char *p;
    size_t n;
    if (!setting || setting[0] != '$') return -1;
    if (setting[1] == '5') *is512 = 0;
    else if (setting[1] == '6') *is512 = 1;
    else return -1;
    if (setting[2] != '$') return -1;
    p = setting + 3;
    *rounds = 5000;
    if (strncmp(p, "rounds=", 7) == 0) {
        char *end = 0;
        unsigned long r;
        p += 7;
        r = strtoul(p, &end, 10);
        if (!end || end == p || *end != '$') return -1;
        if (r < 1000) r = 1000;
        if (r > 999999999ul) r = 999999999ul;
        *rounds = r;
        p = end + 1;
    }
    /* Salt: up to 16 chars of [./0-9A-Za-z], ends at '$' or NUL. */
    n = 0;
    while (*p && *p != '$' && n < 16) {
        char c = *p;
        int ok = (c == '.' || c == '/') || (c >= '0' && c <= '9') ||
                 (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        if (!ok) return -1;
        salt[n++] = c;
        p++;
    }
    if (*p && *p != '$') {
        /* Overlong salt: must still be valid chars; skip to end. */
        while (*p && *p != '$') {
            char c = *p;
            int ok = (c == '.' || c == '/') || (c >= '0' && c <= '9') ||
                     (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
            if (!ok) return -1;
            p++;
        }
    }
    salt[n] = '\0';
    *saltlen = n;
    return 0;
}

#endif /* LIBC_CRYPT_SETTING_H */
