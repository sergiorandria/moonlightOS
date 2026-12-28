/*
 * stdlib_process.h - quick_exit, system and aligned allocation.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_PROCESS_H
#define LIBC_STDLIB_PROCESS_H

/* ---- quick_exit ---- */

#define ML_QUICK_MAX 32
static void (*ml_quick_fns[ML_QUICK_MAX])(void);
static int ml_quick_n = 0;

int at_quick_exit(void (*fn)(void)) {
    if (!fn || ml_quick_n >= ML_QUICK_MAX) return -1;
    ml_quick_fns[ml_quick_n++] = fn;
    return 0;
}

void quick_exit(int code) {
    while (ml_quick_n > 0) ml_quick_fns[--ml_quick_n]();
    _Exit(code);
}

/* ---- system (fork + exec sh, POSIX 127 fallback) ---- */

int system(const char *cmd) {
    pid_t pid;
    int status;
    char *argv[4];
    if (!cmd) {
        /* Nonzero iff a command processor exists (an executable
         * "sh" in the VFS). No shell image -> 0, honestly. */
        if (access("sh", X_OK) == 0) return 1;
        return 0;
    }
    argv[0] = "sh";
    argv[1] = "-c";
    argv[2] = (char *)cmd;
    argv[3] = 0;
    if (posix_spawn(&pid, "sh", 0, 0, argv, environ) != 0) return -1;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    return status;
}

/* ---- aligned allocation (over-allocate + align, stash base) ---- */

static int ml_is_pow2(size_t x) { return x != 0 && (x & (x - 1)) == 0; }

int posix_memalign(void **pp, size_t align, size_t n) {
    /* Over-allocate, align inside, register base in the side table
     * that free() consults (the K&R header stays at the malloc'd
     * base, untouched). */
    size_t total;
    void *raw;
    uintptr_t a;
    if (!pp) return EINVAL;
    *pp = 0;
    if (!ml_is_pow2(align) || align < sizeof(void *)) return EINVAL;
    if (n == 0) n = 1;
    if (n > (size_t)-1 - align - ML_UNIT) return ENOMEM;
    /* Room for n bytes at an aligned address that starts at or after the
     * raw payload (raw + header), plus the alignment slack. */
    total = n + align + ML_UNIT;
    raw = malloc(total);
    if (!raw) return ENOMEM;
    /* Align strictly INSIDE the payload (raw + ML_UNIT, never raw or the
     * header bytes): handing the caller a == raw (or a inside the header)
     * would let its first write overwrite the block header (R3.2/N8). */
    a = ((uintptr_t)raw + ML_UNIT + align - 1) & ~(align - 1);
    /* Register aligned -> raw (and the alignment itself, for realloc)
     * atomically with the capacity check: two threads must not both see
     * a free slot and overwrite each other's entry. */
    ml_lock();
    if (ml_al_n >= ML_ALIGNED_MAX) {
        ml_unlock();
        free(raw);
        return ENOMEM;
    }
    ml_al_tab[ml_al_n].aligned = (void *)a;
    ml_al_tab[ml_al_n].raw = raw;
    ml_al_tab[ml_al_n].align = align;
    ml_al_n++;
    ml_unlock();
    *pp = (void *)a;
    return 0;
}

void *aligned_alloc(size_t align, size_t n) {
    void *p = 0;
    /* C11: alignment must be a supported (power-of-2) value and the
     * size a multiple of it; malloc'd blocks already satisfy
     * _Alignof(max_align_t) = 16 here. */
    if (!ml_is_pow2(align) || n % align != 0) {
        errno = EINVAL;
        return 0;
    }
    if (posix_memalign(&p, align, n) != 0) {
        errno = ENOMEM;
        return 0;
    }
    return p;
}


#endif /* LIBC_STDLIB_PROCESS_H */
