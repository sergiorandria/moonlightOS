/*
 * user_cap.h - mem_server fallback thread.
 *
 * Verbatim split from user.c; included only by user.c as the single
 * kernel translation unit. Not standalone: shares file-scope
 * helpers and stack symbols defined earlier in the TU.
 */
#ifndef USER_CAP_H
#define USER_CAP_H

/* mem_server_main: in-kernel fallback used only if the initrd ELF fails to
 * spawn (kboot sets this sepc first, elf_loader_spawn overwrites it). It is
 * a liveness service: MSG_PING -> MSG_PONG, everything else refused. It
 * cannot serve another thread's memory because V2_INVOKE acts on `cur`
 * (this thread); see userspace/mem_server/v2_main.c and finding S6. */
__attribute__((section(".utext"), noinline)) void mem_server_main(void)
{
    uint64_t buf[4];
    unsigned long snd;
    unsigned long qb;
    unsigned long ovf;
    long n;

    uputc('M');
    uputc('E');
    uputc('M');
    uputc('\n');

    for (;;)
    { /* bound: ∞ — service loop */
        n = urecv(2, buf, 4, &snd, &qb, &ovf);
        if (n < 1)
            continue;
        uint64_t resp[1] = {((long)buf[0] == (long)MSG_PING)
                                ? (uint64_t)MSG_PONG
                                : (uint64_t)RESP_ERR};
        usend(snd, resp, 1);
    }
}

#endif /* USER_CAP_H */
