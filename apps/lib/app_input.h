/*
 * app_input.h - event loop helpers and event decoders.
 *
 * Verbatim split from app.h; included only by app.h in each app
 * single-TU build. Not standalone: shares app_t, protocol constants
 * and helpers defined by app.h and earlier unity headers.
 */
#ifndef APP_INPUT_H
#define APP_INPUT_H

/* ---- input ------------------------------------------------------------- */

/* Next event, close included. Blocks when the queue is empty. A GUI_EV_CLOSE
 * event is delivered to the caller (after the window is forgotten), so an
 * app with two windows can keep running for the other one; a close that is
 * not for a window this app owns is dropped. */
static inline int app_next_any(app_t *a, app_event_t *out)
{
    for (;;) /* bound: blocks until an event or close */
    {
        if (a->qn > 0u)
        {
            *out = a->q[a->head];
            a->head = (uint8_t)((a->head + 1u) % APP_EVQ);
            a->qn--;
            if ((uint32_t)out->w[0] == GUI_EV_CLOSE)
                app_drop(a, (uint32_t)out->w[1]);
            else if ((uint32_t)out->w[0] == GUI_EV_SIZE)
                (void)app_resize_window(a, out);
            return 1;
        }
        {
            uint64_t in[4];
            unsigned long sender = 0;
            long rc = APP_RECV(a->tid, in, 4u, &sender, 0, 0);
            if (rc <= 0)
                return 0;
            if (sender != APP_GUI_TID || !app_is_event(in, rc))
                continue; /* stray reply from a call that already returned */
            if ((uint32_t)in[0] == GUI_EV_CLOSE && app_win_of(a, (uint32_t)in[1]) == 0)
                continue; /* another app's window, or one already dropped */
            if ((uint32_t)in[0] == GUI_EV_CLOSE)
                app_drop(a, (uint32_t)in[1]);
            out->w[0] = in[0];
            out->w[1] = in[1];
            out->w[2] = in[2];
            out->w[3] = in[3];
            if ((uint32_t)out->w[0] == GUI_EV_SIZE)
                (void)app_resize_window(a, out);
            return 1;
        }
    }
}

/* One-window contract, kept for the apps that own a single window: an event,
 * or 0 when the server closed the window and the app should exit. */
static inline int app_next(app_t *a, app_event_t *out)
{
    if (!app_next_any(a, out))
        return 0;
    if ((uint32_t)out->w[0] == GUI_EV_CLOSE)
        return 0;
    return 1;
}

/* Non-blocking dequeue for apps that poll between paints. */
static inline int app_poll(app_t *a, app_event_t *out)
{
    if (a->qn == 0u)
        return 0;
    *out = a->q[a->head];
    a->head = (uint8_t)((a->head + 1u) % APP_EVQ);
    a->qn--;
    if ((uint32_t)out->w[0] == GUI_EV_SIZE)
        (void)app_resize_window(a, out);
    return 1;
}

/* Event decoders: x/y are client-local, button is 1 (left) or 2 (right). */
static inline uint32_t app_ev_x(const app_event_t *e)
{
    return (uint32_t)(e->w[2] >> 16);
}
static inline uint32_t app_ev_y(const app_event_t *e)
{
    return (uint32_t)(e->w[2] & 0xFFFFu);
}
static inline uint32_t app_ev_button(const app_event_t *e)
{
    return (uint32_t)e->w[3] & 0xFFFFu;
}

#endif /* APP_INPUT_H */
