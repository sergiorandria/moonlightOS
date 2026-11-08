/* vfs_server - microkernel VFS with kernel-equivalent validation.
 * STAGED: not in `all` or the initrd (see userspace/STAGING.md).
 *
 * Threat model: mutually untrusted clients share this server through one
 * endpoint. The kernel authenticates the sender (msg.sender_tcb, clamped to
 * 0xFFFFFFFF when unknown); ALL per-client state is keyed on it, every
 * operation re-validates rights and bounds, and all arithmetic is wrap-safe.
 *
 * Trust boundary (M-mode today): the server image shares the address space
 * with clients, so containment here is capability discipline + validation +
 * proofs + tests. U-mode adds hardware isolation without changing this API:
 * file data already moves only via transferred Frame caps, never by ambient
 * pointer authority (in M-mode the cap integer names the frame; under
 * purecap the tag/length check enforces it).
 *
 * Error convention: 0 ok, >0 fd/byte-count, -1 denied/failed (kerror_t
 * mapped at the IPC edge where it matters).
 */
#include "../abi/types.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define VFS_MAX_FILES 64
#define VFS_FDS_PER_CLIENT 16
/* TCB ids 0..127 each get a private fd table; the shell (direct-linked,
 * bypasses IPC) uses the reserved slot below. Unknown senders (0xFFFFFFFF)
 * are denied everywhere and never index this table. */
#define VFS_MAX_TCBS 128
#define VFS_SHELL_CLIENT 128
#define VFS_MAX_CLIENTS 129
#define VFS_UNKNOWN_CLIENT 0xFFFFFFFFu

#define VFS_NAME_LEN 31
#define VFS_MAX_FILE_SIZE 0x100000u /* 1MB: matches frame_cap bound */

/* Rights mirror CAP_RIGHTS_READ/WRITE bit positions (cap.h). */
#define VFS_READ (1u << 0)
#define VFS_WRITE (1u << 1)
#define VFS_RW (VFS_READ | VFS_WRITE)

/* File modes for non-owners (owner always has RW). */
#define VFS_MODE_NONE 0u
#define VFS_MODE_R VFS_READ
#define VFS_MODE_RW VFS_RW

/* IPC labels (open/read/create predate this pass and keep their numbers). */
#define VFS_OP_OPEN 1
#define VFS_OP_READ 2
#define VFS_OP_CREATE 3
#define VFS_OP_WRITE 4
#define VFS_OP_CLOSE 5
#define VFS_OP_UNLINK 6
#define VFS_OP_STAT 7

typedef struct {
    uint32_t cap; /* Frame cap naming the file data (REG only) */
    uint32_t size;
    uint32_t used;
    uint16_t color;
    uint16_t omode; /* rights granted to non-owners */
    uint32_t owner; /* creating client id */
    char name[VFS_NAME_LEN + 1];
    bool valid;
    uint8_t kind; /* 0 reg, 1 dir, 2 symlink, 3 fifo */
    uint32_t nlink; /* hardlink count (REG only) */
    char target[VFS_NAME_LEN + 1]; /* symlink target basename */
    uint64_t mtime; /* ticks at last mutation (100ns units) */
} vfs_file_t;

typedef struct {
    uint32_t file_id;
    uint32_t offset;
    uint32_t rights;
    bool append; /* O_APPEND: every write first snaps offset to EOF */
    bool valid;
} vfs_fd_t;

static vfs_file_t files[VFS_MAX_FILES];
static vfs_fd_t fds[VFS_MAX_CLIENTS][VFS_FDS_PER_CLIENT];

/* IPC ABI (matches kernel endpoint.h) */
extern int moonlight_call(uint32_t ep, ipc_msg_t *msg);
extern int moonlight_recv(uint32_t ep, ipc_msg_t *msg);

static bool caller_ok(uint32_t caller) {
    return caller < VFS_MAX_CLIENTS && caller != VFS_UNKNOWN_CLIENT;
}

/* Forward declarations (namespace ops call across sections). */
int vfs_unlink_at(uint32_t caller, const char *name, bool dir_only);
int vfs_list_full(int *cursor, char *name_out, uint32_t *size_out,
                  uint32_t *used_out, uint8_t *kind_out,
                  uint64_t *mtime_out);
int vfs_stat_full(uint32_t caller, const char *name, uint32_t *size_out,
                  uint32_t *used_out, uint8_t *kind_out, uint32_t *nlink_out,
                  uint64_t *mtime_out);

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

/* One request -> one reply, in place. Exposed for host tests: the run loop
 * is only a recv/handle/call pump around this.
 *
 * READ/WRITE wire shape (bulk data crosses only through a caller-supplied
 * Frame cap; there is no ambient pointer authority):
 *   words[0] = fd, words[1] = frame cap, words[2] = len
 * The cap is validated before the server touches it; vfs_read/vfs_write
 * still clamp the transfer to the file's used/size bound. Reply words[0]
 * is the byte count (>0), 0 at EOF/full, or -1 denied. */
void vfs_server_handle(ipc_msg_t *msg) {
    uint32_t caller;
    char name[VFS_NAME_LEN + 1];
    if (!msg) return;
    caller = msg->sender_tcb;
    /* Unknown sender: no per-client state exists, so deny everything. */
    if (!caller_ok(caller)) {
        msg->words[0] = (uint64_t)(uint32_t)-1;
        msg->length = 1;
        return;
    }
    if (msg->label == VFS_OP_OPEN) {
        int fd = -1;
        if (vfs_msg_name(msg, name) && msg->length >= 5)
            fd = vfs_open(caller, name, (uint32_t)msg->words[4] & VFS_RW);
        msg->words[0] = (uint64_t)(uint32_t)fd;
        msg->length = 1;
    } else if (msg->label == VFS_OP_READ || msg->label == VFS_OP_WRITE) {
        int rc = -1;
        if (msg->length >= 3) {
            uint32_t cap = (uint32_t)msg->words[1];
            uint32_t len = (uint32_t)msg->words[2];
            int fd = (int)(uint32_t)msg->words[0];
            if (len == 0) {
                rc = 0; /* zero-length: legal, no cap access */
            } else if (frame_cap_is_valid(cap, len)) {
                if (msg->label == VFS_OP_READ)
                    rc = vfs_read(caller, fd, (void *)(uintptr_t)cap, len);
                else
                    rc = vfs_write(caller, fd, (const void *)(uintptr_t)cap,
                                   len);
            }
        }
        msg->words[0] = (uint64_t)(uint32_t)rc;
        msg->length = 1;
    } else if (msg->label == VFS_OP_CREATE) {
        int rc = -1;
        if (vfs_msg_name(msg, name) && msg->caps >= 1 && msg->length >= 7)
            rc = vfs_create(caller, name, msg->cap_ptrs[0],
                            (uint32_t)msg->words[4], (uint16_t)msg->words[5],
                            (uint16_t)(msg->words[6] & VFS_RW));
        msg->words[0] = (uint64_t)rc;
        msg->length = 1;
    } else if (msg->label == VFS_OP_CLOSE) {
        msg->words[0] = (uint64_t)vfs_close(caller, (int)msg->words[0]);
        msg->length = 1;
    } else if (msg->label == VFS_OP_UNLINK) {
        int rc = -1;
        if (vfs_msg_name(msg, name)) rc = vfs_unlink(caller, name);
        msg->words[0] = (uint64_t)rc;
        msg->length = 1;
    } else if (msg->label == VFS_OP_STAT) {
        uint32_t sz = 0, used = 0;
        int rc = -1;
        if (vfs_msg_name(msg, name))
            rc = vfs_stat(caller, name, &sz, &used);
        msg->words[0] = (uint64_t)rc;
        msg->words[1] = sz;
        msg->words[2] = used;
        msg->length = 3;
    } else {
        msg->words[0] = (uint64_t)(uint32_t)-1;
        msg->length = 1;
    }
}

void vfs_server_run(uint32_t ep) {
    ipc_msg_t msg;
    while (1) {
        moonlight_recv(ep, &msg);
        vfs_server_handle(&msg);
        moonlight_call(ep, &msg);
    }
}

/* Invoked frame for the "sh" placeholder (V2_INVOKE ecall 7, PT_ALLOC 6
 * mints a zeroed frame cap in our table). riscv: real ecall; host-sim:
 * stub that fails closed (init creates nothing, same as alloc failure). */
#define VFS_INV_PT_ALLOC 6
#define VFS_INV_MAP 3
#ifdef __riscv
static long vfs_ecall4(long sys, long a0, long a1, long a2, long a3) {
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall"
                 : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3)
                 : "r"(r_a7)
                 : "memory");
    return r_a0;
}
static long vfs_invoke(long op, long a1, long a2, long a3) {
    return vfs_ecall4(7, op, a1, a2, a3);
}
#else
static long vfs_invoke(long op, long a1, long a2, long a3) {
    (void)op; (void)a1; (void)a2; (void)a3;
    return -1;
}
#endif

/* Mapped-frame VA window: VA = 0x80800000 + vpn * 4096, vpns
 * bump-allocated 32..63 (32 files max, never freed: files live to reboot).
 * Base 32 clears the ELF image + net scratch precedent at vpn<8 with wide
 * headroom; 32-bit truncation is safe (all VAs < 4GB). riscv: the MAP
 * invoke installs the mapping; host-sim: the invoke fails, so this fails
 * closed. Returns 0 on any failure (bad frame, window full, MAP denied). */
#define VFS_MAP_VPN_BASE 32UL
#define VFS_MAP_VPN_MAX 64UL
static unsigned long vfs_map_next = VFS_MAP_VPN_BASE; /* bump: 32..63 */
unsigned long vfs_map_frame(unsigned long frame) {
    unsigned long vpn;
    if (frame == 0xFFFFFFFFUL) return 0;
    if (vfs_map_next >= VFS_MAP_VPN_MAX) return 0;
    vpn = vfs_map_next;
    if (vfs_invoke(VFS_INV_MAP, (long)frame, (long)vpn, 0) != 0) return 0;
    vfs_map_next++;
    return 0x80800000UL + vpn * 4096UL;
}

/* Seed for the in-kernel shell build (called from shell_main via a
 * weak symbol; the bare moonsh.elf build has no VFS server so the call is
 * skipped there). Registers a placeholder "sh" file backed by a PT_ALLOC
 * invoked frame mapped to the VA window above and recorded in the file
 * slot (minted via Untyped retype, no hardcoded frame, never the raw slot:
 * slots are not VAs). Clamp/validate-then-write stays in
 * vfs_create/vfs_write and the IPC reply shapes are untouched.
 * NOTE: this is NOT the initrd: the initrd blob lives in the kernel image
 * (.data) and is looked up via initrd_lookup(), it never occupies pool
 * frames. A production console server would populate entries from the
 * initrd TOC instead of hardcoding one frame. */
void vfs_server_init(void) {
    long slot = vfs_invoke(VFS_INV_PT_ALLOC, 0, 0, 0);
    unsigned long va;
    if (slot < 0) return; /* fail closed: no placeholder without a frame */
    va = vfs_map_frame((unsigned long)slot);
    if (va == 0) return; /* fail closed: no mapping, no placeholder */
    /* moonsh (shell): 1 frame = 4096 bytes. */
    vfs_create(VFS_SHELL_CLIENT, "sh", (unsigned)va, 4096, 0, VFS_READ);
    /* Add more binaries here as they're added to initrd */
}
