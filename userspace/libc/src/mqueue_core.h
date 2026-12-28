/*
 * mqueue_core.h - queue registry, locks, ids and name validation.
 *
 * Verbatim split from mqueue.c; included only by mqueue.c in the
 * libc single-TU build. Not standalone: shares registry state and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_MQUEUE_CORE_H
#define LIBC_MQUEUE_CORE_H

#define ML_MQ_MAX 8
#define ML_MQ_MSGS 16
#define ML_MQ_SIZE 256

typedef struct {
    int used;
    char name[32];
    struct mq_attr attr;
    char msgs[ML_MQ_MSGS][ML_MQ_SIZE];
    unsigned lens[ML_MQ_MSGS];
    unsigned prios[ML_MQ_MSGS];
    unsigned head, tail, count;
    int refs;
} ml_mq_t;

static ml_mq_t ml_mqs[ML_MQ_MAX];
static int ml_mq_lock = 0;

static void ml_mq_lock_fn(void) {
    while (__sync_lock_test_and_set(&ml_mq_lock, 1)) sched_yield();
}

static void ml_mq_unlock_fn(void) {
    __sync_lock_release(&ml_mq_lock);
}

static int ml_mq_id(ml_mq_t *q) { return (int)(q - ml_mqs) + 100; }

static ml_mq_t *ml_mq_lookup(mqd_t q) {
    int i = q - 100;
    if (i < 0 || i >= ML_MQ_MAX || !ml_mqs[i].used) return 0;
    return &ml_mqs[i];
}

static int ml_mq_name_ok(const char *name) {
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

#endif /* LIBC_MQUEUE_CORE_H */
