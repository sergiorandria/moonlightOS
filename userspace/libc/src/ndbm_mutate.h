/*
 * ndbm_mutate.h - store and delete operations.
 *
 * Verbatim split from ndbm.c; included only by ndbm.c in the libc
 * single-TU build. Not standalone: shares database layout, locking
 * and bucket helpers defined in earlier unity headers.
 */
#ifndef LIBC_NDBM_MUTATE_H
#define LIBC_NDBM_MUTATE_H

int dbm_store(DBM *db, datum key, datum content, int flags) {
    ml_dbm_bucket_t bk;
    int slot, b;
    uint32_t hash, i, doff;
    if (!db || !key.dptr || !content.dptr) {
        errno = EINVAL;
        return -1;
    }
    if (key.dsize + content.dsize + 8 > sizeof(bk.data)) {
        errno = E2BIG;
        return -1;
    }
    if (ml_dbm_lock(db, F_WRLCK) != 0) {
        db->err = errno;
        return -1;
    }
    hash = ml_dbm_hash(key.dptr, key.dsize);
    b = ml_find(db, hash, key.dptr, key.dsize, &bk, &slot);
    if (b < 0) {
        db->err = EIO;
        ml_dbm_unlock(db);
        return -1;
    }
    if (slot >= 0) {
        if (flags == DBM_INSERT) {
            errno = EEXIST;
            ml_dbm_unlock(db);
            return 1;
        }
        /* Replace: clear old slot, compact by rewrite. */
        memset(&bk.slots[slot], 0, sizeof(bk.slots[slot]));
    }
    /* Find a free slot and trailing data space. */
    slot = -1;
    for (i = 0; i < ML_DBM_SLOTS; i++) {
        if (!bk.slots[i].used) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0) {
        errno = ENOSPC;
        ml_dbm_unlock(db);
        return -1;
    }
    /* Data area: append after the highest used end. */
    doff = 0;
    for (i = 0; i < ML_DBM_SLOTS; i++) {
        ml_dbm_slot_t *s = &bk.slots[i];
        if (!s->used) continue;
        {
            uint32_t end = s->koff + s->klen;
            uint32_t vend = s->voff + s->vlen;
            if (end > doff) doff = end;
            if (vend > doff) doff = vend;
        }
    }
    if (doff + key.dsize + content.dsize > sizeof(bk.data)) {
        errno = ENOSPC;
        ml_dbm_unlock(db);
        return -1;
    }
    memcpy((char *)bk.data + doff, key.dptr, key.dsize);
    memcpy((char *)bk.data + doff + key.dsize, content.dptr,
           content.dsize);
    bk.slots[slot].used = 1;
    bk.slots[slot].hash = hash;
    bk.slots[slot].koff = doff;
    bk.slots[slot].klen = (uint32_t)key.dsize;
    bk.slots[slot].voff = doff + (uint32_t)key.dsize;
    bk.slots[slot].vlen = (uint32_t)content.dsize;
    if (ml_bwrite(db, (uint32_t)b, &bk) != 0) {
        db->err = EIO;
        ml_dbm_unlock(db);
        return -1;
    }
    ml_dbm_unlock(db);
    db->err = 0;
    return 0;
}

int dbm_delete(DBM *db, datum key) {
    ml_dbm_bucket_t bk;
    int slot, b;
    uint32_t hash;
    if (!db || !key.dptr) {
        errno = EINVAL;
        return -1;
    }
    if (ml_dbm_lock(db, F_WRLCK) != 0) {
        db->err = errno;
        return -1;
    }
    hash = ml_dbm_hash(key.dptr, key.dsize);
    b = ml_find(db, hash, key.dptr, key.dsize, &bk, &slot);
    if (b < 0 || slot < 0) {
        ml_dbm_unlock(db);
        return -1;
    }
    memset(&bk.slots[slot], 0, sizeof(bk.slots[slot]));
    if (ml_bwrite(db, (uint32_t)b, &bk) != 0) {
        db->err = EIO;
        ml_dbm_unlock(db);
        return -1;
    }
    ml_dbm_unlock(db);
    db->err = 0;
    return 0;
}

#endif /* LIBC_NDBM_MUTATE_H */
