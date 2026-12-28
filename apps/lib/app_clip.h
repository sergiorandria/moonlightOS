/*
 * app_clip.h - clipboard get and set RPC helpers.
 *
 * Verbatim split from app.h; included only by app.h in each app
 * single-TU build. Not standalone: shares app_t, protocol constants
 * and helpers defined by app.h and earlier unity headers.
 */
#ifndef APP_CLIP_H
#define APP_CLIP_H

/* Put text on the server's clipboard (GUI_RPC_CLIP_SET chunks, the
 * WM_MSG shape). 0 on success, -1 when the app owns no window or a chunk
 * was refused. Text past GUI_CLIP_MAX is truncated by the server. */
static inline int app_clip_set(app_t *a, const char *text)
{
    uint32_t off = 0;
    if (a->win == APP_NO_WIN || !text)
        return -1;
    for (;;) /* bound: GUI_CLIP_MAX bytes */
    {
        uint64_t m[4], lo = 0, hi = 0;
        uint32_t i, n = 0;
        for (i = 0; i < 16u; i++) /* bound: 16 */
        {
            char c = text[off + i];
            if (c == '\0' || off + i >= (uint32_t)GUI_CLIP_MAX)
                break;
            n++;
            if (i < 8u)
                lo |= (uint64_t)(uint8_t)c << (8u * i);
            else
                hi |= (uint64_t)(uint8_t)c << (8u * (i - 8u));
        }
        m[0] = GUI_RPC_W0(GUI_RPC_CLIP_SET, a->win);
        m[1] = ((uint32_t)(off + n) < (uint32_t)GUI_CLIP_MAX && text[off + n] != '\0' &&
                off + n < (uint32_t)GUI_CLIP_MAX)
                   ? GUI_CLIP_MORE
                   : 0u;
        m[2] = lo;
        m[3] = hi;
        if (app_call(a, m) < 0)
            return -1;
        off += n;
        if (text[off] == '\0' || off >= (uint32_t)GUI_CLIP_MAX)
            return 0;
    }
}

/* Fetch the clipboard into buf (NUL-terminated, at most cap-1 bytes).
 * Returns the number of bytes copied, or -1 on transport error. The reply
 * packs the total length in its top 16 bits over 6 bytes of text, so this
 * loops on offset until the copy is whole. */
static inline int app_clip_get(app_t *a, char *buf, uint32_t cap)
{
    uint32_t off = 0, total = 0xFFFFFFFFu;
    if (a->win == APP_NO_WIN || !buf || cap == 0u)
        return -1;
    buf[0] = '\0';
    for (;;) /* bound: GUI_CLIP_MAX/6 calls */
    {
        uint64_t m[4];
        long r;
        uint64_t v;
        uint32_t i, n;
        m[0] = GUI_RPC_W0(GUI_RPC_CLIP_GET, a->win);
        m[1] = off;
        m[2] = m[3] = 0;
        r = app_call(a, m);
        if (r == APP_ERR)
            return -1;
        v = (uint64_t)r;
        total = (uint32_t)(v >> 48);
        if (total > (uint32_t)GUI_CLIP_MAX)
            total = (uint32_t)GUI_CLIP_MAX;
        n = total > off ? total - off : 0u;
        if (n > 6u)
            n = 6u;
        for (i = 0; i < n && off + i + 1u < cap; i++) /* bound: 6 */
            buf[off + i] = (char)((v >> (8u * i)) & 0xFFu);
        off += n;
        if (off >= total || n == 0u)
            break;
    }
    buf[off < cap ? off : cap - 1u] = '\0';
    return (int)(off < cap ? off : cap - 1u);
}

#endif /* APP_CLIP_H */
