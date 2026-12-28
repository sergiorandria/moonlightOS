/*
 * moonlight_host_caps.h - host-sim capability, info and invoke no-op stubs.
 *
 * Verbatim split from moonlight.c; included only by moonlight.c
 * in the relevant RISC-V or host-sim branch. Not standalone:
 * shares syscall helpers defined in earlier unity headers.
 */
#ifndef LIB_MOONLIGHT_HOST_CAPS_H
#define LIB_MOONLIGHT_HOST_CAPS_H

int moonlight_retype(uint32_t untyped_cptr, uint32_t type, size_t size, uint32_t dest_cptr)
{
    (void)untyped_cptr;
    (void)type;
    (void)size;
    (void)dest_cptr;
    return 0;
}
int moonlight_cnode_copy(uint32_t dst, uint32_t src, uint32_t rights)
{
    (void)dst;
    (void)src;
    (void)rights;
    return 0;
}
int moonlight_sysinfo(void *out, unsigned long len)
{
    (void)out;
    (void)len;
    return -1; /* host-sim: there is no kernel to ask */
}
int moonlight_klog(char *out, unsigned long cap)
{
    (void)out;
    (void)cap;
    return -1; /* host-sim: there is no kernel log ring */
}
long moonlight_invoke(uint32_t op, long a1, long a2, long a3)
{
    /* Host-sim: no capability table, no frames. Fail closed so the shell's
     * frame-moving paths report unavailable instead of pretending. */
    (void)op;
    (void)a1;
    (void)a2;
    (void)a3;
    return -1;
}

#endif /* LIB_MOONLIGHT_HOST_CAPS_H */
