/*
 * user_b.h - ping-pong responder thread.
 *
 * Verbatim split from user.c; included only by user.c as the single
 * kernel translation unit. Not standalone: shares file-scope
 * helpers and stack symbols defined earlier in the TU.
 */
#ifndef USER_B_H
#define USER_B_H

/* Thread B: recv ping -> notify A -> reply pong -> park. */
__attribute__((section(".utext"), noinline)) void user_b_main(void)
{
    uint64_t buf[4];
    uint64_t pong[2];
    unsigned long snd;
    unsigned long qb;
    unsigned long ovf;
    long n;
    pong[0] = 'p';
    pong[1] = 'g';
    n = urecv(1, buf, 4, &snd, &qb, &ovf);
    uputc('B');
    uputc((char)('0' + snd)); /* kernel-stamped sender: must be 0 */
    uputc((char)('0' + ovf)); /* must be 0: ping fits */
    uputs_n(buf, n);
    unotify(0, 1);
    usend(0, pong, 2);
    upark();
}

#endif /* USER_B_H */
