/*
 * user_stacks.h - private stack windows and registration.
 *
 * Verbatim split from user.c; included only by user.c as the single
 * kernel translation unit. Not standalone: shares file-scope
 * helpers and stack symbols defined earlier in the TU.
 */
#ifndef USER_STACKS_H
#define USER_STACKS_H

/* Private per-thread stacks (R1.1). ustack_a is the .ustack_anchor section
 * pinned first at UBASE_STACK (tid 0's base; asserted at boot). Every array
 * carries a bottom guard page (registration starts one page up; tid 0's
 * guard is the unmapped page below the region base). */
static uint8_t ustack_a[8192] __attribute__((section(".ustack_anchor"), aligned(4096)));
/* tid 1 is the shell: the deepest userspace stack in the image. Its applets
 * (pkg parsing, sort/uniq buffers, the demo scripts) are written to keep big
 * buffers static, but a few frames deep plus a script recursion still needs
 * more than the 4 KB broker stacks: "pkg avail" faulted at tid=1 with the
 * old size. 16 KB is the shell's own window (V2_STACK_REGION has room for
 * every thread at this size). */
static uint8_t ustack_b[20480] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_m[8192] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_cap[8192] __attribute__((section(".ustack"), aligned(4096)));
/* S2 broker stacks: qrexec holds a v2_qpolicy_t (~4.1KB) plus its service
 * frame on-stack, so it gets an 8KB window; AdminVM's frame is small. */
/* S3 packet-plane stacks: firewall holds a 16-rule table plus its service
 * frame; net's frame is small. Both 4KB (mirror ustack_adminvm). */
static uint8_t ustack_fw[8192] __attribute__((section(".ustack"), aligned(4096)));
/* 8KB: net_main keeps the RX copy + parked datagram (≈3.0KB) live across the
 * whole service loop, and the receive helpers add a 1.4KB UDP slot on top;
 * 4KB overflowed into the unmapped page above the window on the DHCP/DNS
 * paths (fault tcb=6). Mirrors ustack_crypt. */
static uint8_t ustack_net[12288] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_qrexec[12288] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_adminvm[8192] __attribute__((section(".ustack"), aligned(4096)));
/* FDE stacks (Task 3): vault holds a KEK table + VMK slot + service frame
 * on-stack (4KB mirrors the broker small frames); cryptblk holds FS +
 * DMA-adjacent staging on-stack (8KB, qrexec 8K precedent). */
static uint8_t ustack_vault[8192] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_crypt[12288] __attribute__((section(".ustack"), aligned(4096)));
/* S4a GUI stack: the display server holds its FILL service frame on-stack
 * (8KB, qrexec/cryptblk 8K precedent — no DMA staging, but the RECV
 * service frame plus bind-time scan locals mirror the broker shape). */
static uint8_t ustack_gui[12288] __attribute__((section(".ustack"), aligned(4096)));
/* S6 app slots (tids 11..19): one 8 KB stack each, the display server's size;
 * T_DEAD until the desktop spawns into it, all twenty fit the 2 MB region. */
static uint8_t ustack_app[T_APP_LAST - T_APP_FIRST + 1][12288]
    __attribute__((section(".ustack"), aligned(4096)));

/* Boot assertion (Task 4 follow-up b): the qrexec U-stack window must fit
 * the policy frame with headroom; a short window fails the build, never
 * boots into a stack overflow. */
_Static_assert(sizeof(ustack_qrexec) >= 8192, "qrexec U-stack must be >= 8KB (v2_qpolicy_t ~4.1KB)");
/* FDE boot assertions (Task 3): vault frame + cryptblk staging minima. */
_Static_assert(sizeof(ustack_vault) >= 4096, "vault U-stack must be >= 4KB (KEK table + VMK slot)");
_Static_assert(sizeof(ustack_crypt) >= 8192, "cryptblk U-stack must be >= 8KB (FS + DMA staging)");
/* S4a boot assertion: gui service-frame minimum (qrexec 8K precedent). */
_Static_assert(sizeof(ustack_gui) >= 8192, "gui U-stack must be >= 8KB (FILL service frame)");
/* Net service: net_main + the UDP slot a receive helper copies through. */
_Static_assert(sizeof(ustack_net) >= 8192, "net U-stack must be >= 8KB (RX copy + UDP slot)");

/* Register each tid's private window with the kernel model BEFORE
 * pagetable_init() consumes it. kboot.c then reads each top back through
 * vm_ustack_top(). Runs pre-MMU in S-mode (no SUM games, no paging).
 * Returns 0 when every window registered, -1 if the model rejected any
 * (overlap / out-of-region / empty): the caller must print a fail-closed
 * boot marker. The literal for that marker lives in kernel/kboot.c — this
 * TU may not emit .rodata (see the constraint above). */
__attribute__((section(".utext"), noinline)) int user_stacks_init(void)
{
    int bad = 0;
    bad |= vm_ustack_register(0, ustack_a, sizeof(ustack_a)) /* anchor: region-base guard is implicit */;
    bad |= vm_ustack_register(1, ustack_b + 4096, sizeof(ustack_b) - 4096);
    bad |= vm_ustack_register(2, ustack_m + 4096, sizeof(ustack_m) - 4096);
    bad |= vm_ustack_register(3, ustack_qrexec + 4096, sizeof(ustack_qrexec) - 4096);
    bad |= vm_ustack_register(4, ustack_adminvm + 4096, sizeof(ustack_adminvm) - 4096);
    bad |= vm_ustack_register(5, ustack_fw + 4096, sizeof(ustack_fw) - 4096);
    bad |= vm_ustack_register(6, ustack_net + 4096, sizeof(ustack_net) - 4096);
    bad |= vm_ustack_register(7, ustack_cap + 4096, sizeof(ustack_cap) - 4096);
    bad |= vm_ustack_register(8, ustack_vault + 4096, sizeof(ustack_vault) - 4096);
    bad |= vm_ustack_register(9, ustack_crypt + 4096, sizeof(ustack_crypt) - 4096);
    bad |= vm_ustack_register(10, ustack_gui + 4096, sizeof(ustack_gui) - 4096);
    for (int t = T_APP_FIRST; t <= T_APP_LAST; t++)
        bad |= vm_ustack_register(t, ustack_app[t - T_APP_FIRST] + 4096, sizeof(ustack_app[0]) - 4096);
    return bad ? -1 : 0;
}

#endif /* USER_STACKS_H */
