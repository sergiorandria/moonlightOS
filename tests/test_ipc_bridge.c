/* test_ipc_bridge.c - differential bridge for the IPC queue ADT.
 *
 * kernel/ipc.h ring primitives (v2_q_send/v2_q_take_send/v2_q_wait/
 * v2_q_take_waiter/v2_q_drop_last/v2_deliver) vs an independent
 * list/semantics reference transcribed from the queue behavior in
 * Isabelle V2_C (c_send/c_recv enqueue/dequeue-on-EP semantics):
 * FIFO order, full-queue refusal, drop-newest-by-sender (R2.5),
 * truncation-with-flag on deliver. Randomized histories cross the
 * ring wrap many times; directed tests cover the rest.
 */
#include <stdio.h>
#include <string.h>

#include "../kernel/ipc.h"

static int failures;

#define CHECK(cond, why)                                                                           \
    do                                                                                             \
    {                                                                                              \
        if (!(cond))                                                                               \
        {                                                                                          \
            printf("FAIL: %s (line %d)\n", why, __LINE__);                                         \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

/* List/semantics reference: plain arrays + memmove compaction. */
typedef struct
{
    unsigned long sender;
    unsigned long len;
    uint64_t words[V2_MSG_MAX];
} ref_slot_t;

static ref_slot_t ref_sendq[V2_IPC_Q];
static int ref_send_len;
static unsigned long ref_recvq[V2_IPC_Q];
static int ref_recv_len;

static void ref_init(void)
{
    ref_send_len = 0;
    ref_recv_len = 0;
}

static int ref_send(unsigned long sender, const uint64_t *w, unsigned long len)
{
    int i;
    if (len > (unsigned long)V2_MSG_MAX)
        return V2_ERR_INVALID;
    if (ref_send_len >= V2_IPC_Q)
        return V2_ERR_OVERFLOW;
    ref_sendq[ref_send_len].sender = sender;
    ref_sendq[ref_send_len].len = len;
    for (i = 0; i < (int)len; i++)
        ref_sendq[ref_send_len].words[i] = w[i];
    ref_send_len++;
    return V2_OK;
}

static int ref_wait(unsigned long tid)
{
    if (ref_recv_len >= V2_IPC_Q)
        return V2_ERR_OVERFLOW;
    ref_recvq[ref_recv_len++] = tid;
    return V2_OK;
}

static int ref_take_waiter(unsigned long *tid)
{
    int i;
    if (ref_recv_len <= 0)
        return V2_ERR_OVERFLOW;
    *tid = ref_recvq[0];
    for (i = 0; i + 1 < ref_recv_len; i++)
        ref_recvq[i] = ref_recvq[i + 1];
    ref_recv_len--;
    return V2_OK;
}

static int ref_take_send(ref_slot_t *out)
{
    int i;
    if (ref_send_len <= 0)
        return V2_ERR_OVERFLOW;
    *out = ref_sendq[0];
    for (i = 0; i + 1 < ref_send_len; i++)
        ref_sendq[i] = ref_sendq[i + 1];
    ref_send_len--;
    return V2_OK;
}

static int ref_drop_last(unsigned long sender)
{
    int i, drop = -1;
    for (i = 0; i < ref_send_len; i++)
        if (ref_sendq[i].sender == sender)
            drop = i;
    if (drop < 0)
        return 0;
    for (i = drop; i + 1 < ref_send_len; i++)
        ref_sendq[i] = ref_sendq[i + 1];
    ref_send_len--;
    return 1;
}

static unsigned long lcg_state = 0xabcdef1234567UL;

static unsigned long lcg(void)
{
    lcg_state = lcg_state * 6364136223846793005UL + 1442695040888963407UL;
    return lcg_state >> 33;
}

int main(void)
{
    v2_ep_t ep;
    int iter;

    v2_ep_init(&ep);
    ref_init();

    for (iter = 0; iter < 50000 && failures == 0; iter++)
    {
        unsigned long r = lcg() % 100u;
        if (r < 35u)
        {
            uint64_t w[V2_MSG_MAX];
            unsigned long sender = lcg() % 4u;
            unsigned long len = lcg() % 7u; /* 0..6: >MAX must refuse */
            unsigned long i;
            int want, got;
            for (i = 0; i < (unsigned long)V2_MSG_MAX; i++)
                w[i] = lcg();
            want = ref_send(sender, w, len);
            got = v2_q_send(&ep, sender, w, len);
            if (want != got)
            {
                printf("FAIL: q_send iter=%d len=%lu ref=%d real=%d\n", iter, len, want, got);
                failures++;
            }
        }
        else if (r < 50u)
        {
            unsigned long tid = lcg() % 20u;
            int want = ref_wait(tid);
            int got = v2_q_wait(&ep, tid);
            if (want != got)
            {
                printf("FAIL: q_wait iter=%d ref=%d real=%d\n", iter, want, got);
                failures++;
            }
        }
        else if (r < 65u)
        {
            ref_slot_t want_slot;
            v2_slot_t got_slot;
            int want = ref_take_send(&want_slot);
            int got = v2_q_take_send(&ep, &got_slot);
            if (want != got)
            {
                printf("FAIL: take_send rc iter=%d ref=%d real=%d\n", iter, want, got);
                failures++;
            }
            else if (got == V2_OK)
            {
                unsigned long i;
                if (got_slot.sender != want_slot.sender || got_slot.len != want_slot.len)
                {
                    printf("FAIL: take_send meta iter=%d\n", iter);
                    failures++;
                }
                for (i = 0; i < want_slot.len; i++)
                {
                    if (got_slot.words[i] != want_slot.words[i])
                    {
                        printf("FAIL: take_send words iter=%d i=%lu\n", iter, i);
                        failures++;
                        break;
                    }
                }
                /* Deliver with random cap semantics on the taken slot. */
                if (!failures)
                {
                    uint64_t dst[V2_MSG_MAX];
                    unsigned long cap = lcg() % 6u;
                    unsigned long out_len = 0xdeadUL;
                    unsigned long want_len = want_slot.len < cap ? want_slot.len : cap;
                    int drc = v2_deliver(&got_slot, dst, cap, &out_len);
                    int want_rc = want_slot.len > cap ? V2_ERR_OVERFLOW : V2_OK;
                    unsigned long i2;
                    if (drc != want_rc || out_len != want_len)
                    {
                        printf("FAIL: deliver iter=%d cap=%lu rc=%d/%d len=%lu/%lu\n", iter, cap,
                               drc, want_rc, out_len, want_len);
                        failures++;
                    }
                    for (i2 = 0; i2 < want_len && !failures; i2++)
                        if (dst[i2] != want_slot.words[i2])
                        {
                            printf("FAIL: deliver words iter=%d\n", iter);
                            failures++;
                        }
                }
            }
        }
        else if (r < 80u)
        {
            unsigned long want_tid = 0, got_tid = 0;
            int want = ref_take_waiter(&want_tid);
            int got = v2_q_take_waiter(&ep, &got_tid);
            if (want != got || (got == V2_OK && got_tid != want_tid))
            {
                printf("FAIL: take_waiter iter=%d ref=%d/%lu real=%d/%lu\n", iter, want, want_tid,
                       got, got_tid);
                failures++;
            }
        }
        else
        {
            unsigned long sender = lcg() % 5u; /* 4 = never queued */
            int want = ref_drop_last(sender);
            int got = v2_q_drop_last(&ep, sender);
            if (want != got)
            {
                printf("FAIL: drop_last iter=%d ref=%d real=%d\n", iter, want, got);
                failures++;
            }
        }
    }

    /* Directed: NULL/invalid arguments fail closed, state untouched. */
    {
        v2_slot_t s;
        uint64_t w[V2_MSG_MAX] = {1, 2, 3, 4};
        unsigned long tid = 0, out_len = 0;
        CHECK(v2_q_send(0, 1, w, 1) == V2_ERR_INVALID, "null ep send");
        CHECK(v2_q_send(&ep, 1, 0, 1) == V2_ERR_INVALID, "null words send");
        CHECK(v2_q_take_send(&ep, 0) == V2_ERR_INVALID, "null out take_send");
        CHECK(v2_q_take_waiter(&ep, 0) == V2_ERR_INVALID, "null tid take_waiter");
        CHECK(v2_q_wait(0, 1) == V2_ERR_INVALID, "null ep wait");
        CHECK(v2_q_drop_last(0, 1) == 0, "null ep drop_last");
        CHECK(v2_deliver(0, w, 4, &out_len) == V2_ERR_INVALID, "null slot deliver");
        CHECK(v2_deliver(&s, 0, 4, &out_len) == V2_ERR_INVALID, "null dst deliver");
        CHECK(v2_deliver(&s, w, 4, 0) == V2_ERR_INVALID, "null out_len deliver");
        (void)tid;
    }

    if (failures == 0)
        printf("PASS: test_ipc_bridge\n");
    return failures != 0;
}
