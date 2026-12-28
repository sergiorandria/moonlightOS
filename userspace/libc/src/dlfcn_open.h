/*
 * dlfcn_open.h - file validation in dlopen and handle validation in dlclose.
 *
 * Verbatim split from dlfcn.c; included only by dlfcn.c in the
 * libc single-TU build. Not standalone: shares error buffer, symbol
 * registry and handles defined in earlier unity headers.
 */
#ifndef LIBC_DLFCN_OPEN_H
#define LIBC_DLFCN_OPEN_H

void *dlopen(const char *path, int flags) {
    (void)flags;
    ml_dl_err[0] = '\0';
    if (!path) return ml_main_handle;
    /* Validate the named file: must exist and look like an ELF. */
    {
        int fd = open(path, O_RDONLY);
        char hdr[4];
        if (fd < 0) {
            snprintf(ml_dl_err, sizeof(ml_dl_err),
                     "dlopen: %s: no such file", path);
            return 0;
        }
        if (read(fd, hdr, 4) != 4 || hdr[0] != 0x7F ||
            hdr[1] != 'E' || hdr[2] != 'L' || hdr[3] != 'F') {
            close(fd);
            snprintf(ml_dl_err, sizeof(ml_dl_err),
                     "dlopen: %s: not a shared object", path);
            return 0;
        }
        close(fd);
        /* ELF objects exist but relocation needs a dynamic loader,
         * which this target does not ship: report it precisely. */
        snprintf(ml_dl_err, sizeof(ml_dl_err),
                 "dlopen: %s: dynamic loading not supported", path);
        return 0;
    }
}

int dlclose(void *h) {
    if (h != ml_main_handle && h != ml_file_handle && h != 0) {
        snprintf(ml_dl_err, sizeof(ml_dl_err), "dlclose: bad handle");
        errno = EINVAL;
        return -1;
    }
    return 0;
}

#endif /* LIBC_DLFCN_OPEN_H */
