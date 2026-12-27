/*
 * server_namespace.h - namespace nodes: dirs, symlinks, fifos, hardlinks.
 *
 * Verbatim split from server.c; included only by server.c in the
 * single-TU build (host tests include server.c as well). Not
 * standalone: shares file-scope tables and helpers.
 */
#ifndef VFS_SERVER_NAMESPACE_H
#define VFS_SERVER_NAMESPACE_H

/* ---- namespace nodes: dirs, symlinks, fifos, hardlinks ---- */

static int vfs_node_alloc(uint32_t caller, const char *name, uint8_t kind) {
    uint64_t now = vfs_now();
    int i;
    if (!caller_ok(caller)) return -1;
    if (!vfs_name_ok(name)) return -1;
    if (kind > 3) return -1;
    if (vfs_find(name) >= 0) return -1;
    for (i = 0; i < VFS_MAX_FILES; i++) {
        if (files[i].valid) continue;
        memset(&files[i], 0, sizeof(files[i]));
        strncpy(files[i].name, name, VFS_NAME_LEN);
        files[i].name[VFS_NAME_LEN] = '\0';
        files[i].valid = true;
        files[i].kind = kind;
        files[i].nlink = 1;
        files[i].owner = caller;
        files[i].omode = VFS_RW;
        files[i].mtime = now;
        return 0;
    }
    return -1;
}

int vfs_mkdir(uint32_t caller, const char *name) {
    return vfs_node_alloc(caller, name, 1);
}

int vfs_mkfifo(uint32_t caller, const char *name) {
    return vfs_node_alloc(caller, name, 3);
}

int vfs_symlink(uint32_t caller, const char *target, const char *name) {
    size_t n = 0;
    int rc;
    if (!target) return -1;
    while (target[n] != '\0') {
        n++;
        if (n > VFS_NAME_LEN) return -1;
    }
    if (n == 0) return -1;
    rc = vfs_node_alloc(caller, name, 2);
    if (rc != 0) return rc;
    {
        int id = vfs_find(name);
        const char *base = target;
        size_t i, start = 0;
        if (id < 0) return -1;
        /* Store the basename (flat namespace). */
        for (i = 0; target[i] != '\0'; i++)
            if (target[i] == '/') start = i + 1;
        strncpy(files[id].target, target + start, VFS_NAME_LEN);
        files[id].target[VFS_NAME_LEN] = '\0';
        (void)base;
    }
    return 0;
}

int vfs_link(uint32_t caller, const char *oldp, const char *newp) {
    int id;
    if (!caller_ok(caller)) return -1;
    if (!vfs_name_ok(oldp) || !vfs_name_ok(newp)) return -1;
    if (vfs_find(newp) >= 0) return -1;
    id = vfs_find(oldp);
    if (id < 0) return -1;
    if (files[id].kind == 1) return -1; /* no dir hardlinks */
    if (files[id].owner != caller) return -1; /* owner only, like unlink */
    if (files[id].nlink >= 8) return -1;
    for (int i = 0; i < VFS_MAX_FILES; i++) {
        if (files[i].valid) continue;
        files[i] = files[id];
        strncpy(files[i].name, newp, VFS_NAME_LEN);
        files[i].name[VFS_NAME_LEN] = '\0';
        files[id].nlink++;
        files[i].nlink = files[id].nlink;
        return 0;
    }
    return -1;
}

/* Resolve symlinks (bounded: at most 8 hops, ELOOP beyond). Follows only
 * when follow is true. Returns file id or -1. */
static int vfs_resolve_name(const char *name, bool follow) {
    char cur[VFS_NAME_LEN + 1];
    int hops = 0;
    strncpy(cur, name, VFS_NAME_LEN);
    cur[VFS_NAME_LEN] = '\0';
    for (;;) {
        int id = vfs_find(cur);
        if (id < 0) return -1;
        if (files[id].kind != 2 || !follow) return id;
        if (++hops > 8) return -2; /* ELOOP */
        strncpy(cur, files[id].target, VFS_NAME_LEN);
        cur[VFS_NAME_LEN] = '\0';
    }
}

int vfs_readlink(uint32_t caller, const char *name, char *out, size_t cap) {
    int id;
    size_t n;
    if (!caller_ok(caller)) return -1;
    if (!vfs_name_ok(name) || !out || cap == 0) return -1;
    id = vfs_find(name);
    if (id < 0) return -1;
    if (files[id].kind != 2) return -1;
    n = strlen(files[id].target);
    if (n >= cap) n = cap - 1;
    memcpy(out, files[id].target, n);
    out[n] = '\0';
    return (int)strlen(files[id].target);
}

int vfs_kind(uint32_t caller, const char *name) {
    int id;
    if (!caller_ok(caller)) return -1;
    if (!vfs_name_ok(name)) return -1;
    id = vfs_find(name);
    if (id < 0) return -1;
    return files[id].kind;
}

#endif /* VFS_SERVER_NAMESPACE_H */
