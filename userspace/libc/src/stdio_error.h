/*
 * stdio_error.h - strerror text, perror and strerror_r.
 *
 * Verbatim split from stdio.c; included only by stdio.c in the libc
 * single-TU build. Not standalone: shares FILE internals and helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDIO_ERROR_H
#define LIBC_STDIO_ERROR_H

/* ---- diagnostics (text for every errno.h code) ---- */

static const struct {
    int e;
    const char *m;
} ml_errtab[] = {
    {0, "ok"},
    {EPERM, "not permitted"},
    {ENOENT, "no such file"},
    {ESRCH, "no such process"},
    {EINTR, "interrupted"},
    {EIO, "i/o error"},
    {ENXIO, "no such device"},
    {E2BIG, "argument list too long"},
    {ENOEXEC, "exec format error"},
    {EBADF, "bad fd"},
    {ECHILD, "no child"},
    {EAGAIN, "try again"},
    {ENOMEM, "out of memory"},
    {EACCES, "denied"},
    {EFAULT, "bad address"},
    {ENOTBLK, "not a block device"},
    {EBUSY, "busy"},
    {EEXIST, "exists"},
    {EXDEV, "cross-device link"},
    {ENODEV, "no such device"},
    {ENOTDIR, "not a directory"},
    {EISDIR, "is a directory"},
    {EINVAL, "invalid"},
    {ENFILE, "too many open files"},
    {EMFILE, "too many fds"},
    {ENOTTY, "not a tty"},
    {ETXTBSY, "text file busy"},
    {EFBIG, "file too large"},
    {ENOSPC, "no space"},
    {ESPIPE, "illegal seek"},
    {EROFS, "read-only filesystem"},
    {EMLINK, "too many links"},
    {EPIPE, "broken pipe"},
    {EDOM, "domain error"},
    {ERANGE, "range"},
    {EDEADLK, "would deadlock"},
    {ENAMETOOLONG, "name too long"},
    {ENOLCK, "no locks available"},
    {ENOSYS, "not implemented"},
    {ENOTEMPTY, "not empty"},
    {ELOOP, "too many links"},
    {ENOMSG, "no message"},
    {EIDRM, "identifier removed"},
    {ECHRNG, "channel out of range"},
    {EL2NSYNC, "level 2 not synchronized"},
    {EL3HLT, "level 3 halted"},
    {EL3RST, "level 3 reset"},
    {ELNRNG, "link out of range"},
    {EUNATCH, "protocol driver not attached"},
    {ENOCSI, "no CSI structure"},
    {EL2HLT, "level 2 halted"},
    {EBADE, "invalid exchange"},
    {EBADR, "invalid request descriptor"},
    {EXFULL, "exchange full"},
    {ENOANO, "no anode"},
    {EBADRQC, "invalid request code"},
    {EBADSLT, "invalid slot"},
    {EBFONT, "bad font file"},
    {ENOSTR, "not a stream"},
    {ENODATA, "no data available"},
    {ETIME, "timer expired"},
    {ENOSR, "no stream resources"},
    {ENONET, "not on network"},
    {ENOPKG, "package not installed"},
    {EREMOTE, "is remote"},
    {ENOLINK, "link severed"},
    {EADV, "advertise error"},
    {ESRMNT, "srmount error"},
    {ECOMM, "communication error"},
    {EPROTO, "protocol error"},
    {EMULTIHOP, "multihop attempted"},
    {EDOTDOT, "RFS specific error"},
    {EBADMSG, "bad message"},
    {EOVERFLOW, "value too large"},
    {ENOTUNIQ, "name not unique"},
    {EBADFD, "bad fd state"},
    {EREMCHG, "remote address changed"},
    {ELIBACC, "cannot access library"},
    {ELIBBAD, "corrupt library"},
    {ELIBSCN, "lib section corrupted"},
    {ELIBMAX, "too many libraries"},
    {ELIBEXEC, "cannot exec library"},
    {EILSEQ, "bad character sequence"},
    {ERESTART, "restart needed"},
    {ESTRPIPE, "streams pipe error"},
    {EUSERS, "too many users"},
    {ENOTSOCK, "not a socket"},
    {EDESTADDRREQ, "destination required"},
    {EMSGSIZE, "message too long"},
    {EPROTOTYPE, "wrong protocol type"},
    {ENOPROTOOPT, "protocol unavailable"},
    {EPROTONOSUPPORT, "protocol unsupported"},
    {ESOCKTNOSUPPORT, "socket type unsupported"},
    {EOPNOTSUPP, "operation unsupported"},
    {EPFNOSUPPORT, "protocol family unsupported"},
    {EAFNOSUPPORT, "address family unsupported"},
    {EADDRINUSE, "address in use"},
    {EADDRNOTAVAIL, "address unavailable"},
    {ENETDOWN, "network is down"},
    {ENETUNREACH, "network unreachable"},
    {ENETRESET, "network reset"},
    {ECONNABORTED, "connection aborted"},
    {ECONNRESET, "connection reset"},
    {ENOBUFS, "no buffer space"},
    {EISCONN, "already connected"},
    {ENOTCONN, "not connected"},
    {ESHUTDOWN, "shut down"},
    {ETOOMANYREFS, "too many references"},
    {ETIMEDOUT, "timed out"},
    {ECONNREFUSED, "connection refused"},
    {EHOSTDOWN, "host is down"},
    {EHOSTUNREACH, "host unreachable"},
    {EALREADY, "already in progress"},
    {EINPROGRESS, "in progress"},
    {ESTALE, "stale file handle"},
    {EUCLEAN, "structure needs cleaning"},
    {ENOTNAM, "not a named file"},
    {ENAVAIL, "not available"},
    {EISNAM, "is a named file"},
    {EREMOTEIO, "remote i/o error"},
    {EDQUOT, "quota exceeded"},
    {ENOMEDIUM, "no medium found"},
    {EMEDIUMTYPE, "wrong medium type"},
    {ECANCELED, "cancelled"},
    {ENOKEY, "no key"},
    {EKEYEXPIRED, "key expired"},
    {EKEYREVOKED, "key revoked"},
    {EKEYREJECTED, "key rejected"},
    {EOWNERDEAD, "owner died"},
    {ENOTRECOVERABLE, "state not recoverable"},
    {ERFKILL, "rf kill"},
    {EHWPOISON, "memory page poisoned"},
};

static const char *ml_strerror(int e) {
    size_t i;
    for (i = 0; i < sizeof(ml_errtab) / sizeof(ml_errtab[0]); i++)
        if (ml_errtab[i].e == e) return ml_errtab[i].m;
    return "unknown";
}

char *strerror(int e) { return (char *)ml_strerror(e); }

void perror(const char *msg) {
    int e = errno;
    if (msg && *msg) {
        write(2, msg, strlen(msg));
        write(2, ": ", 2);
    }
    write(2, ml_strerror(e), strlen(ml_strerror(e)));
    write(2, "\n", 1);
}

int strerror_r(int e, char *buf, size_t n) {
    const char *m = ml_strerror(e);
    size_t l = strlen(m);
    if (!buf || n == 0) return EINVAL;
    if (l >= n) {
        memcpy(buf, m, n - 1);
        buf[n - 1] = '\0';
        return ERANGE;
    }
    memcpy(buf, m, l + 1);
    return 0;
}

#endif /* LIBC_STDIO_ERROR_H */
