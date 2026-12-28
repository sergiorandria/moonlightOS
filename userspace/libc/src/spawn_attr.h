/*
 * spawn_attr.h - posix_spawn attribute accessors.
 *
 * Verbatim split from spawn.c; included only by spawn.c in the
 * libc single-TU build. Not standalone: shares spawn attribute and
 * file-action types from spawn headers in this TU.
 */
#ifndef LIBC_SPAWN_ATTR_H
#define LIBC_SPAWN_ATTR_H

int posix_spawnattr_init(posix_spawnattr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    memset(a, 0, sizeof(*a));
    return 0;
}

int posix_spawnattr_destroy(posix_spawnattr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int posix_spawnattr_setflags(posix_spawnattr_t *a, short f) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    a->flags = f;
    return 0;
}

int posix_spawnattr_getflags(const posix_spawnattr_t *a, short *f) {
    if (!a || !f) {
        errno = EINVAL;
        return EINVAL;
    }
    *f = a->flags;
    return 0;
}

int posix_spawnattr_setpgroup(posix_spawnattr_t *a, pid_t p) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    a->flags |= POSIX_SPAWN_SETPGROUP;
    a->pgroup = p;
    return 0;
}

int posix_spawnattr_getpgroup(const posix_spawnattr_t *a, pid_t *p) {
    if (!a || !p) {
        errno = EINVAL;
        return EINVAL;
    }
    *p = a->pgroup;
    return 0;
}

int posix_spawnattr_setsigmask(posix_spawnattr_t *a, const sigset_t *m) {
    if (!a || !m) {
        errno = EINVAL;
        return EINVAL;
    }
    a->flags |= POSIX_SPAWN_SETSIGMASK;
    a->mask = *m;
    return 0;
}

int posix_spawnattr_getsigmask(const posix_spawnattr_t *a, sigset_t *m) {
    if (!a || !m) {
        errno = EINVAL;
        return EINVAL;
    }
    *m = a->mask;
    return 0;
}

int posix_spawnattr_setsigdefault(posix_spawnattr_t *a,
                                  const sigset_t *m) {
    if (!a || !m) {
        errno = EINVAL;
        return EINVAL;
    }
    a->flags |= POSIX_SPAWN_SETSIGDEF;
    a->def = *m;
    return 0;
}

int posix_spawnattr_getsigdefault(const posix_spawnattr_t *a,
                                  sigset_t *m) {
    if (!a || !m) {
        errno = EINVAL;
        return EINVAL;
    }
    *m = a->def;
    return 0;
}

#endif /* LIBC_SPAWN_ATTR_H */
