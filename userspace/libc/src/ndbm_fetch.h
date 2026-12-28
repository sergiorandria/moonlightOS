/*
 * ndbm_fetch.h - key lookup and fetch.
 *
 * Verbatim split from ndbm.c; included only by ndbm.c in the libc
 * single-TU build. Not standalone: shares database layout, locking
 * and bucket helpers defined in earlier unity headers.
 */
#ifndef LIBC_NDBM_FETCH_H
#define LIBC_NDBM_FETCH_H

static int ml_find(DBM *db, uint32_t hash, const char *key, size_t klen,
                   ml_dbm_bucket_t *bk, int *slot_out) {
    ml_dbm_hdr_t h;
    uint32_t b, i;
    if (ml_hdr(db, &h) != 0) return -1;
    b = hash % h.nbuckets;
    if (ml_bread(db, b, bk) != 0) return -1;
    for (i = 0; i < ML_DBM_SLOTS; i++) {
        ml_dbm_slot_t *s = &bk->slots[i];
        if (!s->used || s->hash != hash || s->klen != klen) continue;
        if (s->koff + s->klen > sizeof(bk->data)) continue;
        if (memcmp((char *)bk->data + s->koff, key, klen) == 0) {
            *slot_out = (int)i;
            return (int)b;
        }
    }
    *slot_out = -1;
    return (int)b;
}

datum dbm_fetch(DBM *db, datum key) {
    datum r = {0, 0};
    ml_dbm_bucket_t bk;
    int slot;
    uint32_t hash;
    if (!db || !key.dptr) {
        if (db) db->err = EINVAL;
        errno = EINVAL;
        return r;
    }
    if (ml_dbm_lock(db, F_RDLCK) != 0) {
        db->err = errno;
        return r;
    }
    hash = ml_dbm_hash(key.dptr, key.dsize);
    if (ml_find(db, hash, key.dptr, key.dsize, &bk, &slot) < 0 || slot < 0) {
        ml_dbm_unlock(db);
        return r;
    }
    {
        ml_dbm_slot_t *s = &bk.slots[slot];
        char *p = malloc(s->vlen ? s->vlen : 1);
        if (!p) {
            db->err = ENOMEM;
            ml_dbm_unlock(db);
            return r;
        }
        memcpy(p, (char *)bk.data + s->voff, s->vlen);
        r.dptr = p;
        r.dsize = s->vlen;
    }
    ml_dbm_unlock(db);
    db->err = 0;
    return r;
}

#endif /* LIBC_NDBM_FETCH_H */
