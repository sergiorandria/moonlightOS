/*
 * ndbm_open.h - database open and close.
 *
 * Verbatim split from ndbm.c; included only by ndbm.c in the libc
 * single-TU build. Not standalone: shares database layout, locking
 * and bucket helpers defined in earlier unity headers.
 */
#ifndef LIBC_NDBM_OPEN_H
#define LIBC_NDBM_OPEN_H

DBM *dbm_open(const char *file, int flags, int mode) {
    DBM *db;
    char path[256];
    ml_dbm_hdr_t h;
    size_t n;
    if (!file) {
        errno = EINVAL;
        return 0;
    }
    n = strlen(file);
    if (n + 4 >= sizeof(path)) {
        errno = ENAMETOOLONG;
        return 0;
    }
    memcpy(path, file, n);
    memcpy(path + n, ".db", 4);
    db = calloc(1, sizeof(*db));
    if (!db) return 0;
    db->fd = open(path, flags | O_RDWR | O_CREAT, mode);
    if (db->fd < 0) {
        free(db);
        return 0;
    }
    if (ml_dbm_lock(db, F_WRLCK) != 0) {
        close(db->fd);
        free(db);
        return 0;
    }
    if (ml_hdr(db, &h) != 0) {
        /* Fresh file: write header + zero buckets. */
        ml_dbm_bucket_t zero;
        uint32_t b;
        memset(&h, 0, sizeof(h));
        h.magic = ML_DBM_MAGIC;
        h.nbuckets = ML_DBM_NBUCKETS;
        memset(&zero, 0, sizeof(zero));
        if (lseek(db->fd, 0, SEEK_SET) < 0 ||
            write(db->fd, &h, sizeof(h)) != (ssize_t)sizeof(h)) {
            ml_dbm_unlock(db);
            close(db->fd);
            free(db);
            return 0;
        }
        for (b = 0; b < h.nbuckets; b++)
            if (ml_bwrite(db, b, &zero) != 0) {
                ml_dbm_unlock(db);
                close(db->fd);
                free(db);
                return 0;
            }
    }
    ml_dbm_unlock(db);
    db->err = 0;
    return db;
}

void dbm_close(DBM *db) {
    if (!db) return;
    close(db->fd);
    free(db->cur.dptr);
    free(db);
}

#endif /* LIBC_NDBM_OPEN_H */
