/*
 * pthread_tsd.h - thread-specific data and cancellation state.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_TSD_H
#define LIBC_PTHREAD_TSD_H

/* ---- thread-specific data (fixed table, per-thread rows) ---- */

#define ML_KEYS_MAX 32
static struct {
    int used;
    void (*dtor)(void *);
    void *vals[ML_PTHREAD_MAX];
    int tids[ML_PTHREAD_MAX];
} ml_keys[ML_KEYS_MAX];
static int ml_keys_lock = 0;

int pthread_key_create(pthread_key_t *k, void (*dtor)(void *)) {
    int i;
    if (!k) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&ml_keys_lock);
    for (i = 0; i < ML_KEYS_MAX; i++) {
        if (!ml_keys[i].used) {
            int j;
            ml_keys[i].used = 1;
            ml_keys[i].dtor = dtor;
            for (j = 0; j < ML_PTHREAD_MAX; j++) {
                ml_keys[i].vals[j] = 0;
                ml_keys[i].tids[j] = 0;
            }
            ml_spin_unlock(&ml_keys_lock);
            *k = (pthread_key_t)i;
            return 0;
        }
    }
    ml_spin_unlock(&ml_keys_lock);
    errno = EAGAIN;
    return EAGAIN;
}

int pthread_key_delete(pthread_key_t k) {
    if (k >= ML_KEYS_MAX || !ml_keys[k].used) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&ml_keys_lock);
    ml_keys[k].used = 0;
    ml_spin_unlock(&ml_keys_lock);
    return 0;
}

int pthread_setspecific(pthread_key_t k, const void *v) {
    int me = ml_tid(), i;
    if (k >= ML_KEYS_MAX || !ml_keys[k].used) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&ml_keys_lock);
    for (i = 0; i < ML_PTHREAD_MAX; i++) {
        if (ml_keys[k].tids[i] == me || ml_keys[k].tids[i] == 0) {
            ml_keys[k].tids[i] = me;
            ml_keys[k].vals[i] = (void *)v;
            ml_spin_unlock(&ml_keys_lock);
            return 0;
        }
    }
    ml_spin_unlock(&ml_keys_lock);
    errno = ENOMEM;
    return ENOMEM;
}

void *pthread_getspecific(pthread_key_t k) {
    int me = ml_tid(), i;
    void *v = 0;
    if (k >= ML_KEYS_MAX || !ml_keys[k].used) return 0;
    ml_spin_lock(&ml_keys_lock);
    for (i = 0; i < ML_PTHREAD_MAX; i++) {
        if (ml_keys[k].tids[i] == me) {
            v = ml_keys[k].vals[i];
            break;
        }
    }
    ml_spin_unlock(&ml_keys_lock);
    return v;
}

int pthread_setcancelstate(int s, int *old) {
    if (old) *old = PTHREAD_CANCEL_ENABLE;
    if (s != 0 && s != 1) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int pthread_setcanceltype(int t, int *old) {
    if (old) *old = PTHREAD_CANCEL_DEFERRED;
    if (t != 0 && t != 1) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}


#endif /* LIBC_PTHREAD_TSD_H */
