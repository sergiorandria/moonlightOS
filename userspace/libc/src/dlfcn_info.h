/*
 * dlfcn_info.h - dladdr reverse lookup and dlerror reporting.
 *
 * Verbatim split from dlfcn.c; included only by dlfcn.c in the
 * libc single-TU build. Not standalone: shares error buffer, symbol
 * registry and handles defined in earlier unity headers.
 */
#ifndef LIBC_DLFCN_INFO_H
#define LIBC_DLFCN_INFO_H

int dladdr(const void *addr, void *info) {
    struct Dl_info *d = info;
    size_t i;
    if (!addr || !info) return 0;
    for (i = 0; i < sizeof(ml_syms) / sizeof(ml_syms[0]); i++) {
        if (addr == ml_syms[i].addr) {
            d->dli_fname = "libc";
            d->dli_fbase = ml_main_handle;
            d->dli_sname = ml_syms[i].name;
            d->dli_saddr = ml_syms[i].addr;
            return 1;
        }
    }
    d->dli_fname = "app";
    d->dli_fbase = 0;
    d->dli_sname = 0;
    d->dli_saddr = 0;
    return 0;
}

char *dlerror(void) {
    static char ml_dl_last[128];
    if (ml_dl_err[0] == '\0') return 0;
    strncpy(ml_dl_last, ml_dl_err, sizeof(ml_dl_last) - 1);
    ml_dl_last[sizeof(ml_dl_last) - 1] = '\0';
    ml_dl_err[0] = '\0';
    return ml_dl_last;
}

#endif /* LIBC_DLFCN_INFO_H */
