/* kernel/kinternal.h - shared kernel internals (SOLID Sprint 1 split).
 *
 * Single home for the cross-module glue that used to be file-static in
 * kboot.c: thread/scheduler state, device tables, PTE helpers, syscall
 * numbers, and the console/copy primitives. Included by kboot.c,
 * device.c, sched.c, syscall.c, and elf_loader.c. NOT the user ABI
 * (userspace/abi) and NOT the verified model (caps.h / ipc.h / qube.h). */
#ifndef V2_KINTERNAL_H
#define V2_KINTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "caps.h"
#include "ipc.h"
#include "platform.h"
#include "qube.h"

/* ---- Threads: 0 A, 1 B, 2 mem_server, 3 console, 4 tty, 5-6 (reserved),
 * 7 CAP stub, 8 vault, 9 cryptblk, 10 gui, 11..19 app compartments,
 * 20 console, 21 tty, 22..23 spare. The boot catalog is in services.h, and the app slots start
 * T_DEAD so a desktop SPAWN can claim them; each app is a separate ELF
 * service that owns one window through the GUI client ABI. NTHREADS ==
 * V2_CAP_THREADS == V2_NEP, so a further service needs the same bump +
 * proof replay this growth did. */
#define NTHREADS 24 /* bound for all thread loops (<= V2_CAP_THREADS) */
#define T_APP_FIRST 11 /* first app compartment slot (T_DEAD at boot) */
#define T_APP_LAST (NTHREADS - 1)

/* The one thread permitted to request machine lifecycle (V2_POWER): the
 * shell/moonsh (tid 1), the machine's init/application. Every other
 * compartment is a service or driver; a driver bug must not halt the box. */
#define V2_T_INIT 1

typedef struct
{
    uint64_t regs[32];
    uint64_t sepc;
    int state; /* 0 = Runnable, 1 = Parked, 2 = Blocked (IPC), 3 = Dead (QDESTROY) */
    /* IPC (mirrors V2_C wk/sendq/recvq): RECV-blocked threads park their
     * validated (ptr, cap) here for later copy-out; queued senders live
     * in eps[ep].sendq (kernel memory, no U pointers retained -> no TOCTOU). */
    uintptr_t ipc_ptr;
    uint64_t ipc_cap;
    uint64_t notify;          /* pending signal bits (OR-accumulate) */
    int wait_kind;            /* V2_WK_* : what this thread is blocked in */
    uint64_t vspace_root_ppn; /* satp value (mode 8 | root PPN); see v2_satp_of */
    /* ABI personality (kernel/linux_abi.h): 0 = native V2 thread, which is
     * every shipped service. A non-zero tag means the thread's foreign
     * syscall numbers are translated instead of skipped. Appended AFTER the
     * trap-frame fields on purpose: trap.S hardcodes regs[0..31] and sepc at
     * offset 256, so nothing here may move. */
    int personality;
    /* Linux ABI: the program break the loader installed (0 = none). Read and
     * written only by the personality translator. */
    unsigned long brk;
    /* SMP: hart currently running this thread, -1 when not running.
     * Set in enter_thread, cleared at trap entry (both under BKL);
     * pick_next skips threads owned by another hart. */
    int running_hart;
    /* Linux personality signals: pending bits (sig-1), kernel-stored
     * SIG_IGN dispositions, and stopped-by-SIGSTOP/TSTP/TTIN/TTOU state.
     * Handler delivery remains refused at install (stage 1); default
     * dispositions (terminate/ignore/stop) are acted on. */
    uint64_t sig_pending;
    uint64_t sig_sender; /* pid of most recent kill() sender (siginfo) */
    uint64_t sig_ignored;
    uint64_t sig_blocked;
    uint64_t sig_handlers[64]; /* per-signal handler (0=DFL, 1=IGN) */
    uint64_t sig_restorer[64];
    uint64_t sig_flags[64];
    uint64_t sig_masks[64];   /* per-signal sa_mask (first word) */
    int sig_stopped;
    /* Linux personality getrandom (resumable): a blocking request parks
     * the thread with sepc rewound to the ecall; sched_tick wakes it
     * when the vault reply lands in its endpoint queue. */
    uint64_t grnd_buf;
    uint64_t grnd_remain;
    uint64_t grnd_filled;
    uint64_t grnd_flags;
    int grnd_pending;
    int grnd_inflight;
} uctx_t;
/* trap.S hardcodes sepc at offset 256 (regs[0..31] at i*8, x0 slot unused).
 * Asserted here (not just kernel.h) because this is the live struct every
 * kernel TU includes; editing uctx_t must update trap.S. */
_Static_assert(offsetof(uctx_t, sepc) == 256, "trap.S assumes sepc at offset 256");
_Static_assert(NTHREADS <= V2_CAP_THREADS, "NTHREADS must fit the caps model + page tables");
_Static_assert(V2_NEP <= NTHREADS, "every endpoint needs an owning thread slot");

#define T_RUNNABLE 0
#define T_PARKED 1
#define T_DEAD 3 /* distinct from T_BLOCKED since deferred-C: slot-reuse scans key on state alone */
#define T_BLOCKED 2

#define PTE_V (1UL << 0)
#define PTE_R (1UL << 1)
#define PTE_W (1UL << 2)
#define PTE_X (1UL << 3)
#define PTE_U (1UL << 4)
#define PTE_A (1UL << 6)
#define PTE_D (1UL << 7)

/* Real physical backing for v2 frames: QEMU virt RAM (base 0x80000000;
 * 32M is the supported floor, see tools/run_qemu.sh MEM), free region above
 * the image. S-only identity map via l0_frames, wired at
 * l1_t[t][11] (VPN[1] of 0x81600000) in every VSpace. Task 1.1 moved this
 * off VPN[1] 8 (0x81000000), which now holds the private per-thread stacks
 * (kernel/stack_layout.h); PA == VA stays true, only the base moved. */
#define V2_FRAME_PHYS_BASE 0x81600000UL

/* V2_INV_WRITE/READ move exactly one 64-bit word: the caps.h model is
 * word-per-frame (fdata[f] = val), so the real store/load mirrors exactly
 * what the model records and fdata can never diverge from the
 * real frame (Write-Through Mirror). This bounds every new copy loop and
 * keeps every frame access within the pool region (frame <
 * V2_FRAMES_MAX, max offset (V2_FRAMES_MAX-1)*4096 + V2_WORD_BYTES). */
#define V2_WORD_BYTES 8 /* bound: bytes per WRITE/READ invoke (one word) */

/* Scheduler tick and rdtime frequency: DTB-derived in timebase.c
 * (100 ms of rdtime counts; default 10 MHz when no DTB property). */
uint64_t v2_tick_hz(void);
int v2_rtc_read_ns(uint64_t *out); /* Goldfish RTC ns; 1 = read ok, 0 = no RTC */
uint64_t v2_mem_top(void); /* DTB /memory top (0 = unknown) */
uint64_t v2_tick_delta(void);
void v2_timebase_init_from_dtb(const void *dtb);

/* ---- User ABI: syscall numbers (a7) and INVOKE sub-ops (a0).
 * Single home (moved out of syscall.c, Sprint 1b); userspace mirrors
 * these numbers in its own ABI headers. */
#define V2_YIELD 0
#define V2_PUTC 1
#define V2_PARK 2
/* V2_GET_KBOOT_BUF removed - violates microkernel principles */
#define V2_SEND 3 /* (ep, u_ptr, len): copy IN, block unless waiter; a0 = 0 / -ERR */
#define V2_RECV                                                                                                        \
    4 /* (ep, u_buf, cap): copy OUT, block unless queued; a0 = words, a1 = sender, a2 = sender_qube, a3 = ovf */
#define V2_NOTIFY 5 /* (target, bits): OR-accumulate + wake waiters only; a0 = 0 / -ERR */
#define V2_WAIT 6   /* (): take pending bits (a0) or block; a0 = bits */
#define V2_INVOKE 7
#define V2_ASEND 8 /* (ep, u_ptr, len): copy IN, queue or hand off, never block; a0 = 0 / -ERR */
#define V2_POWER 9 /* (action): machine lifecycle; 0 = shutdown, 1 = reset. Only V2_T_INIT may call. */
#define V2_INV_MINT 1
#define V2_INV_GRANT 2
/* GRANT dst sentinel: pick the first free slot in the receiver's table and
 * return that index instead of a status. Used by every payload handoff so no
 * sender depends on the receiver's cap-table layout. */
#define V2_GRANT_ANY 0xFFFFU
#define V2_INV_MAP 3
#define V2_INV_UNMAP 4
#define V2_INV_REVOKE 5
#define V2_INV_PT_ALLOC 6
#define V2_INV_ELF_CHECK 7
#define V2_INV_ELF_MAP 8
#define V2_INV_SPAWN 9
#define V2_INV_FORK 10
#define V2_INV_EXEC 11
#define V2_INV_WRITE 12
#define V2_INV_READ 13
/* V2_INV 14/15 (QCREATE/QDESTROY) live in qube.h (V2_INV_QCREATE/
 * V2_INV_QDESTROY); kept there with the raw-gate policy they enforce.
 * Do not reuse 14/15 here. */
#define V2_INV_FRAME_PA 16   /* (vpn,0,0,0): PA of the frame mapped at vpn; reserved!=0 -> INVALID */
#define V2_INV_DMA_SUBMIT 17 /* (a1=VA of caller v2_dma_desc[], a2=count, a3=ring vpn|vpn1<<16|qidx<<25) -> OK/INVALID */
#define V2_INV_SYSINFO 18    /* (a1=user buf, a2=sizeof(v2_sysinfo_t)): read-only kernel snapshot; V2_T_INIT only */
#define V2_INV_PT_FREE 19    /* (slot): drop the CALLER's own cap + mapping to the frame behind
                              * slot; the frame returns to the pool only when nothing else
                              * references it. Owner-local counterpart of REVOKE (which is
                              * system-wide and must never be used on a shared frame: it
                              * would destroy the server's cap to a reply frame). */
#define V2_INV_LINUX_SPAWN 20 /* (a1=initrd index, a2/a3 reserved): SPAWN that tags the child with
                               * LINUX_PERSONALITY (kernel/linux_abi.h) - "run this as a Linux
                               * program". Same slot/oversight rules as SPAWN; the tag is what makes
                               * that thread's foreign syscall numbers translate instead of skip. */
#define V2_INV_SELF 21        /* (): the caller's own tid. RECV accepts only EP == tid, so a
                              * dynamically spawned compartment cannot name its endpoint until
                              * it can ask who it is. Read-only, no policy. */
#define V2_INV_RESPAWN 24     /* (a1=tid): reclaim + respawn a supervised
                               * service within budget (init ops/test hook
                               * for the fault path). V2_T_INIT only. */
#define V2_INV_KLOG 23        /* (a1=buf, a2=cap bytes, mul of 8, <=8192):
                               * oldest-first copy of the kernel log ring;
                               * returns bytes copied. V2_T_INIT only. */
#define V2_INV_TIMEBASE 22    /* (): the rdtime frequency in Hz (DTB-derived,
                               * timebase.c). Any tid: services scale their
                               * rdtime deadlines from it instead of assuming
                               * QEMU's 10 MHz. a1/a2 must be 0. */

/* R1.4 validated DMA submit (V2_INV_DMA_SUBMIT): the caller names each
 * device-visible buffer as a tuple in ITS OWN VSpace - no caller-supplied
 * address reaches the device. The kernel range-checks a1, copies the array
 * in, validates each entry against the caller's mappings, writes the split
 * ring into the caller's ring frame, programs the queue registers from its
 * own records, and kicks. a3 packs the caller-owned ring frame's vpn in its
 * low 16 bits (the handoff is per R-C; the ring frame stays in the caller's
 * own frames so no new VA region is needed) and, for an owner with two live
 * transports (gui: kbd + mouse), the chosen transport's l1 index above bit 16
 * (0 = infer the single transport); for an owner with two queues on one
 * transport (net: RX queue 0, TX queue 1) the queue index goes above bit 25
 * (0 = that transport's queue 0). Mirrored in userspace/cryptblk/v2_main.c,
 * userspace/gui/virtio_input.c and userspace/net/v2_main.c (the drivers build
 * v2_dma_desc[] for their ring + data frames). */
typedef struct
{
    uint32_t vpn; /* caller's vpn of the buffer frame (must be in caller VSpace) */
    uint32_t off; /* byte offset inside that 4K frame */
    uint32_t len; /* byte length (off+len must fit the frame) */
    uint32_t dir; /* V2_DMA_DIR_TO_DEV / V2_DMA_DIR_FROM_DEV (kernel/dma_window.h) */
} v2_dma_desc;

/* Pool window: 32x4K, inside the l0_frames identity map (512 pages). */
#define V2_FRAME_TOTAL (V2_FRAMES_MAX)

/* S4c input MMIO user addresses (VPN[1] 9/10, tid 10 only). */
#define KBD_MMIO_UVA 0x81200000UL
#define MOUSE_MMIO_UVA 0x81400000UL

/* GUI display windows (D5/D6): the fixed physical pages, UVAs and leaf sizes
 * are in platform.h, the single home. The kernel only maps them into tid 10;
 * binding the device (BAR assignment + VBE mode) is userspace policy in
 * userspace/gui/gui_hw.c, so the kernel holds no PCI enumeration code. */

/* S4d/S4h compositor arena: fixed display RAM, NOT pool frames. The display
 * server owns it exactly like the LFB; the kernel only maps it.
 *
 * The desktop surface is 6 MB at 0x81800000, mapped ONLY into tid 10 as
 * three U-mode 2 MB megapage leaves at l1_t[10][12..14] with VA == PA.
 * Layout (userspace/gui/surf.h mirrors the offsets):
 *   0x81800000  terminal/desktop surface  GUI_FB_SIZE = 1,920,000 B (469 p)
 *   0x819E0000  window-surface segment 0  0x420000 B, allocator-owned
 * The old "tail unused by convention" is gone: segment 0 ends at 0x81E00000
 * and the surface allocator hands out every free run in it.
 * 0x81E00000 is the read-only Goldfish RTC page (l1_t[10][15], dev_wire.c):
 * the taskbar clock reads TIME_LOW/HIGH there and a store faults.
 *
 * Resize/maximize needs more window RAM than that 4.1 MB, and 32 MB of guest
 * RAM has two holes the kernel can give the display server without taking a
 * frame from anyone (S4h):
 *   0x82000000  window-surface segment 1  0x100000 B -> PA 0x81700000
 *   0x82200000  window-surface segment 2  0x1FF000 B -> PA 0x81E01000
 * Segment 1 is the 1 MB between the frame pool (ends 0x81700000) and the
 * desktop surface; segment 2 is the RAM above the RTC page, ending at 32 MB.
 * Neither PA is 2 MB aligned, so each uses a page table (l0_win_b/l0_win_c)
 * wired at l1_t[10][16]/[17]. The kernel never reads or writes this RAM. */
#define GUI_SURF_PHYS 0x81800000UL
#define GUI_SURF_VA GUI_SURF_PHYS
#define GUI_SURF_PAGES 1536 /* 6 MB = three 2 MB l1 leaves */
#define GUI_TERM_VA GUI_SURF_VA
#define GUI_WIN_VA 0x819E0000UL /* window-surface segment 0 (VA == PA) */
#define GUI_WIN_B_VA 0x82000000UL
#define GUI_WIN_C_VA 0x82200000UL
#define GUI_WIN_B_PHYS 0x81700000UL  /* free RAM between the frame pool and GUI_SURF_PHYS */
#define GUI_WIN_B_PAGES 256         /* 1 MB */
#define GUI_WIN_C_PHYS 0x81E01000UL /* free RAM above the RTC page, below 32 MB */
#define GUI_WIN_C_PAGES 511         /* 0x1FF000 B */

typedef struct
{
    unsigned long t;
    unsigned long vpn;
} v2_revoke_pair_t;

/* ---- Shared globals (defined in the owning module) ---- */
/* sched.c */
extern uctx_t threads[NTHREADS];
extern uint8_t qube_of[NTHREADS];
extern unsigned long qube_next;
extern unsigned long tick;
extern unsigned long sched_ticks[NTHREADS];     /* per-thread run ticks */
extern unsigned long sched_switches_total;      /* total context switches */
extern unsigned long sched_switches_voluntary;  /* Yield-induced switches */
extern unsigned long sched_switches_preemptive; /* Timer-induced switches */
extern v2_ep_t eps[V2_NEP];
extern v2_caps_t caps;
#if defined(__riscv)
/* Per-hart kernel state (SMP step 2a): tp points at this hart's entry
 * whenever kernel code runs; `cur`/`cur_ctx` spell its fields so all
 * existing kernel code keeps working unchanged. Host builds (no
 * __riscv) keep the plain globals further below. */
#define V2_SMP_MAX_HARTS 8u
typedef struct
{
    int cur;
    uctx_t *cur_ctx;
    unsigned long hart;
    unsigned long tlb_seen; /* last v2_tlb_gen this hart flushed (offset 24) */
} hart_state_t;
extern unsigned long v2_tlb_gen; /* mapping-generation counter (vm.c) */
extern hart_state_t hart_states[V2_SMP_MAX_HARTS];
static inline hart_state_t *v2_this_hart(void)
{
#ifdef __CHERI_PURE_CAPABILITY__
    /* tp cannot be moved to/from a capability register (mv ca,tp is
     * invalid, and =r allocation fails): spill it through a stack slot
     * instead. The recovered pointer is provenance-free (acceptable for
     * the compile-check leg; a booting purecap kernel must carry
     * hart_states as a real capability in tp instead). */
    uintptr_t raw = 0;
    __asm__ volatile("sd tp, 0(%0)" ::"C"(&raw) : "memory");
    return (hart_state_t *)raw;
#else
    hart_state_t *h;
    __asm__ volatile("mv %0, tp" : "=r"(h));
    return h;
#endif
}
#define cur (v2_this_hart()->cur)
#define cur_ctx (v2_this_hart()->cur_ctx)
#else
extern int cur;
extern uctx_t *cur_ctx; /* read by trap.S */
#endif
extern uintptr_t trap_stack_top; /* read by trap.S */
#if defined(__riscv)
extern uctx_t halt_ctxs[V2_SMP_MAX_HARTS];
#define halt_ctx (halt_ctxs[v2_this_hart()->hart])
#else
extern uctx_t halt_ctx;
#endif
extern uint8_t kstack[16384];
extern uint8_t *kstack_top; /* read by start.S */
extern uint8_t trap_stack[4096];
/* SMP step 1 (sched.c): per-hart stacks + BKL + online counter. */
uint8_t *v2_hart_stack_top(unsigned long hart);
uint8_t *v2_hart_trap_top(unsigned long hart);
extern volatile unsigned long v2_harts_online;
extern unsigned long v2_hart_online_mask; /* bit h = hart h started (sched.c) */
/* DTB-authoritative platform bases (timebase.c; defaults = QEMU virt). */
extern unsigned long v2_plic_base_v;
extern unsigned long v2_uart_base_v;
extern unsigned long v2_virtio_base_v;
unsigned long v2_hart_count(void); /* DTB /cpus count (timebase.c) */
void smp_start_secondaries(void);  /* sched.c: HSM-start secondaries */
__attribute__((noreturn)) void smp_first_enter(void); /* sched.c: first pick+enter */
extern uint64_t u_sp[NTHREADS];
/* device.c */
extern uint32_t net_virtio_irq;
extern uint32_t blk_virtio_irq;
extern uint32_t rng_virtio_irq; /* discovered identity only; no PLIC route */
extern uint32_t kbd_virtio_irq;
extern uint32_t mouse_virtio_irq;
extern uint64_t l0_netmmio[512];
extern uint64_t l0_blkmmio[512];
extern uint64_t l0_rngmmio[512];
extern uint64_t l0_kbdmmio[512];
extern uint64_t l0_mousemmio[512];
extern uint64_t l0_uartmmio[512];
extern uint64_t l0_rtcmmio[512]; /* Goldfish RTC page (read-only) */
extern uint64_t l0_guifb[512];
extern uint64_t l0_guifb2[512]; /* S4g back-frame window (page granular) */
extern uint64_t l0_guiecam[512];
extern uint64_t l0_win_b[512]; /* S4h window segment 1 (PA 0x81700000) */
extern uint64_t l0_win_c[512]; /* S4h window segment 2 (PA 0x81E01000) */
/* R1.4: the discovered transport page table (v2_dev_leaf_pa) is declared in
 * dev_leaves.h, next to its type and the lookup helpers that consume it. */
/* kboot.c */
extern uint64_t root_pt_t[V2_CAP_THREADS][512];
extern uint64_t l1_t[V2_CAP_THREADS][512];
extern uint64_t l0_u_t[V2_CAP_THREADS][512];
extern uint64_t l1_m[512];
extern uint64_t l0_k[512];
extern uint64_t l0_frames[512];
extern uint8_t frame_bitmap[V2_FRAME_TOTAL];
extern v2_revoke_pair_t v2_revoke_pairs[V2_CAP_THREADS * V2_VPN_SLOTS];
extern int boot_log_enabled;

/* ---- Console + timer (kboot.c) ---- */
#include "klog.h" /* kputs/kputdec/klog/...: one home, see klog.h */
void sbi_set_timer(uint64_t stime);
uint64_t rdtime(void);

/* ---- VM helpers (kboot.c) ---- */
void pagetable_init(void);
void vm_wire_device_leaves(void); /* R1.2: after device_init, before U-mode */
void vm_install_fixed_leaves(int tid); /* vm.c: fixed display leaves (respawn) */
/* R1.3: drop tid's device-leaf wiring (zero the l1 rows v2_dev_leaves[]
 * says it owns) and fence. QDESTROY calls it per dying tid; the Task 1.6
 * fatal-fault path will call it too. */
void vm_clear_device_leaves(int tid);
/* Sv39 PTE builders (defined in vm.c; shared with dev_wire.c). */
uint64_t pte_leaf(uint64_t paddr, uint64_t flags);
uint64_t pte_table(uint64_t *tab);
void frame_pool_init(void);
void sched_tick(void);
void irq_trap(void);
void sys_yield(void);
void sys_putc(void);
void sys_park(void);
void sys_send(void);
void sys_asend(void);
void sys_recv(void);
void sys_notify(void);
void sys_wait(void);
void sys_power(void); /* V2_POWER: machine lifecycle (SBI SRST), V2_T_INIT only */
int syscall_cap_handles(uint64_t op);
long syscall_cap_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3);
int syscall_mem_handles(uint64_t op);
long syscall_mem_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3);
/* R1.4 DMA submit (syscall_dma.c in Task 1.5's naming sense: dma_window.c). */
int syscall_dma_handles(uint64_t op);
long syscall_dma_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3);
/* R1.4 read-only device-leaf store: a queue-notify store is served as a kick;
 * any other store returns 0 so the trap path parks the offender. */
int dma_leaf_store_kick(uint64_t fault_addr);
int syscall_proc_handles(uint64_t op);
long syscall_proc_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3);
int syscall_qube_handles(uint64_t op);
long syscall_qube_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3);
/* Read-only kernel state snapshot (kernel/syscall_info.c, sysinfo.h). */
int syscall_info_handles(uint64_t op);
long syscall_info_invoke(uint64_t op, uint64_t a1, uint64_t a2, uint64_t a3);
/* R1.5: full per-tid teardown (frames + caps + PTEs + IRQ route + device
 * leaves, slot left T_DEAD). QDESTROY calls it per dying tid; the fatal-fault
 * path in syscall.c calls it for the offender. Returns frames reclaimed. */
unsigned long v2_tid_reclaim(unsigned long t);
int frame_alloc(void);
void frame_free(int f);
/* Wipe a frame's real page (vm_frames.c). frame_free calls it before the
 * frame returns to the pool; frame_alloc_slot calls it on the frame it just
 * took, so "handed out" and "returned" are both covered. */
void frame_zero(int f);
void v2_pte_install(unsigned long t, unsigned long vpn, unsigned long frame, unsigned long rights);
void v2_pte_clear(unsigned long t, unsigned long vpn);
void v2_sfence_all(void);
void v2_real_write(unsigned long frame, const uint8_t *src, size_t len);
void v2_real_read(unsigned long frame, uint8_t *dst, size_t len);
int frame_mint_slot(v2_caps_t *caps, unsigned long tid, unsigned long frame);
void frame_teardown_owned(unsigned long owner, unsigned long frame);

/* ---- Scheduler (sched.c) ---- */
int pick_next(void);
__attribute__((noreturn)) void enter_thread(int id);
__attribute__((noreturn)) void halt_no_runnable(void);
long kernel_sig_syscall(uint64_t sys); /* getpid/gettid + kill/tkill/tgkill/sigpending/sigtimedwait for native threads (linux_abi_shims.h) */
long kernel_clone_syscall(uint64_t flags, uint64_t stack, uint64_t ptid,
                          uint64_t ctid); /* native clone(220) via FORK (linux_abi_shims.h) */
__attribute__((noreturn)) void u_enter(uctx_t *ctx, unsigned long trap_top,
                                       unsigned long hart_state); /* trap.S */

/* ---- Syscalls (syscall.c) ---- */
void u_copy_in(uint64_t *kd, uintptr_t us, unsigned long len);
void u_read_bytes(void *kd, uintptr_t us, unsigned long n);
void u_write_bytes(const void *ks, uintptr_t ud, unsigned long n);
void u_copy_out(uintptr_t ud, const uint64_t *ks, unsigned long n);
void u_copy_out_to(unsigned long tid, uintptr_t ud, const uint64_t *ks, unsigned long n);
/* Byte-granular sibling of u_copy_out_to: the Linux startup stack is a
 * structure with strings and pointers in it, not an array of words. Same
 * discipline - switch to the child's satp for exactly n bytes, SIE masked. */
void u_copy_bytes_to(unsigned long tid, uintptr_t ud, const void *ks, unsigned long n);
void u_read_bytes_to(unsigned long tid, void *kd, uintptr_t us, unsigned long n);
int qube_has_qx(unsigned long tid);
/* IPC handoff predicate with a lazy QX probe (syscall.c): same-qube is
 * allowed without touching the cap table, cross-qube needs QX on src. */
int qube_gate(unsigned long src, unsigned long dst);
void v2_pte_sync(unsigned long t);
uint64_t v2_satp_of(unsigned long t);
unsigned long build_child_vspace(unsigned long parent_tid, unsigned long child_tid);
void v2_cow_write_protect(unsigned long parent_tid, unsigned long child_tid);
void s_trap_handler(uint64_t cause, uctx_t *ctx);

/* ---- Device discovery (device.c) ---- */
void device_init(void);
/* Discovered transport index (0..VIRTIO_NTRANSPORTS-1) for a device name
 * ("net","blk","rng","kbd","mouse"), or -1 when not discovered. Identity
 * read only: no register is programmed and no IRQ route is implied. */
int dev_transport_index(const char *name);

/* ---- ELF spawning (elf_loader.c) ---- */
int elf_loader_spawn(const char *name, unsigned index, unsigned tid, const char *fail);
int elf_loader_respawn(unsigned tid);
void elf_loader_on_clean_exit(unsigned tid);

/* ---- Boot orchestrator (kboot.c) ---- */
void kboot(uint64_t hartid, const void *dtb);
/* Cycle-counted syscall-path probes (kbench.c). Empty unless the image was
 * built with BENCH=1. */
void kbench(void);

#endif /* V2_KINTERNAL_H */
