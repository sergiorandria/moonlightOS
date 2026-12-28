/*
 * moonlight_host_ipc.h - host-sim IPC and power no-op stubs.
 *
 * Verbatim split from moonlight.c; included only by moonlight.c
 * in the relevant RISC-V or host-sim branch. Not standalone:
 * shares syscall helpers defined in earlier unity headers.
 */
#ifndef LIB_MOONLIGHT_HOST_IPC_H
#define LIB_MOONLIGHT_HOST_IPC_H

int moonlight_call(uint32_t ep_cptr, void *msg)
{
    (void)ep_cptr;
    (void)msg;
    return 0;
}
int moonlight_recv(uint32_t ep_cptr, void *msg)
{
    (void)ep_cptr;
    (void)msg;
    return 0;
}
int moonlight_send(uint32_t ep_cptr, void *msg)
{
    (void)ep_cptr;
    (void)msg;
    return 0;
}
int moonlight_asend(uint32_t ep_cptr, void *msg)
{
    (void)ep_cptr;
    (void)msg;
    return 0;
}
int moonlight_yield(void)
{
    return 0;
}
int moonlight_power(int do_reset)
{
    (void)do_reset;
    return -1; /* host-sim: there is no machine to halt */
}

#endif /* LIB_MOONLIGHT_HOST_IPC_H */
