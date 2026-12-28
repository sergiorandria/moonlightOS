/*
 * ndbm_misc.h - error accessors, file numbers and ordering.
 *
 * Verbatim split from ndbm.c; included only by ndbm.c in the libc
 * single-TU build. Not standalone: shares database layout, locking
 * and bucket helpers defined in earlier unity headers.
 */
#ifndef LIBC_NDBM_MISC_H
#define LIBC_NDBM_MISC_H

int dbm_error(DBM *db) { return db ? db->err : 0; }

int dbm_clearerr(DBM *db) {
    if (!db) {
        errno = EINVAL;
        return -1;
    }
    db->err = 0;
    return 0;
}

int dbm_dirfno(DBM *db) {
    if (!db) {
        errno = EINVAL;
        return -1;
    }
    return db->fd;
}

int dbm_pagfno(DBM *db) {
    if (!db) {
        errno = EINVAL;
        return -1;
    }
    return db->fd;
}

long dbm_forder(DBM *db, datum key) {
    ml_dbm_bucket_t bk;
    int slot;
    uint32_t hash;
    long off;
    if (!db || !key.dptr) {
        errno = EINVAL;
        return -1;
    }
    hash = ml_dbm_hash(key.dptr, key.dsize);
    if (ml_find(db, hash, key.dptr, key.dsize, &bk, &slot) < 0 ||
        slot < 0)
        return -1;
    off = (long)(hash % ML_DBM_NBUCKETS);
    return off * ML_DBM_BUCKET + slot;
}

#endif /* LIBC_NDBM_MISC_H */
