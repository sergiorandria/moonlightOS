/*
 * syscall_info_klog_buffer.h - KLOG staging buffer.
 *
 * Verbatim split from syscall_info.c; included only by syscall_info.c in the kernel single-TU build.
 */
#ifndef SYSCALL_INFO_KLOG_BUFFER_H
#define SYSCALL_INFO_KLOG_BUFFER_H

/* Snapshot staging for V2_INV_KLOG (8 KiB BSS, never on the trap stack). */
static char klog_snapshot[8192];

#endif /* SYSCALL_INFO_KLOG_BUFFER_H */
