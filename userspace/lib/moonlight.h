#pragma once
#include <stddef.h>
#include <stdint.h>

/* Userspace purecap ABI - all pointers are CHERI caps on HW, checked pointers on host */
#ifdef __CHERI_PURE_CAPABILITY__
#define PURECAP __capability
#else
#define PURECAP
#endif

/* IPC message layout mirrors kernel ipc_msg_t (userspace/abi/types.h).
 * SYS_CALL/SYS_SEND take a user pointer to this struct; the kernel copies
 * label/length/caps + words/cap_ptrs after validating bounds. */
#define MOONLIGHT_MSG_MAX 30
#define MOONLIGHT_CAPS_MAX 3

typedef struct
{
    uint32_t label;
    uint32_t length;
    uint32_t caps;
    /* Kernel-filled on receive (sender TCB id, 0xFFFFFFFF unknown). Clients
     * must ignore on send. Mirrors kernel ipc_msg_t: do not reorder. */
    uint32_t sender_tcb;
    uint32_t _rsv;
    uint64_t words[MOONLIGHT_MSG_MAX];
    uint32_t cap_ptrs[MOONLIGHT_CAPS_MAX];
} moonlight_msg_t;

/* Syscall numbers are the kernel V2 UABI (a7), single source of truth:
 * kernel/kernel.h (V2_YIELD..V2_INVOKE). Do NOT use userspace/abi/types.h
 * here: that header freezes the retired V1 seL4-style ABI (CALL 0..
 * DEBUG_GETC 7), whose numbers trap wrong on a V2 kernel (putc 6 hits
 * V2_WAIT, yield 3 hits V2_SEND, send 2 parks the thread). KAT:
 * tests/test_abi_sync.c static-asserts every number below against V2_*.
 * V2 has no console-input ecall: moonlight_getc() is a no-trap -1 stub
 * (RX-empty, never blocks) until an input server lands. */
#define MOONLIGHT_SYS_YIELD 0
#define MOONLIGHT_SYS_PUTC 1
#define MOONLIGHT_SYS_PARK 2
#define MOONLIGHT_SYS_SEND 3
#define MOONLIGHT_SYS_RECV 4
#define MOONLIGHT_SYS_NOTIFY 5
#define MOONLIGHT_SYS_WAIT 6
#define MOONLIGHT_SYS_INVOKE 7
#define MOONLIGHT_SYS_ASEND 8
#define MOONLIGHT_SYS_POWER 9 /* (action): machine lifecycle; only the init thread may call */

/* V2_POWER actions (a0), mirroring kernel/power.h. Pinned by
 * tests/test_abi_sync.c. On success the machine halts and the ecall never
 * returns; a negative return means the firmware refused. */
#define MOONLIGHT_POWER_OFF 0
#define MOONLIGHT_POWER_REBOOT 1
/* V2 IPC transfers at most V2_MSG_MAX words (kernel/ipc.h, currently 4).
 * moonlight_send/asend move msg->length leading words (capped at
 * MOONLIGHT_SEND_WORDS); a zero length from legacy callers keeps the
 * historical four-word transfer. The length is part of the raw-word
 * protocol: cryptblk distinguishes a one-word MSG_PING from a four-word
 * seed reply. msg->words carries the raw words; the struct header fields
 * label/length/caps/sender_tcb are NOT transferred. Recv always accepts
 * up to MOONLIGHT_SEND_WORDS. MOONLIGHT_SEND_WORDS must equal V2_MSG_MAX:
 * pinned by tests/test_abi_sync.c. */
#define MOONLIGHT_SEND_WORDS 4
/* INVOKE sub-ops (a0), mirroring kernel/kernel.h V2_INV_*. */
#define MOONLIGHT_INV_MINT 1
#define MOONLIGHT_INV_GRANT 2
/* GRANT dst sentinel (a3): the kernel picks the first free slot in the
 * receiver's table and returns its index (>= 0). */
#define MOONLIGHT_GRANT_ANY 0xFFFFU
#define MOONLIGHT_INV_MAP 3
#define MOONLIGHT_INV_UNMAP 4
#define MOONLIGHT_INV_REVOKE 5
#define MOONLIGHT_INV_PT_ALLOC 6
#define MOONLIGHT_INV_SYSINFO 18 /* (a1=buf, a2=sizeof(ml_sysinfo_t)); V2_T_INIT only */
#define MOONLIGHT_INV_KLOG 23    /* (a1=buf, a2=cap bytes mul of 8 <= 8192); V2_T_INIT only */
/* (a1=initrd index): SPAWN that tags the child LINUX_PERSONALITY, so the
 * kernel translates its Linux syscall numbers (kernel/linux_abi.h). The
 * shell's `linux` builtin uses it to run a Linux program on demand. */
#define MOONLIGHT_INV_LINUX_SPAWN 20
#define MOONLIGHT_INV_PT_FREE 19 /* (slot): drop the CALLER's own cap+mapping to the frame;
                                  * frees it only when nothing else references it. Use this
                                  * (never REVOKE) to release a frame a server also holds. */

int moonlight_call(uint32_t ep_cptr, void *msg);
int moonlight_recv(uint32_t ep_cptr, void *msg);
int moonlight_send(uint32_t ep_cptr, void *msg);
int moonlight_asend(uint32_t ep_cptr, void *msg);
int moonlight_yield(void);
int moonlight_retype(uint32_t untyped_cptr, uint32_t type, size_t size, uint32_t dest_cptr);
int moonlight_cnode_copy(uint32_t dst, uint32_t src, uint32_t rights);

/* Capability escape hatch: V2_INVOKE(op, a1, a2, a3) with all four registers
 * live. Used for the frame-moving ops whose arguments are words:
 * GRANT(src, dst_tid, dst_slot), MAP(slot, vpn), UNMAP(vpn), REVOKE(slot),
 * PT_ALLOC. Returns the kernel code (PT_ALLOC returns the new slot on success,
 * negative on failure). The host build returns -1 (no kernel). */
long moonlight_invoke(uint32_t op, long a1, long a2, long a3);

/* Machine lifecycle (V2_POWER). do_reset: 0 = poweroff, 1 = reboot (see
 * MOONLIGHT_POWER_*). On success the machine halts and this never returns;
 * a negative return means the kernel refused (bad action, or not V2_T_INIT). */
int moonlight_power(int do_reset);

/* Debug console (polled UART today, console server later).
 * moonlight_getc returns 0-255, or -1 when RX is empty (never blocks). */
int moonlight_putc(char c);
int moonlight_getc(void);

/* Read-only kernel state snapshot (V2_INV_SYSINFO; struct in
 * services/sysinfo.h). Returns sizeof(ml_sysinfo_t) on success, or a
 * negative kernel error: V2_ERR_INVALID if the caller is not the init
 * thread, the length does not match the ABI, or the buffer is outside the
 * caller's frame window. The host-sim build returns -1 (no kernel). */
int moonlight_sysinfo(void *out, unsigned long len);

/* Drain the kernel log ring (V2_INV_KLOG): copies up to cap bytes of
 * retained serial output oldest-first; returns bytes copied or a
 * negative kernel error. cap must be a multiple of 8, <= 8192.
 * The host-sim build returns -1 (no kernel). */
int moonlight_klog(char *out, unsigned long cap);
