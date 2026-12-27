/* klog.h - kernel console + boot-log interface.
 *
 * One home for the S-mode print API. Before this header the same prototypes
 * were repeated in kinternal.h, console.c (its own implementation!) and as
 * in-function `extern` declarations in ipc_monitor.c / ipc_deadlock.c, so a
 * signature change had to be made in four places and a mismatch between any
 * two of them was invisible to the compiler.
 *
 * No includes and no types beyond stdint: every kernel TU may include it,
 * including the ones that deliberately avoid kinternal.h.
 */
#ifndef V2_KLOG_H
#define V2_KLOG_H

#include <stdint.h>

/* Unconditional console writes (polled SBI console). */
void sbi_putchar(char c);
long sbi_hart_start(unsigned long hart, unsigned long start_addr, unsigned long opaque);
long sbi_send_ipi(unsigned long hart_mask); /* SBI sPI EID 0x735049 */
void kputs(const char *s);
void kputhex(uint64_t v);
void kputdec(unsigned long v);

/* Log ring (console.c): snapshot retained serial output oldest-first. */
unsigned long klog_ring_snapshot(char *dst, unsigned long cap);
unsigned long klog_ring_dropped_count(void);

/* Boot-gated logging: silent once boot_log_enabled drops to 0 (after the
 * services spawn), so runtime chatter cannot flood the UART. */
void klog(const char *s);
void klog_char(char c);
void klog_dec(unsigned long v);
void klog_hex(uint64_t v);

#endif /* V2_KLOG_H */
