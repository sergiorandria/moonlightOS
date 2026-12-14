/* tests/test_app_batch.c - the client-side paint batching state machine.
 *
 * apps/lib/app.h paints with ASEND + GUI_RPC_SILENT and flushes every
 * APP_BATCH calls with a blocking DRAIN (apply, do not present); app_sync is
 * the only call that presents. That is what stops a full repaint from
 * flickering in pieces (changelog 2026-11-18) and what keeps the server's
 * 32-slot endpoint queue from overflowing. The seam is APP_SEND/APP_ASEND/
 * APP_RECV/APP_SELF; this file substitutes a fake server and drives the
 * state machine without a kernel.
 *
 * The transport is counted, not mocked loosely: every case asserts the exact
 * sequence (which call, silent or not, in which order), so a regression that
 * presents mid-batch or forgets the retry fails here. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_GUI_TID 10u
#define TX_MAX 64
#define RX_MAX 64

/* One recorded outgoing message. `denied` marks an ASEND the fake refused. */
typedef struct
{
    uint64_t w[4];
    int asend;
    int denied;
} tx_t;

/* One queued receive: an input event (rc=2) or a call reply (rc=1). */
typedef struct
{
    long rc;
    uint64_t w[4];
} rx_t;

static tx_t tx[TX_MAX];
static int ntx;
static rx_t rx[RX_MAX];
static int nrx, rhead;

static int asend_fail;          /* upcoming ASENDs the fake refuses */
static int event_before_reply;  /* prepend one mouse event to the next reply */
static long self_tid = 7;
static uint64_t reply_script[8]; /* scripted call replies (word 0), in order */
static int nreply_script, ireply;

/* Declared before app.h so its inline bodies can call them; defined after the
 * include, where the GUI_* names exist. */
static long fake_send(unsigned long ep, const uint64_t *p, unsigned long n);
static long fake_asend(unsigned long ep, const uint64_t *p, unsigned long n);
static long fake_recv(unsigned long ep, uint64_t *buf, unsigned long cap,
                      unsigned long *sender, unsigned long *qube, unsigned long *ovf);
static long fake_self(void);

#define APP_SEND fake_send
#define APP_ASEND fake_asend
#define APP_RECV fake_recv
#define APP_SELF fake_self
#include "../apps/lib/app.h"

#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c))                                                                                  \
        {                                                                                          \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                            \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

static int rx_push(long rc, uint64_t w0, uint64_t w1)
{
    CHECK(nrx < RX_MAX);
    rx[nrx].rc = rc;
    rx[nrx].w[0] = w0;
    rx[nrx].w[1] = w1;
    rx[nrx].w[2] = 0;
    rx[nrx].w[3] = 0;
    nrx++;
    return 0;
}

/* An event with all four words the server would send (GUI_EV_SIZE packs the
 * granted client size into word 2). */
static int rx_push3(long rc, uint64_t w0, uint64_t w1, uint64_t w2)
{
    CHECK(nrx < RX_MAX);
    rx[nrx].rc = rc;
    rx[nrx].w[0] = w0;
    rx[nrx].w[1] = w1;
    rx[nrx].w[2] = w2;
    rx[nrx].w[3] = 0;
    nrx++;
    return 0;
}

static long fake_send(unsigned long ep, const uint64_t *p, unsigned long n)
{
    CHECK(ep == TEST_GUI_TID);
    CHECK(n == 4u);
    CHECK(ntx < TX_MAX);
    memcpy(tx[ntx].w, p, sizeof tx[ntx].w);
    tx[ntx].asend = 0;
    tx[ntx].denied = 0;
    ntx++;
    if (event_before_reply)
    {
        event_before_reply = 0;
        rx_push(2, GUI_EV_MOUSE_DOWN, 42u);
    }
    rx_push(1, ireply < nreply_script ? reply_script[ireply++] : 0, 0); /* the call reply */
    return 0;
}

static long fake_asend(unsigned long ep, const uint64_t *p, unsigned long n)
{
    long rc = 0;
    CHECK(ep == TEST_GUI_TID);
    CHECK(n == 4u);
    CHECK(ntx < TX_MAX);
    memcpy(tx[ntx].w, p, sizeof tx[ntx].w);
    tx[ntx].asend = 1;
    if (asend_fail > 0)
    {
        asend_fail--;
        rc = -1;
    }
    tx[ntx].denied = rc != 0;
    ntx++;
    return rc;
}

static long fake_recv(unsigned long ep, uint64_t *buf, unsigned long cap,
                      unsigned long *sender, unsigned long *qube, unsigned long *ovf)
{
    CHECK(ep == (unsigned long)self_tid);
    CHECK(cap >= 4u);
    if (rhead >= nrx)
    {
        printf("FAIL line %d: recv with no reply queued\n", __LINE__);
        return -1;
    }
    memcpy(buf, rx[rhead].w, sizeof rx[rhead].w);
    if (sender)
        *sender = TEST_GUI_TID;
    if (qube)
        *qube = 1;
    if (ovf)
        *ovf = 0;
    return rx[rhead++].rc;
}

static long fake_self(void)
{
    return self_tid;
}

static uint32_t tx_tag(int i)
{
    return (uint32_t)tx[i].w[0] & ~GUI_RPC_SILENT;
}

static int tx_silent(int i)
{
    return (tx[i].w[0] & GUI_RPC_SILENT) != 0;
}

static uint32_t tx_id(int i)
{
    return (uint32_t)(tx[i].w[0] >> 32);
}

static int count_tag(uint32_t tag)
{
    int i, n = 0;
    for (i = 0; i < ntx; i++) /* bound: TX_MAX */
        if (tx_tag(i) == tag)
            n++;
    return n;
}

int main(void)
{
    app_t a;
    int i, base;

    printf("=== app paint batching state machine ===\n");

    /* The batch is eight silent calls: the server queue is 32 slots and a
     * window repaint is many calls; the reply to DRAIN is the barrier. */
    CHECK(APP_BATCH == 8u);
    CHECK(APP_GUI_TID == TEST_GUI_TID);

    CHECK(app_connect(&a) == 0);
    CHECK(a.tid == (unsigned long)self_tid);
    CHECK(a.npen == 0u);
    CHECK(a.win == APP_NO_WIN);
    CHECK(ntx == 0);

    a.win = 42u;
    a.cw = 120u;
    a.ch = 80u;

    /* 1. Seven paints are one open batch: each goes out ASEND + SILENT and
     * nothing is presented or drained yet. */
    for (i = 0; i < 7; i++) /* bound: under APP_BATCH */
        app_paint(&a, GUI_RPC_FILL, a.win, (uint64_t)i, 0u, 0u);
    CHECK(ntx == 7);
    CHECK(a.npen == 7u);
    for (i = 0; i < ntx; i++) /* bound: TX_MAX */
    {
        CHECK(tx[i].asend);
        CHECK(tx_silent(i));
        CHECK(tx_tag(i) == GUI_RPC_FILL);
        CHECK(tx_id(i) == 42u);
    }
    CHECK(count_tag(GUI_RPC_COMPOSE) == 0);
    CHECK(count_tag(GUI_RPC_DRAIN) == 0);

    /* 2. The eighth paint fills the batch: DRAIN is sent as a blocking call
     * (not silent), its reply is consumed, and the counter resets. */
    app_paint(&a, GUI_RPC_FILL, a.win, 7u, 0u, 0u);
    CHECK(ntx == 9);
    CHECK(tx[7].asend && tx_silent(7));
    CHECK(!tx[8].asend);
    CHECK(tx_tag(8) == GUI_RPC_DRAIN);
    CHECK(!tx_silent(8));
    CHECK(a.npen == 0u);
    CHECK(rhead == nrx); /* the DRAIN reply was received */
    CHECK(count_tag(GUI_RPC_COMPOSE) == 0);

    /* 3. app_sync with no pending paints sends nothing. */
    base = ntx;
    app_sync(&a);
    CHECK(ntx == base);

    /* 4. app_sync presents exactly once, after every pending paint. */
    for (i = 0; i < 3; i++) /* bound: under APP_BATCH */
        app_paint(&a, GUI_RPC_WM_PAINT, a.win, (uint64_t)i, 1u, 2u);
    app_sync(&a);
    CHECK(ntx == base + 4);
    CHECK(a.npen == 0u);
    CHECK(tx[base].asend && tx_silent(base));
    CHECK(tx_tag(base + 3) == GUI_RPC_COMPOSE);
    CHECK(!tx_silent(base + 3));
    CHECK(tx_tag(base + 3) == GUI_RPC_COMPOSE);
    CHECK(count_tag(GUI_RPC_COMPOSE) == 1);
    CHECK(rhead == nrx);

    /* 5. A refused ASEND drains once and retries once. The retry is the
     * first paint of the next batch, so npen restarts at 1. */
    base = ntx;
    asend_fail = 1;
    app_paint(&a, GUI_RPC_FILL, a.win, 0u, 0u, 0u);
    CHECK(ntx == base + 3);
    CHECK(tx[base].asend && tx[base].denied);
    CHECK(!tx[base + 1].asend);
    CHECK(tx_tag(base + 1) == GUI_RPC_DRAIN);
    CHECK(tx[base + 2].asend && !tx[base + 2].denied && tx_silent(base + 2));
    CHECK(a.npen == 1u);
    CHECK(rhead == nrx);

    /* 6. Both attempts refused: still exactly one drain and one retry - the
     * library must not spin on a server that keeps refusing. */
    base = ntx;
    asend_fail = 2;
    app_paint(&a, GUI_RPC_FILL, a.win, 0u, 0u, 0u);
    CHECK(ntx == base + 3);
    CHECK(tx[base].asend && tx[base].denied);
    CHECK(tx_tag(base + 1) == GUI_RPC_DRAIN && !tx[base + 1].asend);
    CHECK(tx[base + 2].asend && tx[base + 2].denied);
    CHECK(a.npen == 1u);
    CHECK(rhead == nrx);

    /* 7. An input event that lands while a call waits is queued, and the
     * call still returns its own reply (app_sync sends COMPOSE and gets the
     * reply, not the event). */
    base = ntx;
    app_paint(&a, GUI_RPC_FILL, a.win, 0u, 0u, 0u); /* npen 1 -> 2 */
    event_before_reply = 1;
    app_sync(&a);
    CHECK(ntx == base + 2);
    CHECK(tx_tag(base + 1) == GUI_RPC_COMPOSE);
    CHECK(a.qn == 1u);
    CHECK(a.q[0].w[0] == GUI_EV_MOUSE_DOWN);
    CHECK(a.q[0].w[1] == 42u);
    CHECK(a.npen == 0u);
    CHECK(rhead == nrx); /* event and reply both consumed */

    /* 8. GUI_EV_SIZE is state, not input: the event still reaches the app
     * (it relayouts), but the library records the granted size first, so
     * every paint in the handler clips against the new client. A close is
     * still a drop, not a size change. */
    {
        app_event_t out;
        /* Section 7 left one mouse event in the ring; drain it first. */
        CHECK(app_poll(&a, &out) == 1);
        CHECK((uint32_t)out.w[0] == GUI_EV_MOUSE_DOWN);
        a.nwin = 1;
        a.wins[0].id = 42u;
        a.wins[0].cw = 120u;
        a.wins[0].ch = 80u;
        a.win = 42u;
        a.cw = 120u;
        a.ch = 80u;
        rx_push3(2, GUI_EV_SIZE, 42u, ((uint64_t)200u << 16) | 150u);
        CHECK(app_next_any(&a, &out) == 1);
        CHECK((uint32_t)out.w[0] == GUI_EV_SIZE);
        CHECK(out.w[2] == (((uint64_t)200u << 16) | 150u));
        CHECK(a.wins[0].cw == 200u && a.wins[0].ch == 150u);
        CHECK(a.cw == 200u && a.ch == 150u);
        CHECK(app_resize_window(&a, &out) == 0); /* already recorded */
        app_queue(&a, out.w);
        CHECK(app_poll(&a, &out) == 1);
        CHECK((uint32_t)out.w[0] == GUI_EV_SIZE && a.cw == 200u && a.ch == 150u);
        rx_push3(2, GUI_EV_SIZE, 43u, ((uint64_t)1u << 16) | 1u);
        CHECK(app_next_any(&a, &out) == 1); /* a foreign id is still delivered */
        CHECK(a.cw == 200u && a.ch == 150u); /* ... but cannot resize this app */
        rx_push(2, GUI_EV_CLOSE, 42u);
        CHECK(app_next_any(&a, &out) == 1);
        CHECK((uint32_t)out.w[0] == GUI_EV_CLOSE);
        CHECK(a.wins[0].id == APP_NO_WIN && a.win == APP_NO_WIN && a.closed == 1u);
        CHECK(a.cw == 0u && a.ch == 0u);
    }

    /* 9. Clipboard: SET chunks 16 bytes at a time with GUI_CLIP_MORE on
     * all but the last; GET loops on offset over 6-byte replies that pack
     * the total length into the top 16 bits. No window, no calls. */
    {
        int base = ntx;
        char buf[32];
        a.win = APP_NO_WIN;
        CHECK(app_clip_set(&a, "x") == -1);
        CHECK(app_clip_get(&a, buf, (uint32_t)sizeof(buf)) == -1);
        CHECK(ntx == base);
        a.win = 42u;
        CHECK(app_clip_set(&a, "0123456789ABCDEFGHIJ") == 0);
        CHECK(ntx == base + 2);
        CHECK(tx_tag(base) == GUI_RPC_CLIP_SET && tx_tag(base + 1) == GUI_RPC_CLIP_SET);
        CHECK(tx[base].w[0] == GUI_RPC_W0(GUI_RPC_CLIP_SET, 42u));
        CHECK(tx[base].w[1] == GUI_CLIP_MORE);
        CHECK(tx[base + 1].w[1] == 0u);
        /* chunk 0 lo word holds bytes 0..7 little-endian */
        CHECK((tx[base].w[2] & 0xFFu) == (uint64_t)(uint8_t)'0');
        CHECK(((tx[base].w[2] >> 56) & 0xFFu) == (uint64_t)(uint8_t)'7');
        CHECK((tx[base + 1].w[2] & 0xFFu) == (uint64_t)(uint8_t)'G');
        /* GET: three scripted replies for a 13-byte clipboard */
        reply_script[0] = ((uint64_t)13u << 48) | 0x353433323130ULL; /* "012345" */
        reply_script[1] = ((uint64_t)13u << 48) | 0x424139383736ULL; /* "6789AB" */
        reply_script[2] = ((uint64_t)13u << 48) | (uint64_t)(uint8_t)'C';
        nreply_script = 3;
        ireply = 0;
        CHECK(app_clip_get(&a, buf, (uint32_t)sizeof(buf)) == 13);
        CHECK(strcmp(buf, "0123456789ABC") == 0);
        CHECK(tx_tag(base + 2) == GUI_RPC_CLIP_GET);
        CHECK(tx[base + 2].w[1] == 0u && tx[base + 3].w[1] == 6u &&
              tx[base + 4].w[1] == 12u);
        /* Empty clipboard: total 0, one call, empty string. */
        reply_script[0] = 0;
        nreply_script = 1;
        ireply = 0;
        CHECK(app_clip_get(&a, buf, (uint32_t)sizeof(buf)) == 0);
        CHECK(buf[0] == '\0');
        nreply_script = 0;
        ireply = 0;
    }

    printf("PASS: app batching state machine (9 sections)\n");
    return 0;
}
