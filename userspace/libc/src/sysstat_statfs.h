/*
 * sysstat_statfs.h - statfs and fstatfs mapping over statvfs.
 *
 * Verbatim split from sysstat.c; included only by sysstat.c in the
 * libc single-TU build. Not standalone: shares process-local state
 * and helpers declared in sysstat.c and earlier unity headers.
 */
#ifndef LIBC_SYSSTAT_STATFS_H
#define LIBC_SYSSTAT_STATFS_H

/* ---- statfs/fstatfs (flat-VFS geometry via statvfs) ---- */

#define ML_TMPFS_MAGIC 0x01021994L

static void ml_statfs_map(const struct statvfs *sv, struct statfs *st) {
    memset(st, 0, sizeof(*st));
    st->f_type = ML_TMPFS_MAGIC;
    st->f_bsize = (long)sv->f_bsize;
    st->f_blocks = (long)sv->f_blocks;
    st->f_bfree = (long)sv->f_bfree;
    st->f_bavail = (long)sv->f_bavail;
    st->f_files = (long)sv->f_files;
    st->f_ffree = (long)sv->f_ffree;
    st->f_fsid.__val[0] = 1;
    st->f_fsid.__val[1] = 0;
    st->f_namelen = (long)sv->f_namemax;
    st->f_frsize = (long)sv->f_frsize;
    st->f_flags = ST_NOSUID;
}

int statfs(const char *path, struct statfs *st) {
    struct stat s;
    struct statvfs sv;
    if (!path || !st) {
        errno = EINVAL;
        return -1;
    }
    /* Root always exists (mirrors statvfs); anything else must stat. */
    if (stat(path, &s) != 0) {
        if (!(strcmp(path, "/") == 0 || strcmp(path, ".") == 0)) return -1;
    }
    if (statvfs("/", &sv) != 0) return -1;
    ml_statfs_map(&sv, st);
    return 0;
}

int fstatfs(int fd, struct statfs *st) {
    struct stat s;
    struct statvfs sv;
    if (!st) {
        errno = EINVAL;
        return -1;
    }
    if (fstat(fd, &s) != 0) return -1; /* validates the fd */
    if (statvfs("/", &sv) != 0) return -1;
    ml_statfs_map(&sv, st);
    return 0;
}

#endif /* LIBC_SYSSTAT_STATFS_H */
