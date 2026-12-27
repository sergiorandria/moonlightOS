/*
 * server_helpers.h - capability, name, lookup and message-name helpers.
 *
 * Verbatim split from server.c; included only by server.c in the
 * single-TU build (host tests include server.c as well). Not
 * standalone: shares file-scope tables and helpers.
 */
#ifndef VFS_SERVER_HELPERS_H
#define VFS_SERVER_HELPERS_H

static bool frame_cap_is_valid(uint32_t cptr, size_t len) {
#ifdef __CHERI_PURE_CAPABILITY__
    __capability void *c = (void *)(uintptr_t)cptr;
    if (!__builtin_cheri_tag_get(c)) return false;
    if (__builtin_cheri_length_get(c) < len) return false;
    return true;
#else
    return cptr != 0 && len > 0 && len <= VFS_MAX_FILE_SIZE;
#endif
}

/* Flat namespace, no directories: 1..31 chars of [A-Za-z0-9._-], no leading
 * '-' (shell flag confusion), always NUL-terminated by the copier. */
static bool vfs_name_ok(const char *name) {
    size_t n = 0;
    if (!name || name[0] == '\0' || name[0] == '-') return false;
    while (name[n] != '\0') {
        char c = name[n];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!ok) return false;
        n++;
        if (n > VFS_NAME_LEN) return false;
    }
    return n >= 1;
}

static int vfs_find(const char *name) {
    for (int i = 0; i < VFS_MAX_FILES; i++)
        if (files[i].valid && strcmp(files[i].name, name) == 0) return i;
    return -1;
}

/* Any open fd (any client) on this file? unlink refuses while open: no
 * use-after-unlink by construction. */
static bool vfs_is_open(int file_id) {
    for (uint32_t c = 0; c < VFS_MAX_CLIENTS; c++)
        for (int f = 0; f < VFS_FDS_PER_CLIENT; f++)
            if (fds[c][f].valid && fds[c][f].file_id == (uint32_t)file_id)
                return true;
    return false;
}

/* Copy a name out of message words, bounded by the kernel-validated word
 * count (length <= IPC_MSG_MAX so nbytes <= 240; clamped to 31 + NUL).
 * Returns false when the name is invalid. */
static bool vfs_msg_name(const ipc_msg_t *msg, char *out) {
    uint64_t nbytes;
    if (!msg || !out) return false;
    if (msg->length > IPC_MSG_MAX) return false;
    nbytes = (uint64_t)msg->length * 8u;
    if (nbytes > VFS_NAME_LEN) nbytes = VFS_NAME_LEN;
    if (nbytes > 0) memcpy(out, msg->words, (size_t)nbytes);
    out[nbytes] = '\0';
    return vfs_name_ok(out);
}

static uint64_t vfs_now(void) {
#ifdef __riscv
    uint64_t t = *(volatile uint64_t *)0x200BFF8u;
    __asm__ volatile("fence iorw,iorw" ::: "memory");
    return t;
#else
    return 0;
#endif
}

#endif /* VFS_SERVER_HELPERS_H */
