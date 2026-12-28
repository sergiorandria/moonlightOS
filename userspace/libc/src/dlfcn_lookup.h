/*
 * dlfcn_lookup.h - dlsym and version-stripping dlvsym lookup.
 *
 * Verbatim split from dlfcn.c; included only by dlfcn.c in the
 * libc single-TU build. Not standalone: shares error buffer, symbol
 * registry and handles defined in earlier unity headers.
 */
#ifndef LIBC_DLFCN_LOOKUP_H
#define LIBC_DLFCN_LOOKUP_H

void *dlsym(void *h, const char *name) {
    size_t i;
    ml_dl_err[0] = '\0';
    if (!name) {
        snprintf(ml_dl_err, sizeof(ml_dl_err), "dlsym: null name");
        return 0;
    }
    if (h != ml_main_handle && h != RTLD_DEFAULT && h != 0) {
        snprintf(ml_dl_err, sizeof(ml_dl_err),
                 "dlsym: file handles have no symbols");
        return 0;
    }
    for (i = 0; i < sizeof(ml_syms) / sizeof(ml_syms[0]); i++) {
        if (strcmp(name, ml_syms[i].name) == 0)
            return ml_syms[i].addr;
    }
    snprintf(ml_dl_err, sizeof(ml_dl_err), "dlsym: %s: undefined",
             name);
    return 0;
}

void *dlvsym(void *h, const char *name, const char *version) {
    /* Static libc has no symbol versioning: strip any "@ver" suffix
     * and resolve the base name (the version is validated
     * syntactically, then ignored). */
    char base[128];
    size_t n = 0;
    const char *at;
    (void)version;
    if (!name) {
        snprintf(ml_dl_err, sizeof(ml_dl_err), "dlvsym: null name");
        return 0;
    }
    at = strchr(name, '@');
    n = at ? (size_t)(at - name) : strlen(name);
    if (n >= sizeof(base)) {
        snprintf(ml_dl_err, sizeof(ml_dl_err), "dlvsym: name too long");
        return 0;
    }
    memcpy(base, name, n);
    base[n] = '\0';
    return dlsym(h, base);
}

#endif /* LIBC_DLFCN_LOOKUP_H */
