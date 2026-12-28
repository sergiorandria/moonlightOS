/*
 * ndbm_core.h - database layout, hash and bucket helpers.
 *
 * Verbatim split from ndbm.c; included only by ndbm.c in the libc
 * single-TU build. Not standalone: shares database layout, locking
 * and bucket helpers defined in earlier unity headers.
 */
#ifndef LIBC_NDBM_CORE_H
#define LIBC_NDBM_CORE_H

#define ML_DBM_MAGIC 0x44424D31u /* "DBM1" */
#define ML_DBM_BUCKET 512
#define ML_DBM_SLOTS 8
#define ML_DBM_NBUCKETS 64

typedef struct {
    uint32_t magic;
    uint32_t nbuckets;
    uint32_t count;
    uint32_t seq;
} ml_dbm_hdr_t;

typedef struct {
    uint32_t hash;
    uint32_t koff;
    uint32_t klen;
    uint32_t voff;
    uint32_t vlen;
    uint8_t used;
    uint8_t pad[3];
} ml_dbm_slot_t;

typedef struct {
    ml_dbm_slot_t slots[ML_DBM_SLOTS];
    uint8_t data[ML_DBM_BUCKET - ML_DBM_SLOTS * sizeof(ml_dbm_slot_t)];
} ml_dbm_bucket_t;

struct DBM {
    int fd;
    int err;
    uint32_t iter_b;
    uint32_t iter_s;
    datum cur;
};

static uint32_t ml_dbm_hash(const char *p, size_t n) {
    uint32_t h = 2166136261u;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= (unsigned char)p[i];
        h *= 16777619u;
    }
    return h ? h : 1;
}

static int ml_dbm_lock(DBM *db, short type) {
    struct flock fl;
    fl.l_type = type;
    fl.l_whence = SEEK_SET;
    fl.l_start = 0;
    fl.l_len = 0;
    fl.l_pid = 0;
    return fcntl(db->fd, F_SETLKW, &fl);
}

static int ml_dbm_unlock(DBM *db) {
    struct flock fl;
    fl.l_type = F_UNLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start = 0;
    fl.l_len = 0;
    fl.l_pid = 0;
    return fcntl(db->fd, F_SETLK, &fl);
}

static int ml_hdr(DBM *db, ml_dbm_hdr_t *h) {
    if (lseek(db->fd, 0, SEEK_SET) < 0) return -1;
    if (read(db->fd, h, sizeof(*h)) != (ssize_t)sizeof(*h)) return -1;
    if (h->magic != ML_DBM_MAGIC || h->nbuckets == 0) return -1;
    return 0;
}

static off_t ml_bpos(uint32_t b) {
    return (off_t)sizeof(ml_dbm_hdr_t) + (off_t)b * ML_DBM_BUCKET;
}

static int ml_bread(DBM *db, uint32_t b, ml_dbm_bucket_t *bk) {
    if (lseek(db->fd, ml_bpos(b), SEEK_SET) < 0) return -1;
    if (read(db->fd, bk, sizeof(*bk)) != (ssize_t)sizeof(*bk))
        return -1;
    return 0;
}

static int ml_bwrite(DBM *db, uint32_t b, const ml_dbm_bucket_t *bk) {
    if (lseek(db->fd, ml_bpos(b), SEEK_SET) < 0) return -1;
    if (write(db->fd, bk, sizeof(*bk)) != (ssize_t)sizeof(*bk))
        return -1;
    return 0;
}

#endif /* LIBC_NDBM_CORE_H */
