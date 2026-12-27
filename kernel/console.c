/* console.c - SBI console + timer + boot logging (SRP: console).
 *
 * Split out of kboot.c (SOLID Sprint 1b, production-ready).
 * Matches kernel.h's console.c. */
#include <stdint.h>

#include "kinternal.h"

/* ---- SBI (legacy EIDs; OpenSBI serves M-mode) ---- */
#define SBI_SET_TIMER 0
#define SBI_CONSOLE_PUTCHAR 1

static long sbi_ecall(long eid, long fid, long a0, long a1, long a2)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a6 asm("a6") = fid;
    register long r_a7 asm("a7") = eid;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1) : "r"(r_a2), "r"(r_a6), "r"(r_a7) : "memory");
    return r_a0;
}

/* Kernel log ring: every character the serial console emits is also
 * retained in a fixed BSS ring (oldest bytes overwritten, drop count
 * kept), so post-mortem faults/deadlock dumps survive after the fact
 * and `dmesg` can drain them (V2_INV_KLOG). Capture is at sbi_putchar,
 * the single choke point all kputs/kputdec/klog paths funnel through.
 * Single hart: appends are plain BSS stores; trap-context interleaving
 * can only interleave bytes of concurrent dumps, never corrupt the ring. */
#define V2_KLOG_RING_SIZE 8192u
static char klog_ring[V2_KLOG_RING_SIZE];
static unsigned long klog_ring_head;  /* next write index */
static unsigned long klog_ring_len;   /* bytes currently retained */
static unsigned long klog_ring_dropped;

void sbi_putchar(char c)
{
    klog_ring[klog_ring_head] = c;
    klog_ring_head = (klog_ring_head + 1) % V2_KLOG_RING_SIZE;
    if (klog_ring_len < V2_KLOG_RING_SIZE)
        klog_ring_len++;
    else
        klog_ring_dropped++;
    sbi_ecall(SBI_CONSOLE_PUTCHAR, 0, (long)(unsigned char)c, 0, 0);
}

/* Copy the retained log oldest-first into dst (cap bytes). Returns the
 * byte count written (<= cap and <= retained). */
unsigned long klog_ring_snapshot(char *dst, unsigned long cap)
{
    unsigned long n = klog_ring_len < cap ? klog_ring_len : cap;
    unsigned long start = (klog_ring_head + V2_KLOG_RING_SIZE - klog_ring_len) % V2_KLOG_RING_SIZE;
    unsigned long i;
    if (!dst)
        return 0;
    for (i = 0; i < n; i++) /* bound: V2_KLOG_RING_SIZE */
        dst[i] = klog_ring[(start + i) % V2_KLOG_RING_SIZE];
    return n;
}

unsigned long klog_ring_dropped_count(void) { return klog_ring_dropped; }

/* SBI HSM hart_start (EID 0x48534D "HSM", FID 0): start hart at
 * start_addr with opaque in a1. Returns SBI error code (0 = started). */
long sbi_hart_start(unsigned long hart, unsigned long start_addr, unsigned long opaque)
{
    return sbi_ecall(0x48534DL, 0, (long)hart, (long)start_addr, (long)opaque);
}

/* SBI sPI send_ipi (EID 0x735049 "sPI", FID 0): raise SSIP on each
 * hart in mask (base 0; V2_SMP_MAX_HARTS <= 8 so the mask fits). NOT
 * legacy EID 0 - that is set_timer, and a mask-as-time_value there
 * arms an instant timer storm on the caller (bit QEMU live once).
 * Shootdown hint only: errors ignored, gen check is the backstop. */
long sbi_send_ipi(unsigned long hart_mask)
{
    return sbi_ecall(0x735049L, 0, (long)hart_mask, 0, 0);
}

void sbi_set_timer(uint64_t stime)
{
    sbi_ecall(SBI_SET_TIMER, 0, (long)stime, (long)(stime >> 32), 0);
}

/* Boot-time logging flag: when 1, print all debug messages.
 * Set to 0 after services spawn to silence runtime IPC/invoke chatter. */
int boot_log_enabled = 1;

void kputs(const char *s)
{
    while (*s) /* bound: strlen(s); s advances to NUL, SBI putc has no return */
    {
        sbi_putchar(*s);
        s++;
    }
}

/* Debug logging (IPC, invoke, scheduler): only printed during boot */
void klog(const char *s)
{
    if (boot_log_enabled)
    {
        kputs(s);
    }
}

void klog_char(char c)
{
    if (boot_log_enabled)
    {
        sbi_putchar(c);
    }
}

void klog_dec(unsigned long v)
{
    if (boot_log_enabled)
    {
        kputdec(v);
    }
}

void klog_hex(uint64_t v)
{
    if (boot_log_enabled)
    {
        kputhex(v);
    }
}

void kputhex(uint64_t v)
{
    for (int i = 60; i >= 0; i -= 4)
    {
        int n = (v >> i) & 0xF;
        sbi_putchar(n < 10 ? '0' + n : 'a' + n - 10);
    }
}

void kputdec(unsigned long v)
{
    char buf[24];
    int i = 0;
    if (v == 0)
    {
        sbi_putchar('0');
        return;
    }
    while (v > 0 && i < 23)
    {
        buf[i++] = '0' + (v % 10);
        v /= 10;
    }
    while (i-- > 0)
        sbi_putchar(buf[i]);
}

uint64_t rdtime(void)
{
    uint64_t t;
    asm volatile("rdtime %0" : "=r"(t));
    return t;
}
