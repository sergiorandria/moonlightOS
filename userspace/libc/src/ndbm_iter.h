/*
 * ndbm_iter.h - key iteration helpers.
 *
 * Verbatim split from ndbm.c; included only by ndbm.c in the libc
 * single-TU build. Not standalone: shares database layout, locking
 * and bucket helpers defined in earlier unity headers.
 */
#ifndef LIBC_NDBM_ITER_H
#define LIBC_NDBM_ITER_H

static datum ml_key_at(DBM *db, uint32_t b, uint32_t s, datum *store) {
    ml_dbm_bucket_t bk;
    datum r = {0, 0};
    if (ml_bread(db, b, &bk) != 0) return r;
    if (s >= ML_DBM_SLOTS || !bk.slots[s].used) return r;
    {
        ml_dbm_slot_t *sl = &bk.slots[s];
        char *p = malloc(sl->klen ? sl->klen : 1);
        if (!p) return r;
        memcpy(p, (char *)bk.data + sl->koff, sl->klen);
        free(store->dptr);
        store->dptr = p;
        store->dsize = sl->klen;
        r = *store;
    }
    return r;
}

datum dbm_firstkey(DBM *db) {
    datum r = {0, 0};
    ml_dbm_hdr_t h;
    uint32_t b, s;
    if (!db) {
        errno = EINVAL;
        return r;
    }
    if (ml_dbm_lock(db, F_RDLCK) != 0) return r;
    if (ml_hdr(db, &h) != 0) {
        ml_dbm_unlock(db);
        return r;
    }
    for (b = 0; b < h.nbuckets; b++) {
        for (s = 0; s < ML_DBM_SLOTS; s++) {
            r = ml_key_at(db, b, s, &db->cur);
            if (r.dptr) {
                db->iter_b = b;
                db->iter_s = s;
                ml_dbm_unlock(db);
                return r;
            }
        }
    }
    ml_dbm_unlock(db);
    return r;
}

datum dbm_nextkey(DBM *db) {
    datum r = {0, 0};
    ml_dbm_hdr_t h;
    uint32_t b, s;
    if (!db) {
        errno = EINVAL;
        return r;
    }
    if (ml_dbm_lock(db, F_RDLCK) != 0) return r;
    if (ml_hdr(db, &h) != 0) {
        ml_dbm_unlock(db);
        return r;
    }
    b = db->iter_b;
    s = db->iter_s + 1;
    for (; b < h.nbuckets; b++, s = 0) {
        for (; s < ML_DBM_SLOTS; s++) {
            r = ml_key_at(db, b, s, &db->cur);
            if (r.dptr) {
                db->iter_b = b;
                db->iter_s = s;
                ml_dbm_unlock(db);
                return r;
            }
        }
    }
    ml_dbm_unlock(db);
    return r;
}

#endif /* LIBC_NDBM_ITER_H */
