/*
 * sem_named.h - named semaphore open, close and unlink operations.
 *
 * Verbatim split from sem.c; included only by sem.c in the libc
 * single-TU build. Not standalone: shares semaphore validation and
 * named-semaphore registry defined in earlier unity headers.
 */
#ifndef LIBC_SEM_NAMED_H
#define LIBC_SEM_NAMED_H

sem_t *sem_open(const char *name, int flags, ...) {
    int i, create = 0;
    unsigned value = 0;
    mode_t mode = 0666;
    if (!ml_sem_name_ok(name)) {
        errno = EINVAL;
        return SEM_FAILED;
    }
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        value = va_arg(ap, unsigned);
        va_end(ap);
        create = 1;
        (void)mode;
    }
    ml_nsem_lock_fn();
    for (i = 0; i < ML_NSEM; i++) {
        if (ml_nsems[i].used && strcmp(ml_nsems[i].name, name) == 0) {
            if (create && (flags & O_EXCL)) {
                ml_nsem_unlock_fn();
                errno = EEXIST;
                return SEM_FAILED;
            }
            ml_nsems[i].refs++;
            ml_nsem_unlock_fn();
            return &ml_nsems[i].sem;
        }
    }
    if (!create) {
        ml_nsem_unlock_fn();
        errno = ENOENT;
        return SEM_FAILED;
    }
    for (i = 0; i < ML_NSEM; i++) {
        if (!ml_nsems[i].used) {
            ml_nsems[i].used = 1;
            strncpy(ml_nsems[i].name, name, 31);
            ml_nsems[i].name[31] = '\0';
            ml_nsems[i].sem.count = (int)value;
            ml_nsems[i].sem.valid = 1;
            ml_nsems[i].refs = 1;
            ml_nsem_unlock_fn();
            return &ml_nsems[i].sem;
        }
    }
    ml_nsem_unlock_fn();
    errno = ENOMEM;
    return SEM_FAILED;
}

int sem_close(sem_t *s) {
    int i;
    if (!s) {
        errno = EINVAL;
        return -1;
    }
    ml_nsem_lock_fn();
    for (i = 0; i < ML_NSEM; i++) {
        if (ml_nsems[i].used && &ml_nsems[i].sem == s) {
            if (--ml_nsems[i].refs <= 0) ml_nsems[i].used = 0;
            ml_nsem_unlock_fn();
            return 0;
        }
    }
    ml_nsem_unlock_fn();
    errno = EINVAL;
    return -1;
}

int sem_unlink(const char *name) {
    int i;
    if (!ml_sem_name_ok(name)) {
        errno = EINVAL;
        return -1;
    }
    ml_nsem_lock_fn();
    for (i = 0; i < ML_NSEM; i++) {
        if (ml_nsems[i].used && strcmp(ml_nsems[i].name, name) == 0) {
            ml_nsems[i].used = 0;
            ml_nsem_unlock_fn();
            return 0;
        }
    }
    ml_nsem_unlock_fn();
    errno = ENOENT;
    return -1;
}

#endif /* LIBC_SEM_NAMED_H */
