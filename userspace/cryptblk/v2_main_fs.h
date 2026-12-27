/*
 * v2_main_fs.h - label-checked direct FS ops.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the
 * cryptblk single-TU build. Not standalone: relies on headers and
 * helpers included before its include site.
 */
#ifndef V2_MAIN_FS_H
#define V2_MAIN_FS_H

/* ---- Label-checked FS (FDs bound to the stamped sender). ---- */

/* Validate an fd for this sender: returns the files[] index, or -1. */
static int fd_lookup(crypt_state_t *st, unsigned long fd, unsigned long sender)
{
    unsigned long ino;
    if (!st || fd >= CR_FDS_MAX)
        return -1;
    if (!st->fds[fd].valid)
        return -1;
    if (st->fds[fd].owner_tid != sender)
        return -1; /* FDs are bound to their creator (v1-VFS discipline) */
    ino = st->fds[fd].ino;
    if (ino == CR_FILE_PROBE)
        return 0;
    if (ino == CR_FILE_BLK0)
        return 1;
    if (ino == CR_FILE_DISK)
        return 2;
    return -1;
}

static long fs_open(crypt_state_t *st, unsigned long file_id,
                    unsigned long caller_label, unsigned long sender)
{
    unsigned long f;
    int idx;
    if (!st)
        return -1;
    if (!st->vmk_valid)
        return CR_LOCKED; /* no VMK: every FS op fails closed */
    if (st->nfiles != 3)
        return -1; /* not mounted */
    idx = (file_id == CR_FILE_PROBE) ? 0 :
          (file_id == CR_FILE_BLK0) ? 1 :
          (file_id == CR_FILE_DISK) ? 2 : -1;
    if (idx < 0)
        return CR_NOTFOUND;
    /* Owner-label check BEFORE any I/O: non-owner => NOTFOUND, and the
     * disk counter below proves no I/O happened (leak leg). */
    if (st->files[idx].owner != CR_OWNER_ANY &&
        st->files[idx].owner != caller_label)
        return CR_NOTFOUND;
    for (f = 0; f < CR_FDS_MAX; f++) { /* bound: CR_FDS_MAX */
        if (!st->fds[f].valid) {
            st->fds[f].valid = 1;
            st->fds[f].ino = file_id;
            st->fds[f].owner_tid = sender;
            st->fds[f].owner_qube = caller_label;
            st->fds[f].off = 0;
            return (long)f;
        }
    }
    return CR_NOSPC;
}

static long fs_read_sec(crypt_state_t *st, unsigned long fd,
                        unsigned long sender, unsigned long sector,
                        uint8_t *out)
{
    int idx;
    if (!st || !out)
        return -1;
    if (!st->vmk_valid)
        return CR_LOCKED;
    idx = fd_lookup(st, fd, sender);
    if (idx != 0)
        return -1; /* probe only; blk0 raw reads use CR_FS_BLK0 */
    if (sector != (unsigned long)st->files[0].start)
        return CR_NOTFOUND; /* single-extent file: nothing else exists */
    return sec_read(st, sector, out);
}

static long fs_write_sec(crypt_state_t *st, unsigned long fd,
                         unsigned long sender, unsigned long sector,
                         const uint8_t *in)
{
    int idx;
    if (!st || !in)
        return -1;
    if (!st->vmk_valid)
        return CR_LOCKED;
    idx = fd_lookup(st, fd, sender);
    if (idx != 0)
        return -1; /* probe only; blk0 is a read-only device node */
    if (sector != (unsigned long)st->files[0].start)
        return CR_NOTFOUND;
    return sec_write(st, sector, in);
}

static long fs_close(crypt_state_t *st, unsigned long fd, unsigned long sender)
{
    if (fd_lookup(st, fd, sender) < 0)
        return -1;
    st->fds[fd].valid = 0;
    return 0;
}

#endif /* V2_MAIN_FS_H */
