/*
 * server_create.h - file creation and slot allocation.
 *
 * Verbatim split from server.c; included only by server.c in the
 * single-TU build (host tests include server.c as well). Not
 * standalone: shares file-scope tables and helpers.
 */
#ifndef VFS_SERVER_CREATE_H
#define VFS_SERVER_CREATE_H

int vfs_create(uint32_t caller, const char *name, uint32_t cap, uint32_t size,
               uint16_t color, uint16_t omode) {
    uint64_t now;
    if (!caller_ok(caller)) return -1;
    if (!vfs_name_ok(name)) return -1;
    if (size == 0 || size > VFS_MAX_FILE_SIZE) return -1;
    if (color >= 16) return -1;
    if ((omode & ~VFS_RW) != 0) return -1;
    if (!frame_cap_is_valid(cap, size)) return -1;
    if (vfs_find(name) >= 0) return -1; /* no duplicates / squatting */
    for (int i = 0; i < VFS_MAX_FILES; i++) {
        if (files[i].valid) continue;
        files[i].cap = cap;
        files[i].size = size;
        files[i].used = 0;
        files[i].color = color;
        files[i].omode = omode;
        files[i].owner = caller;
        strncpy(files[i].name, name, VFS_NAME_LEN);
        files[i].name[VFS_NAME_LEN] = '\0';
        files[i].valid = true;
        files[i].kind = 0;
        files[i].nlink = 1;
        files[i].target[0] = '\0';
        now = vfs_now();
        files[i].mtime = now;
        return 0;
    }
    return -1; /* table full: fail closed, no eviction */
}

#endif /* VFS_SERVER_CREATE_H */
