/*
 * utmpx_put.h - matching-slot update or append write.
 *
 * Verbatim split from utmpx.c; included only by utmpx.c in the libc
 * single-TU build. Not standalone: shares file, descriptor, slot and
 * current-record state defined in earlier unity headers.
 */
#ifndef LIBC_UTMPX_PUT_H
#define LIBC_UTMPX_PUT_H

struct utmpx *pututxline(const struct utmpx *ut) {
    struct utmpx *slot;
    off_t off;
    if (!ut) {
        errno = EINVAL;
        return 0;
    }
    if (ml_utmp_open(1) != 0) return 0;
    /* Find the matching slot, else append. */
    setutxent();
    slot = 0;
    {
        struct utmpx *u;
        while ((u = getutxent()) != 0) {
            if (ml_id_match(u, ut)) {
                slot = u;
                break;
            }
        }
    }
    if (slot) off = (ml_utmp_slot - 1) * (off_t)sizeof(*ut);
    else off = lseek(ml_utmp_fd, 0, SEEK_END);
    if (off < 0) return 0;
    if (write(ml_utmp_fd, ut, sizeof(*ut)) != (ssize_t)sizeof(*ut))
        return 0;
    memcpy(&ml_utmp_cur, ut, sizeof(*ut));
    return &ml_utmp_cur;
}

#endif /* LIBC_UTMPX_PUT_H */
