/*
 * server_rpc.h - IPC handler, run loop and shell placeholder init.
 *
 * Verbatim split from server.c; included only by server.c in the
 * single-TU build (host tests include server.c as well). Not
 * standalone: shares file-scope tables and helpers.
 */
#ifndef VFS_SERVER_RPC_H
#define VFS_SERVER_RPC_H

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

#endif /* VFS_SERVER_RPC_H */
