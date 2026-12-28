/*
 * dir_state.h - kernel getdents64 record layout.
 *
 * Verbatim split from dir.c; included only by dir.c in the libc
 * single-TU build. Not standalone: shares kernel dirent layout and
 * directory helpers defined in earlier unity headers.
 */
#ifndef LIBC_DIR_STATE_H
#define LIBC_DIR_STATE_H

typedef struct {
    unsigned long d_ino;
    long d_off;
    unsigned short d_reclen;
    unsigned char d_type;
    char d_name[32];
} ml_dirent64_t;

#endif /* LIBC_DIR_STATE_H */
