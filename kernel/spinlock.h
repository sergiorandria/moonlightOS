/* spinlock.h - ticketless TAS spinlock (AMO swap), SMP step 1.
 *
 * The big kernel lock for the SMP bring-up: held around kernel C code
 * on every hart, dropped only at enter_thread (U-mode runs unlocked).
 * Step 1 uses it only to serialize the hart-online handshake; trap
 * paths take it from step 2. Single-hart builds pay two fences on
 * lock/unlock and nothing else (uncontended fast path).
 */
#ifndef V2_SPINLOCK_H
#define V2_SPINLOCK_H

typedef struct
{
    volatile unsigned int lock;
} spinlock_t;

static inline void spinlock_init(spinlock_t *l)
{
    l->lock = 0;
}

static inline void spinlock_acquire(spinlock_t *l)
{
    unsigned int one = 1u, prev;
    for (;;)
    {
#ifdef __CHERI_PURE_CAPABILITY__
        __asm__ volatile("amoswap.w %0, %2, (%1)\n"
                         : "=r"(prev)
                         : "C"(l), "r"(one)
                         : "memory");
#else
        __asm__ volatile("amoswap.w %0, %2, (%1)\n"
                         : "=r"(prev)
                         : "r"(l), "r"(one)
                         : "memory");
#endif
        if (prev == 0u)
            break;
        while (l->lock != 0u)
            __asm__ volatile("wfi");
    }
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

static inline void spinlock_release(spinlock_t *l)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    l->lock = 0u;
    __asm__ volatile("fence iorw, ow" ::: "memory");
}

#endif /* V2_SPINLOCK_H */
