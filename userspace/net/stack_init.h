/*
 * stack_init.h - stack initialization.
 *
 * Verbatim split from stack.c; included only by stack.c (and host tests
 * that include stack.c directly). Not standalone: shares queue state
 * and helpers defined in earlier unity headers.
 */
#ifndef STACK_INIT_H
#define STACK_INIT_H

int net_stack_init(void)
{
    net_stack_up = 1;
    s_qhead = 0;
    s_qcount = 0;
    s_tqhead = 0;
    s_tqcount = 0;
    {
        unsigned qi;
        for (qi = 0; qi < NET_TCP_ACK_SLOTS; qi++) /* bound: 4 */
            s_tack[qi].used = 0;
    }
    net_arp_init();
    return 0;
}

#endif /* STACK_INIT_H */
