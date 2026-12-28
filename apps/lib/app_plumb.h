/*
 * app_plumb.h - event queue, RPC call, paint batching and sync plumbing.
 *
 * Verbatim split from app.h; included only by app.h in each app
 * single-TU build. Not standalone: shares app_t, protocol constants
 * and helpers defined by app.h and earlier unity headers.
 */
#ifndef APP_PLUMB_H
#define APP_PLUMB_H

/* ---- plumbing ---------------------------------------------------------- */

static inline void app_queue(app_t *a, const uint64_t *in)
{
    uint32_t slot;
    if (a->qn >= (uint8_t)APP_EVQ)
        return; /* drop the newest: the app was too slow, not the server */
    slot = (uint32_t)(a->head + a->qn) % APP_EVQ;
    a->q[slot].w[0] = in[0];
    a->q[slot].w[1] = in[1];
    a->q[slot].w[2] = in[2];
    a->q[slot].w[3] = in[3];
    a->qn++;
}

static inline int app_is_event(const uint64_t *w, long nwords)
{
    return nwords > 1 && (uint32_t)w[0] >= GUI_EV_MOUSE_DOWN;
}

/* One blocking request/reply call. Events that arrive while waiting are
 * queued, so app_poll() still sees input that landed between paints. */
static inline long app_call(app_t *a, const uint64_t *m)
{
    uint64_t in[4];
    unsigned long sender = 0;

    if (APP_SEND(APP_GUI_TID, m, 4u) < 0)
        return APP_ERR;
    for (;;) /* bound: one reply; events are queued and the loop continues */
    {
        long rc = APP_RECV(a->tid, in, 4u, &sender, 0, 0);
        if (rc <= 0)
            return APP_ERR;
        if (sender != APP_GUI_TID)
            continue;
        if (app_is_event(in, rc))
        {
            app_queue(a, in);
            continue;
        }
        return (long)in[0];
    }
}

/* Drain the paints sent so far WITHOUT presenting them. The reply orders
 * every earlier fill, so the ASEND queue can be refilled, while the frame
 * stays deferred: a full repaint is one presented frame at app_sync, not
 * one per APP_BATCH calls (which is what made a repaint flicker). */
static inline void app_drain(app_t *a)
{
    uint64_t m[4];
    m[0] = GUI_RPC_W0(GUI_RPC_DRAIN, 0);
    m[1] = m[2] = m[3] = 0;
    (void)app_call(a, m);
    a->npen = 0;
}

/* A paint call with no reply. ASEND never blocks; if the server's queue is
 * momentarily full, drain first (a barrier without a present) and retry
 * once. */
static inline void app_paint(app_t *a, uint32_t tag, uint32_t id, uint64_t w1, uint64_t w2, uint64_t w3)
{
    uint64_t m[4];
    m[0] = GUI_RPC_W0(tag | GUI_RPC_SILENT, id);
    m[1] = w1;
    m[2] = w2;
    m[3] = w3;
    if (APP_ASEND(APP_GUI_TID, m, 4u) < 0)
    {
        app_drain(a);
        (void)APP_ASEND(APP_GUI_TID, m, 4u);
    }
    if (++a->npen >= (uint8_t)APP_BATCH)
        app_drain(a);
}

/* End the frame: the COMPOSE reply means every earlier paint is visible.
 * This is the ONE call per repaint that presents, so it must come after all
 * of a window's fills and before waiting for input. */
static inline void app_sync(app_t *a)
{
    uint64_t m[4];
    if (a->npen == 0)
        return;
    m[0] = GUI_RPC_W0(GUI_RPC_COMPOSE, 0);
    m[1] = m[2] = m[3] = 0;
    (void)app_call(a, m);
    a->npen = 0;
}

#endif /* APP_PLUMB_H */
