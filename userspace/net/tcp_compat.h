/*
 * tcp_compat.h - legacy zero-clock input wrapper.
 *
 * Verbatim split from tcp.h; included only by that header. Not
 * standalone: shares protocol constants, parsers and the TCB model
 * defined in earlier unity headers.
 */
#ifndef TCP_COMPAT_H
#define TCP_COMPAT_H

/* Legacy input (no clock): TIME_WAIT linger stamps relative to 0.
 * Kept so the loop and older vectors compile unchanged until Task 2
 * threads u_rdtime() through net_tcp_input_at. */
static inline int net_tcp_input(struct net_tcp_conn *c, const uint8_t *f, unsigned long len, uint8_t *out,
                                unsigned long *outlen)
{
    return net_tcp_input_at(c, f, len, out, outlen, 0u);
}

#endif /* TCP_COMPAT_H */
