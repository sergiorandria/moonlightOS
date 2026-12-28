/*
 * wchar_memstream.h - open_wmemstream bridge to stdio.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_MEMSTREAM_H
#define LIBC_WCHAR_MEMSTREAM_H

/* ---- open_wmemstream (kind-4 stream, backend in stdio.c) ---- */

FILE *open_wmemstream(wchar_t **ptr, size_t *len) {
    if (!ptr || !len) {
        errno = EINVAL;
        return 0;
    }
    return __ml_wmemstream_create(ptr, len);
}

#endif /* LIBC_WCHAR_MEMSTREAM_H */
