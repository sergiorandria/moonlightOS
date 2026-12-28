/*
 * app_file.h - file dialog, read and name RPC helpers plus window destroy.
 *
 * Verbatim split from app.h; included only by app.h in each app
 * single-TU build. Not standalone: shares app_t, protocol constants
 * and helpers defined by app.h and earlier unity headers.
 */
#ifndef APP_FILE_H
#define APP_FILE_H

/* Open the server's common file dialog (GUI_FDLG_OPEN/SAVE). The answer
 * arrives later as GUI_EV_FILEDLG; on GUI_FDLG_OK fetch the chosen path
 * with app_file_name(). 0 when the dialog opened, -1 when refused (a
 * modal is already up, or the app owns no window). */
static inline int app_file_dialog(app_t *a, uint32_t mode)
{
    uint64_t m[4];
    if (a->win == APP_NO_WIN)
        return -1;
    m[0] = GUI_RPC_W0(GUI_RPC_FILEDLG, a->win);
    m[1] = mode;
    m[2] = m[3] = 0;
    return app_call(a, m) == GUI_R_OK ? 0 : -1;
}

/* Ask the server to read a file's contents (GUI_RPC_FILE_READ chunks the
 * path; the server types `cat -x` at the prompt and captures the hex —
 * see gui/readback.h). The bytes arrive later as GUI_EV_FILEREAD, then
 * app_file_read_get() fetches them. 0 when the capture started. */
static inline int app_file_read(app_t *a, const char *path)
{
    uint32_t off = 0;
    if (a->win == APP_NO_WIN || !path || path[0] == '\0')
        return -1;
    for (;;) /* bound: path length */
    {
        uint64_t m[4], lo = 0, hi = 0;
        uint32_t i, n = 0;
        for (i = 0; i < 16u; i++) /* bound: 16 */
        {
            char c = path[off + i];
            if (c == '\0')
                break;
            n++;
            if (i < 8u)
                lo |= (uint64_t)(uint8_t)c << (8u * i);
            else
                hi |= (uint64_t)(uint8_t)c << (8u * (i - 8u));
        }
        m[0] = GUI_RPC_W0(GUI_RPC_FILE_READ, a->win);
        m[1] = path[off + n] != '\0' ? GUI_CLIP_MORE : 0u;
        m[2] = lo;
        m[3] = hi;
        if (app_call(a, m) < 0)
            return -1;
        off += n;
        if (path[off] == '\0')
            return 0;
    }
}

/* Fetch captured file bytes (binary-safe; same 6-byte packing as
 * app_clip_get). Returns the byte count copied, or -1 on error. */
static inline int app_file_read_get(app_t *a, uint8_t *buf, uint32_t cap)
{
    uint32_t off = 0, total = 0xFFFFFFFFu;
    if (a->win == APP_NO_WIN || !buf)
        return -1;
    for (;;) /* bound: GUI_FRD_MAX/6 calls */
    {
        uint64_t m[4];
        long r;
        uint64_t v;
        uint32_t i, n;
        m[0] = GUI_RPC_W0(GUI_RPC_FILE_READ_GET, a->win);
        m[1] = off;
        m[2] = m[3] = 0;
        r = app_call(a, m);
        if (r == APP_ERR)
            return -1;
        v = (uint64_t)r;
        total = (uint32_t)(v >> 48);
        n = total > off ? total - off : 0u;
        if (n > 6u)
            n = 6u;
        for (i = 0; i < n && off + i < cap; i++) /* bound: 6 */
            buf[off + i] = (uint8_t)((v >> (8u * i)) & 0xFFu);
        off += n;
        if (off >= total || n == 0u)
            break;
    }
    return (int)(off < cap ? off : cap);
}

/* Fetch the file dialog's chosen path (same packing as app_clip_get). */
static inline int app_file_name(app_t *a, char *buf, uint32_t cap)
{
    uint32_t off = 0, total = 0xFFFFFFFFu;
    if (a->win == APP_NO_WIN || !buf || cap == 0u)
        return -1;
    buf[0] = '\0';
    for (;;) /* bound: result/6 calls */
    {
        uint64_t m[4];
        long r;
        uint64_t v;
        uint32_t i, n;
        m[0] = GUI_RPC_W0(GUI_RPC_FILEDLG_GET, a->win);
        m[1] = off;
        m[2] = m[3] = 0;
        r = app_call(a, m);
        if (r == APP_ERR)
            return -1;
        v = (uint64_t)r;
        total = (uint32_t)(v >> 48);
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

/* Close this app's window on demand. The server answers with a close event
 * like a caption click; the app exits after app_live() reaches 0. */
static inline void app_destroy(app_t *a)
{
    uint64_t m[4];
    if (a->win == APP_NO_WIN)
        return;
    m[0] = GUI_RPC_W0(GUI_RPC_WM_DESTROY, a->win);
    m[1] = m[2] = m[3] = 0;
    (void)app_call(a, m);
    app_drop(a, a->win);
}

#endif /* APP_FILE_H */
