/*
 * server_io.h - open, read, write, seek, truncate, unlink, stat and listing.
 *
 * Verbatim split from server.c; included only by server.c in the
 * single-TU build (host tests include server.c as well). Not
 * standalone: shares file-scope tables and helpers.
 */
#ifndef VFS_SERVER_IO_H
#define VFS_SERVER_IO_H

int vfs_open(uint32_t caller, const char *name, uint32_t rights) {
    int id;
    char base[VFS_NAME_LEN + 1];
    size_t i, start = 0;
    if (!caller_ok(caller)) return -1;
    if (!vfs_name_ok(name)) return -1;
    if (rights == 0 || (rights & ~VFS_RW) != 0) return -1;
    /* Symlinks resolve transparently on open (like Linux, no NOFOLLOW). */
    for (i = 0; name[i] != '\0'; i++)
        if (name[i] == '/') start = i + 1;
    strncpy(base, name + start, VFS_NAME_LEN);
    base[VFS_NAME_LEN] = '\0';
    id = vfs_resolve_name(base, true);
    if (id < -1) return -1; /* ELOOP counts as denied */
    if (id < 0) return -1;
    /* Allowed rights: owner always RW, others the file's omode. Requesting
     * more than allowed is denied (no silent downgrade: fail closed). */
    {
        uint32_t allowed =
            (files[id].owner == caller) ? VFS_RW : files[id].omode;
        if ((rights & ~allowed) != 0) return -1;
    }
    for (int fd = 0; fd < VFS_FDS_PER_CLIENT; fd++) {
        if (fds[caller][fd].valid) continue;
        fds[caller][fd].file_id = (uint32_t)id;
        fds[caller][fd].offset = 0;
        fds[caller][fd].rights = rights;
        fds[caller][fd].append = false;
        fds[caller][fd].valid = true;
        return fd;
    }
    return -1;
}

/* Resolve + rights-check one fd. Returns the file or NULL (denied). */
static vfs_file_t *vfs_resolve(uint32_t caller, int fd, uint32_t need,
                               vfs_fd_t **slot_out) {
    vfs_fd_t *slot;
    vfs_file_t *f;
    if (!caller_ok(caller)) return NULL;
    if (fd < 0 || fd >= VFS_FDS_PER_CLIENT) return NULL;
    slot = &fds[caller][fd];
    if (!slot->valid) return NULL; /* never opened, closed, or another's */
    if ((slot->rights & need) != need) return NULL;
    if (slot->file_id >= VFS_MAX_FILES) return NULL;
    f = &files[slot->file_id];
    if (!f->valid) return NULL; /* unlinked under us: fail closed */
    if (slot_out) *slot_out = slot;
    return f;
}

int vfs_read(uint32_t caller, int fd, void *buf, size_t len) {
    vfs_fd_t *slot;
    vfs_file_t *f = vfs_resolve(caller, fd, VFS_READ, &slot);
    uint32_t avail;
    if (!f) return -1;
    if (len == 0) return 0;
    if (!buf) return -1;
    /* Wrap-safe: offsets are maintained <= used <= size <= 1MB, and len is
     * clamped into that range before any pointer arithmetic. */
    if (slot->offset > f->used) return -1; /* invariant break: deny */
    avail = f->used - slot->offset;
    if ((uint64_t)len > avail) len = avail;
    if (len == 0) return 0; /* EOF: no cap touch, no error */
    if (!frame_cap_is_valid(f->cap, slot->offset + (uint32_t)len)) return -1;
#ifdef __CHERI_PURE_CAPABILITY__
    {
        __capability void *src = (void *)(uintptr_t)f->cap;
        __builtin_memcpy(buf, (void *)src + slot->offset, len);
    }
#else
    memcpy(buf, (void *)(uintptr_t)f->cap + slot->offset, len);
#endif
    slot->offset += (uint32_t)len;
    return (int)len;
}

int vfs_write(uint32_t caller, int fd, const void *buf, size_t len) {
    vfs_fd_t *slot;
    vfs_file_t *f = vfs_resolve(caller, fd, VFS_WRITE, &slot);
    uint32_t avail, end;
    if (!f) return -1;
    if (len == 0) return 0;
    if (!buf) return -1;
    /* O_APPEND: snap to EOF first (Linux: every write appends atomically;
     * single-hart M-mode makes the snap+write one critical section). */
    if (slot->append) slot->offset = f->used;
    /* Sparse-safe: seeking past EOF then writing must not expose stale
     * frame bytes in the hole (Linux holes read as zero). Zero-fill the
     * gap before extending used. */
    if (slot->offset > f->used) {
        uint32_t gap = slot->offset - f->used;
        if (!frame_cap_is_valid(f->cap, slot->offset)) return -1;
        memset((void *)(uintptr_t)f->cap + f->used, 0, gap);
    }
    if (slot->offset > f->size) return -1; /* invariant break: deny */
    avail = f->size - slot->offset;
    if ((uint64_t)len > avail) len = avail; /* truncate, never wrap/fail */
    if (len == 0) return 0; /* full: no cap touch, no error */
    if (!frame_cap_is_valid(f->cap, slot->offset + (uint32_t)len)) return -1;
#ifdef __CHERI_PURE_CAPABILITY__
    {
        __capability void *dst = (void *)(uintptr_t)f->cap;
        __builtin_memcpy((void *)dst + slot->offset, buf, len);
    }
#else
    memcpy((void *)(uintptr_t)f->cap + slot->offset, buf, len);
#endif
    end = slot->offset + (uint32_t)len;
    slot->offset = end;
    if (end > f->used) f->used = end;
    f->mtime = vfs_now();
    return (int)len;
}

int vfs_close(uint32_t caller, int fd) {
    if (!caller_ok(caller)) return -1;
    if (fd < 0 || fd >= VFS_FDS_PER_CLIENT) return -1;
    if (!fds[caller][fd].valid) return -1; /* double close: deny, loudly */
    fds[caller][fd].valid = false;
    fds[caller][fd].file_id = 0;
    fds[caller][fd].offset = 0;
    fds[caller][fd].rights = 0;
    fds[caller][fd].append = false;
    return 0;
}

/* Seek codes mirror SEEK_SET/CUR/END (linux_abi.h); kept local so the
 * server never includes OS-personality headers. */
#define VFS_SEEK_SET 0
#define VFS_SEEK_CUR 1
#define VFS_SEEK_END 2

/* Reposition an open fd. Any open fd may seek (no rights needed, like
 * Linux lseek). Range is [0, size]: seeking past EOF is allowed (holes
 * read as zero once written, see vfs_write zero-fill), seeking past the
 * fixed capacity or below zero is EINVAL territory (caller maps to it).
 * Offset stays wellformed (<= size) by construction. */
int vfs_seek(uint32_t caller, int fd, int64_t off, int whence,
             uint32_t *new_off) {
    vfs_fd_t *slot;
    vfs_file_t *f = vfs_resolve(caller, fd, 0, &slot);
    int64_t base, n;
    if (!f) return -1;
    if (whence == VFS_SEEK_SET) base = 0;
    else if (whence == VFS_SEEK_CUR) base = (int64_t)slot->offset;
    else if (whence == VFS_SEEK_END) base = (int64_t)f->used;
    else return -1;
    n = base + off; /* int64 + int64: no wrap */
    if (n < 0 || n > (int64_t)f->size) return -1;
    slot->offset = (uint32_t)n;
    if (new_off) *new_off = (uint32_t)n;
    return 0;
}

/* Truncate an open-for-write file to len (O_TRUNC, ftruncate). Shrinking
 * only moves used/offset; bytes past used are unreadable by construction.
 * Growing is rejected (no zero-fill obligation without a write). */
int vfs_truncate_fd(uint32_t caller, int fd, uint32_t len) {
    vfs_fd_t *slot;
    vfs_file_t *f = vfs_resolve(caller, fd, VFS_WRITE, &slot);
    if (!f) return -1;
    if (len > f->size) return -1;
    if (len > f->used) return -1;
    f->used = len;
    if (slot->offset > len) slot->offset = len;
    return 0;
}

/* O_APPEND flag for an open fd (set once at open time by the Linux layer). */
int vfs_set_append(uint32_t caller, int fd, bool on) {
    vfs_fd_t *slot;
    vfs_file_t *f = vfs_resolve(caller, fd, 0, &slot);
    if (!f) return -1;
    slot->append = on;
    return 0;
}

/* Unlink with dir-awareness: rmdir only removes dirs, plain unlink only
 * removes non-dirs. Hardlinked regs drop one link until the last name. */
int vfs_unlink(uint32_t caller, const char *name) {
    return vfs_unlink_at(caller, name, false);
}

int vfs_unlink_at(uint32_t caller, const char *name, bool dir_only) {
    int id;
    if (!caller_ok(caller)) return -1;
    if (!vfs_name_ok(name)) return -1;
    id = vfs_find(name);
    if (id < 0) return -1;
    if (dir_only && files[id].kind != 1) return -2; /* ENOTDIR */
    if (!dir_only && files[id].kind == 1) return -3; /* EISDIR */
    if (files[id].owner != caller) return -1; /* owner only */
    if (vfs_is_open(id)) return -1; /* no unlink-while-open */
    if (files[id].kind == 0 && files[id].nlink > 1) {
        /* Drop one link: decrement the shared count on every alias. */
        for (int i = 0; i < VFS_MAX_FILES; i++)
            if (files[i].valid && files[i].kind == 0 &&
                files[i].cap == files[id].cap && files[i].size == files[id].size &&
                files[i].owner == files[id].owner && files[i].nlink > 1)
                files[i].nlink--;
        memset(&files[id], 0, sizeof(files[id]));
        return 0;
    }
    memset(&files[id], 0, sizeof(files[id]));
    return 0;
}

int vfs_stat(uint32_t caller, const char *name, uint32_t *size_out,
             uint32_t *used_out) {
    int id;
    if (!caller_ok(caller)) return -1;
    if (!vfs_name_ok(name)) return -1;
    id = vfs_find(name);
    if (id < 0) return -1;
    if (size_out) *size_out = files[id].size;
    if (used_out) *used_out = files[id].used;
    return 0;
}

/* Full stat: kind, nlink, mtime for statx/dirents/timestamps. */
int vfs_stat_full(uint32_t caller, const char *name, uint32_t *size_out,
                  uint32_t *used_out, uint8_t *kind_out, uint32_t *nlink_out,
                  uint64_t *mtime_out) {
    int id;
    if (!caller_ok(caller)) return -1;
    if (!vfs_name_ok(name)) return -1;
    id = vfs_find(name);
    if (id < 0) return -1;
    if (size_out) *size_out = files[id].size;
    if (used_out) *used_out = files[id].used;
    if (kind_out) *kind_out = files[id].kind;
    if (nlink_out) *nlink_out = files[id].nlink;
    if (mtime_out) *mtime_out = files[id].mtime;
    return 0;
}

int vfs_set_mtime(uint32_t caller, const char *name, uint64_t ticks) {
    int id;
    if (!caller_ok(caller)) return -1;
    if (!vfs_name_ok(name)) return -1;
    id = vfs_find(name);
    if (id < 0) return -1;
    if (files[id].owner != caller) return -1;
    files[id].mtime = ticks;
    return 0;
}

/* First valid file at/after *cursor (for `ls` iteration). */
int vfs_list(int *cursor, char *name_out, uint32_t *size_out,
             uint32_t *used_out) {
    return vfs_list_full(cursor, name_out, size_out, used_out, 0, 0);
}

/* Full listing with kind + mtime for getdents64. */
int vfs_list_full(int *cursor, char *name_out, uint32_t *size_out,
                  uint32_t *used_out, uint8_t *kind_out,
                  uint64_t *mtime_out) {
    int i;
    if (!cursor || !name_out) return -1;
    for (i = *cursor; i < VFS_MAX_FILES; i++) {
        if (!files[i].valid) continue;
        strncpy(name_out, files[i].name, VFS_NAME_LEN);
        name_out[VFS_NAME_LEN] = '\0';
        if (size_out) *size_out = files[i].size;
        if (used_out) *used_out = files[i].used;
        if (kind_out) *kind_out = files[i].kind;
        if (mtime_out) *mtime_out = files[i].mtime;
        *cursor = i + 1;
        return 0;
    }
    return -1;
}

#endif /* VFS_SERVER_IO_H */
