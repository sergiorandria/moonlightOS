/*
 * sysvipc_core.h - shared IPC lock, id sequence and ftok.
 *
 * Verbatim split from sysvipc.c; included only by sysvipc.c in the libc
 * single-TU build. Not standalone: shares the IPC table lock, id
 * sequence and permission helpers defined in earlier unity headers.
 */
#ifndef LIBC_SYSVIPC_CORE_H
#define LIBC_SYSVIPC_CORE_H

#define ML_IPC_MAX 32

static pthread_mutex_t ml_ipc_mtx = {0, 0, 0, 0};
static int ml_ipc_seq = 1;

/* ================= ftok ================= */

key_t ftok(const char *path, int id) {
    struct stat st;
    if (!path) {
        errno = EINVAL;
        return -1;
    }
    if (stat(path, &st) != 0) return -1;
    return (key_t)(((st.st_ino & 0xFFFF) | ((st.st_dev & 0xFF) << 16) |
                    ((id & 0xFF) << 24)));
}

#endif /* LIBC_SYSVIPC_CORE_H */
