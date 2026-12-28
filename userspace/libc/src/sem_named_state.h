/*
 * sem_named_state.h - named semaphore registry, lock and name validation.
 *
 * Verbatim split from sem.c; included only by sem.c in the libc
 * single-TU build. Not standalone: shares semaphore validation and
 * named-semaphore registry defined in earlier unity headers.
 */
#ifndef LIBC_SEM_NAMED_STATE_H
#define LIBC_SEM_NAMED_STATE_H

/* ---- named semaphores: registry + VFS marker file ---- */

#define ML_NSEM 16
static struct {
    int used;
    char name[32];
    sem_t sem;
    int refs;
} ml_nsems[ML_NSEM];
static int ml_nsem_lock = 0;

static void ml_nsem_lock_fn(void) {
    while (__sync_lock_test_and_set(&ml_nsem_lock, 1)) sched_yield();
}

static void ml_nsem_unlock_fn(void) {
    __sync_lock_release(&ml_nsem_lock);
}

static int ml_sem_name_ok(const char *name) {
    size_t i = 0;
    if (!name || name[0] != '/' || name[1] == '\0') return 0;
    name++;
    while (name[i]) {
        char c = name[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '.' || c == '_' ||
                 c == '-';
        if (c == '/' || !ok || i >= 27) return 0;
        i++;
    }
    return i > 0 && name[0] != '-';
}

#endif /* LIBC_SEM_NAMED_STATE_H */
