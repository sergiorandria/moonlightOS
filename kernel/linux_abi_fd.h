/*
 * linux_abi_fd.h - stage-1 descriptor table (openat/close/read/write/writev/getcwd).
 *
 * Verbatim split from linux_abi.c; included only by linux_abi.c as
 * the single kernel translation unit. Not standalone: shares file-
 * scope statics and helpers with earlier sections of the TU.
 */
#ifndef LINUX_ABI_FD_H
#define LINUX_ABI_FD_H

/* ---- stage-1 descriptors ---------------------------------------------- *
 * A descriptor is one byte naming what it refers to (LIN_FD_*). Two devices
 * are real, because they are what a program opens when it only needs a sink
 * or a source; everything else in the namespace is -ENOENT rather than
 * -ENOSYS, so a program's "missing file" path is exercised instead of its
 * "kernel too old" path.
 *
 * The table lives here rather than in uctx_t on purpose: it is personality
 * state, not a trap-frame field, and trap.S only constrains the frame. The
 * spawn path resets it in linux_abi_prepare_startup(), so a reused slot
 * never inherits descriptors from the program that ran before it. */
static unsigned char lin_fd[NTHREADS][LIN_FD_MAX];

/* Copy a user path into a bounded kernel buffer. Returns its length, or -1
 * when the string is unterminated, too long, or unreadable. One byte per
 * validation because the length is not known until the terminator is found;
 * LIN_PATH_MAX caps the work at 64 range checks. */
static int lin_copy_path(int tid, uint64_t uptr, char *dst)
{
    unsigned i;
    for (i = 0; i < (unsigned)LIN_PATH_MAX; i++) /* bound: LIN_PATH_MAX */
    {
        if (!lin_range_ok(tid, (uintptr_t)(uptr + i), 1, V2_RIGHT_R))
            return -1;
        u_read_bytes(&dst[i], (uintptr_t)(uptr + i), 1);
        if (dst[i] == '\0')
            return (int)i;
    }
    return -1;
}

/* openat(dirfd, path, flags, mode): resolve the two stage-1 devices.
 * AT_FDCWD is the only directory descriptor - a real one would need a
 * filesystem - and the flags are accepted as-is because both nodes are
 * read/write character devices with nothing to create. */
static int64_t lin_openat(int tid, uint64_t dirfd, uint64_t upath)
{
    char path[LIN_PATH_MAX];
    int dev, fd;

    if ((int64_t)dirfd != LIN_AT_FDCWD)
        return lin_abi_err(LIN_EBADF);
    if (lin_copy_path(tid, upath, path) < 0)
        return lin_abi_err(LIN_ENOENT);
    dev = lin_abi_dev_of(path);
    if (dev == LIN_FD_FREE)
        return lin_abi_err(LIN_ENOENT);
    for (fd = LIN_STDIO_MAX; fd < LIN_FD_MAX; fd++) /* bound: LIN_FD_MAX */
    {
        if (lin_fd[tid][fd] == LIN_FD_FREE)
        {
            lin_fd[tid][fd] = (unsigned char)dev;
            return fd;
        }
    }
    return lin_abi_err(LIN_EMFILE);
}

/* close(fd): any open descriptor, including 0..2. Closing stdout and then
 * writing is -EBADF, which is exactly what a program that closes it expects. */
static int64_t lin_close(int tid, uint64_t fd)
{
    if (fd >= (uint64_t)LIN_FD_MAX || lin_fd[tid][fd] == LIN_FD_FREE)
        return lin_abi_err(LIN_EBADF);
    lin_fd[tid][fd] = LIN_FD_FREE;
    return 0;
}

/* read(fd, buf, count). /dev/zero is Linux's: an endless source of zeros,
 * capped per call like every other copy in this translator (a short read is
 * legal). /dev/null is at EOF. Stdin is at EOF too - stage 1 gives a Linux
 * program no input channel - and stdout/stderr are write-only. */
static int64_t lin_read(int tid, uint64_t fd, uint64_t ubuf, uint64_t len)
{
    static const char zeros[64] = {0};
    unsigned n, off;

    if (fd >= (uint64_t)LIN_FD_MAX || lin_fd[tid][fd] == LIN_FD_FREE)
        return lin_abi_err(LIN_EBADF);
    n = lin_abi_write_len(len);
    if (n == 0)
        return 0;
    if (!lin_range_ok(tid, (uintptr_t)ubuf, (unsigned long)n, V2_RIGHT_W))
        return lin_abi_err(LIN_EINVAL);
    switch (lin_fd[tid][fd])
    {
    case LIN_FD_ZERO:
        for (off = 0; off < n; off += (unsigned)sizeof(zeros))
        {
            unsigned chunk = n - off;
            if (chunk > (unsigned)sizeof(zeros))
                chunk = (unsigned)sizeof(zeros);
            u_write_bytes(zeros, (uintptr_t)ubuf + off, chunk);
        }
        return (int64_t)n;
    case LIN_FD_NULL:
    case LIN_FD_STDIO:
        return (fd == 0) ? 0 : lin_abi_err(LIN_EBADF);
    default:
        return lin_abi_err(LIN_EBADF);
    }
}

/* getcwd(buf, size): the personality's namespace has one directory and it is
 * the root, so the answer is constant. Linux returns the length including the
 * NUL, and ERANGE when the caller's buffer cannot hold that. */
static int64_t lin_getcwd(int tid, uint64_t ubuf, uint64_t size)
{
    static const char root[2] = {'/', '\0'};

    if (size < 2)
        return lin_abi_err(LIN_ERANGE);
    if (!lin_range_ok(tid, (uintptr_t)ubuf, 2, V2_RIGHT_W))
        return lin_abi_err(LIN_EINVAL);
    u_write_bytes(root, (uintptr_t)ubuf, 2);
    return 2;
}

/* write(fd, buf, count): print to the polled console.
 * sbi_putchar is the same sink V2_PUTC uses, so a Linux program's stdout and
 * a native compartment's markers land in one stream (and one log). */
static int64_t lin_write(int tid, uint64_t fd, uint64_t ubuf, uint64_t len)
{
    char kb[64];
    unsigned int n, off = 0, chunk;
    unsigned char kind;

    if (fd >= (uint64_t)LIN_FD_MAX)
        return lin_abi_err(LIN_EBADF);
    kind = lin_fd[tid][fd];
    if (kind == LIN_FD_FREE)
        return lin_abi_err(LIN_EBADF);
    n = lin_abi_write_len(len);
    if (n == 0)
        return 0;
    /* A device sink consumes the bytes without reading them, so writing to
     * /dev/null never touches a caller buffer; stdio has to be readable
     * memory before a single byte is printed. */
    if (kind != LIN_FD_STDIO)
        return (int64_t)n;
    if (!lin_abi_write_fd_ok(fd))
        return lin_abi_err(LIN_EBADF);
    /* Validate the WHOLE range once, before the first byte is read: text
     * (RX) is readable, a bad pointer is refused, and a wear-through of the
     * user window cannot be squeezed past a page boundary. */
    if (!lin_range_ok(tid, (uintptr_t)ubuf, (unsigned long)n, V2_RIGHT_R))
        return lin_abi_err(LIN_EINVAL);
    while (off < n) /* bound: n <= LINUX_WRITE_MAX */
    {
        chunk = n - off;
        if (chunk > (unsigned int)sizeof(kb))
            chunk = (unsigned int)sizeof(kb);
        u_read_bytes(kb, (uintptr_t)ubuf + off, (unsigned long)chunk);
        for (unsigned int i = 0; i < chunk; i++) /* bound: chunk */
            sbi_putchar(kb[i]);
        off += chunk;
    }
    return (int64_t)n;
}

/* writev(fd, iov, iovcnt) - what stdio flushes with.
 *
 * Per-iovec work goes through lin_write, so there is ONE copy-out path with
 * one SUM window and one range check per buffer; this function only owns the
 * array itself (copied into a fixed kernel buffer, so a caller cannot make
 * the kernel walk arbitrary memory) and Linux's partial-write accounting: if
 * a later iovec fails after earlier bytes went out, the count written is
 * returned rather than an error, which is exactly what Linux does. */
static int64_t lin_writev(int tid, uint64_t fd, uint64_t uiov, uint64_t iovcnt)
{
    struct
    {
        uint64_t base;
        uint64_t len;
    } iov[LIN_IOV_MAX];
    int64_t total = 0;

    if (!lin_abi_write_fd_ok(fd))
        return lin_abi_err(LIN_EBADF);
    if (!lin_abi_iovcnt_ok(iovcnt))
        return lin_abi_err(LIN_EINVAL);
    if (iovcnt == 0)
        return 0;
    if (!lin_range_ok(tid, (uintptr_t)uiov, (unsigned long)iovcnt * sizeof(iov[0]), V2_RIGHT_R))
        return lin_abi_err(LIN_EINVAL);
    u_read_bytes(iov, (uintptr_t)uiov, (unsigned long)iovcnt * sizeof(iov[0]));
    for (uint64_t i = 0; i < iovcnt; i++) /* bound: LIN_IOV_MAX (checked above) */
    {
        int64_t n = lin_write(tid, fd, iov[i].base, iov[i].len);
        if (n < 0)
            return total > 0 ? total : n; /* short write after partial output */
        total += n;
    }
    return total;
}

#endif /* LINUX_ABI_FD_H */
