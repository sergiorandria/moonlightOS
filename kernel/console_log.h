/*
 * console_log.h - boot-log gate and unconditional string output.
 *
 * Verbatim split from console.c; included only by console.c in the
 * kernel single-TU build. Not standalone: shares SBI helper, log
 * ring and boot-log flag defined in earlier unity headers.
 */
#ifndef CONSOLE_LOG_H
#define CONSOLE_LOG_H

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

#endif /* CONSOLE_LOG_H */
