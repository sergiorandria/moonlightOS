/*
 * app_msgbox.h - common message box RPC helper.
 *
 * Verbatim split from app.h; included only by app.h in each app
 * single-TU build. Not standalone: shares app_t, protocol constants
 * and helpers defined by app.h and earlier unity headers.
 */
#ifndef APP_MSGBOX_H
#define APP_MSGBOX_H

/* ---- common message box ------------------------------------------------ *
 * The text travels in 16-byte chunks; GUI_MSG_MORE marks every chunk but the
 * last, and the last call opens the server-owned modal. The app keeps
 * running and receives GUI_EV_MBOX with the result. Returns 0 when the box
 * was opened, -1 on a short write. */
static inline int app_message(app_t *a, const char *text, int question)
{
    uint32_t off = 0;
    if (a->win == APP_NO_WIN)
        return -1;
    for (;;) /* bound: CHROME_MBOX_TEXT_MAX bytes */
    {
        uint64_t m[4], lo = 0, hi = 0;
        uint32_t i, n = 0;
        for (i = 0; i < 16u; i++) /* bound: 16 */
        {
            char c = text[off + i];
            if (c == '\0')
                break;
            n++;
            if (i < 8u)
                lo |= (uint64_t)(uint8_t)c << (8u * i);
            else
                hi |= (uint64_t)(uint8_t)c << (8u * (i - 8u));
            if (off + i >= (uint32_t)CHROME_MBOX_TEXT_MAX)
                break;
        }
        m[0] = GUI_RPC_W0(GUI_RPC_WM_MSG, a->win);
        m[1] = (question ? GUI_MSG_QUESTION : 0u) |
               ((uint32_t)(off + n) < (uint32_t)CHROME_MBOX_TEXT_MAX &&
                        text[off + n] != '\0'
                    ? GUI_MSG_MORE
                    : 0u);
        m[2] = lo;
        m[3] = hi;
        if (app_call(a, m) < 0)
            return -1;
        off += n;
        if (text[off] == '\0' || off >= (uint32_t)CHROME_MBOX_TEXT_MAX)
            return 0;
    }
}

#endif /* APP_MSGBOX_H */
