/*
 * server_state.h - constants, record types, global tables and IPC ABI.
 *
 * Verbatim split from server.c; included only by server.c in the
 * single-TU build (host tests include server.c as well). Not
 * standalone: shares file-scope tables and helpers.
 */
#ifndef VFS_SERVER_STATE_H
#define VFS_SERVER_STATE_H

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

#endif /* VFS_SERVER_STATE_H */
