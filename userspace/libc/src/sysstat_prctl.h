/*
 * sysstat_prctl.h - process-local prctl controls.
 *
 * Verbatim split from sysstat.c; included only by sysstat.c in the
 * libc single-TU build. Not standalone: shares process-local state
 * and helpers declared in sysstat.c and earlier unity headers.
 */
#ifndef LIBC_SYSSTAT_PRCTL_H
#define LIBC_SYSSTAT_PRCTL_H

/* ---- prctl (process-local controls in libc cells) ---- */

extern int gettid(void);

static int ml_pdeathsig = 0;
static int ml_dumpable = 1;
static int ml_keepcaps = 0;
static char ml_pr_name[16] = "moonlight";
static unsigned long ml_timerslack = 50000;
static int ml_no_new_privs = 0;
static int ml_thp_disable = 0;

int prctl(int op, ...) {
    va_list ap;
    unsigned long a1 = 0, a2 = 0;
    /* Every option below takes at most two pointer-sized args; read
     * both up front as unsigned long (LP64 varargs slots are already
     * word-sized, so int callers are safe). */
    va_start(ap, op);
    a1 = va_arg(ap, unsigned long);
    a2 = va_arg(ap, unsigned long);
    va_end(ap);
    switch (op) {
    case PR_SET_PDEATHSIG:
        if (a1 >= 65) {
            errno = EINVAL;
            return -1;
        }
        ml_pdeathsig = (int)a1;
        return 0;
    case PR_GET_PDEATHSIG: {
        int *out = (int *)a1;
        if (!out) {
            errno = EFAULT;
            return -1;
        }
        *out = ml_pdeathsig;
        return 0;
    }
    case PR_SET_DUMPABLE:
        if (a1 > 1) {
            errno = EINVAL;
            return -1;
        }
        ml_dumpable = (int)a1;
        return 0;
    case PR_GET_DUMPABLE:
        return ml_dumpable;
    case PR_SET_KEEPCAPS:
        if (a1 > 1) {
            errno = EINVAL;
            return -1;
        }
        ml_keepcaps = (int)a1;
        return 0;
    case PR_GET_KEEPCAPS:
        return ml_keepcaps;
    case PR_SET_NAME: {
        const char *name = (const char *)a1;
        size_t i;
        if (!name) {
            errno = EFAULT;
            return -1;
        }
        for (i = 0; i < 15 && name[i]; i++) ml_pr_name[i] = name[i];
        ml_pr_name[i] = '\0';
        return 0;
    }
    case PR_GET_NAME: {
        char *out = (char *)a1;
        if (!out) {
            errno = EFAULT;
            return -1;
        }
        memcpy(out, ml_pr_name, 16);
        return 0;
    }
    case PR_SET_TIMERSLACK:
        if (a1 == 0) {
            errno = EINVAL;
            return -1;
        }
        ml_timerslack = a1;
        return 0;
    case PR_GET_TIMERSLACK:
        return (int)ml_timerslack;
    case PR_SET_NO_NEW_PRIVS:
        if (a1 > 1) {
            errno = EINVAL;
            return -1;
        }
        if (a1 == 0 && ml_no_new_privs) {
            errno = EINVAL; /* one-way bit (Linux semantics) */
            return -1;
        }
        ml_no_new_privs = (int)a1;
        return 0;
    case PR_GET_NO_NEW_PRIVS:
        return ml_no_new_privs;
    case PR_SET_THP_DISABLE:
        if (a1 > 1) {
            errno = EINVAL;
            return -1;
        }
        ml_thp_disable = (int)a1; /* single RW domain: stored, always off */
        return 0;
    case PR_GET_THP_DISABLE:
        return ml_thp_disable;
    case PR_GET_TID_ADDRESS:
        return gettid(); /* set_tid_address stores nothing; caller id */
    case PR_SET_VMA:
        /* Anonymous VMA naming needs file-backed mappings (ENOSYS in
         * the kernel): validate the sub-op, then report honestly. */
        (void)a2;
        if (a1 != (unsigned long)PR_SET_VMA_ANON_NAME) {
            errno = EINVAL;
            return -1;
        }
        errno = ENOSYS;
        return -1;
    default:
        errno = EINVAL; /* needs kernel MMU/scheduler support */
        return -1;
    }
}

#endif /* LIBC_SYSSTAT_PRCTL_H */
