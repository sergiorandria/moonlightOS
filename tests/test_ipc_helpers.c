/* tests/test_ipc_helpers.c — host tests for userspace/lib/ipc_helpers.c.
 *
 * Covers the parts that used to be placeholders:
 *  - ipc_send_sync accepts only its own reply (msg_id match), tolerates
 *    services that do not echo msg_id, and defers all other traffic
 *  - the deferred stash is bounded (oldest evicted) and drained by
 *    ipc_recv() instead of losing messages
 *  - ipc_check_flow_control reports a send that overflowed and is one-shot
 *
 * Build: gcc -Wall -Wextra -Werror -I userspace/include -I userspace/abi \
 *          -o /tmp/test_ipc_helpers tests/test_ipc_helpers.c \
 *          userspace/lib/ipc_helpers.c
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "../userspace/include/services/ipc_helpers.h"
#include "../userspace/include/services/ipc_protocol.h"
#include "../userspace/lib/moonlight.h"

#define RXQ_MAX 64

static moonlight_msg_t rxq[RXQ_MAX];
static int rx_head, rx_tail;
static int send_rc = 0;
static int asend_rc = 0;
static int sent_count;
static uint32_t last_asend_words;

static void rx_reset(void)
{
    rx_head = rx_tail = 0;
}

static void rx_push(uint32_t sender, uint32_t length, uint64_t w0, uint64_t w1)
{
    moonlight_msg_t *m = &rxq[rx_tail++ % RXQ_MAX];
    memset(m, 0, sizeof(*m));
    m->sender_tcb = sender;
    m->length = length;
    m->words[0] = w0;
    m->words[1] = w1;
}

int moonlight_send(uint32_t ep, void *msg)
{
    (void)ep;
    (void)msg;
    sent_count++;
    return send_rc;
}

int moonlight_asend(uint32_t ep, void *msg)
{
    (void)ep;
    last_asend_words = ((moonlight_msg_t *)msg)->length;
    sent_count++;
    return asend_rc;
}

int moonlight_recv(uint32_t ep, void *msg)
{
    (void)ep;
    if (rx_head == rx_tail)
        return -1; /* script exhausted */
    *(moonlight_msg_t *)msg = rxq[rx_head++ % RXQ_MAX];
    return 0;
}

int moonlight_yield(void) { return 0; }

static int failures;
#define CHECK(cond, why) do { \
    if (!(cond)) { printf("FAIL: %s (line %d)\n", why, __LINE__); failures++; } \
} while (0)

static uint64_t reply_word(uint32_t msg_type, uint32_t msg_id)
{
    return (uint64_t)msg_type | ((uint64_t)msg_id << 32);
}

int main(void)
{
    const uint32_t self = 1;
    const uint32_t target = 4;

    printf("=== test_ipc_helpers ===\n");

    /* 1. Own reply wins; other-sender + stale-target traffic is stashed. */
    rx_reset();
    {
        msg_app_read_t req = {.msg_type = MSG_APP_READ, .tty_id = 0, .max_len = 8};
        msg_response_t resp;
        memset(&resp, 0, sizeof(resp));

        rx_push(99, 4, reply_word(MSG_ACK, 0), 0xAAAA);
        rx_push(target, 4, reply_word(MSG_ACK, 99), 0xBBBB); /* stale */
        rx_push(target, 4, reply_word(MSG_ACK, 1), 0x1234);  /* ours (id 1) */

        int n = ipc_send_sync(self, target, &req, sizeof(req), &resp, sizeof(resp));
        CHECK(n == (int)sizeof(resp), "reply byte count");
        CHECK(resp.msg_type == MSG_ACK && resp.msg_id == 1, "own reply accepted");

        /* The two deferred messages come back via ipc_recv, oldest first. */
        msg_response_t d1, d2;
        uint32_t sender = 0;
        memset(&d1, 0, sizeof(d1));
        memset(&d2, 0, sizeof(d2));
        CHECK(ipc_recv(self, &d1, sizeof(d1), &sender) == (int)sizeof(d1),
              "stashed other-sender delivered");
        CHECK(sender == 99 && d1.msg_id == 0, "other sender preserved");
        CHECK(ipc_recv(self, &d2, sizeof(d2), &sender) == (int)sizeof(d2),
              "stashed stale reply delivered");
        CHECK(sender == target && d2.msg_id == 99, "stale target preserved");
    }

    /* 2. Services that do not echo msg_id (0) still work (compat). */
    rx_reset();
    {
        msg_app_read_t req = {.msg_type = MSG_APP_READ, .tty_id = 0, .max_len = 8};
        msg_response_t resp;
        memset(&resp, 0, sizeof(resp));
        rx_push(target, 4, reply_word(MSG_ACK, 0), 0x55);
        int n = ipc_send_sync(self, target, &req, sizeof(req), &resp, sizeof(resp));
        CHECK(n == (int)sizeof(resp), "non-echo reply accepted");
        CHECK(resp.status == 0x55, "non-echo payload copied");
    }

    /* 3. A zero-word reply is still a reply. */
    rx_reset();
    {
        uint32_t req = MSG_PING;
        uint32_t resp = 0xFFFFFFFFu;
        rx_push(target, 0, 0, 0);
        int n = ipc_send_sync(self, target, &req, sizeof(req), &resp, sizeof(resp));
        CHECK(n == 0, "empty reply returns zero bytes");
    }

    /* 4. Bounded stash: 20 foreign messages -> only the newest 16 survive. */
    rx_reset();
    {
        msg_app_read_t req = {.msg_type = MSG_APP_READ, .tty_id = 0, .max_len = 8};
        msg_response_t resp;
        memset(&resp, 0, sizeof(resp));
        for (uint32_t i = 0; i < 20; i++)
            rx_push(99, 4, reply_word(MSG_ACK, 0), i);
        rx_push(target, 4, reply_word(MSG_ACK, 4), 0); /* 4th request */
        CHECK(ipc_send_sync(self, target, &req, sizeof(req), &resp, sizeof(resp)) ==
                  (int)sizeof(resp),
              "reply after burst accepted");
        for (uint32_t i = 4; i < 20; i++)
        {
            msg_response_t d;
            uint32_t sender = 0;
            CHECK(ipc_recv(self, &d, sizeof(d), &sender) == (int)sizeof(d),
                  "stash drain");
            CHECK(sender == 99 && d.status == i, "oldest evicted, order kept");
        }
        CHECK(ipc_recv(self, &resp, sizeof(resp), 0) == -1, "stash empty");
    }

    /* 5. ipc_recv copies only the reported words (never a fixed 32 bytes). */
    rx_reset();
    {
        msg_response_t small;
        uint32_t sender = 0;
        memset(&small, 0, sizeof(small));
        rx_push(7, 1, reply_word(MSG_ACK, 0), 0);
        CHECK(ipc_recv(self, &small, sizeof(small), &sender) == 8,
              "length-bounded recv");
        CHECK(sender == 7 && small.msg_type == MSG_ACK, "recv payload");
    }

    /* 6. Flow control: latch an overflow once, clear on read. */
    CHECK(ipc_check_flow_control(self) == 0, "no pressure initially");
    asend_rc = -2; /* V2_ERR_OVERFLOW */
    {
        msg_app_write_t w = {.msg_type = MSG_APP_WRITE, .tty_id = 0, .len = 0};
        CHECK(ipc_send_async(target, &w, sizeof(w)) == -2, "async overflow");
        CHECK(last_asend_words == (uint32_t)((sizeof(w) + 7u) / 8u),
              "async sends logical word count");
        CHECK(ipc_send_async(target, &w.msg_type, sizeof(w.msg_type)) == -2,
              "one-word ping send");
        CHECK(last_asend_words == 1, "one-word protocol length preserved");
    }
    CHECK(ipc_check_flow_control(self) == 1, "overflow reported");
    CHECK(ipc_check_flow_control(self) == 0, "overflow is one-shot");

    send_rc = -2;
    {
        uint32_t req = MSG_PING;
        CHECK(ipc_send_sync(self, target, &req, sizeof(req), 0, 0) == -2,
              "sync overflow");
    }
    CHECK(ipc_check_flow_control(self) == 1, "sync overflow reported");

    if (failures == 0)
        printf("PASS: ipc helpers\n");
    else
        printf("FAIL: ipc helpers (%d)\n", failures);
    return failures ? 1 : 0;
}
