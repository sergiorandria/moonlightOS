/*
 * browser_status.h - tunnel status text formatting.
 *
 * Verbatim split from apps/browser/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares browser state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_BROWSER_STATUS_H
#define APPS_BROWSER_STATUS_H

static void br_status_text(char *buf, uint32_t cap)
{
    uint32_t n;
    if (br.status == 1u)
    {
        br_str_put(buf, cap, "Tunnel: fetching...");
        return;
    }
    if (br.status == 2u)
    {
        n = br_str_put(buf, cap, "Tunnel ok: ");
        if (n + 8u < cap)
        {
            n += ui_num_str((uint32_t)br.status_code, buf + n);
            buf[n] = '\0';
            n += br_str_put(buf + n, cap - n, " bytes");
        }
        return;
    }
    if (br.status == 3u)
    {
        n = br_str_put(buf, cap, "Tunnel error");
        if (br.status_code != 0u && n + 12u < cap)
        {
            n += br_str_put(buf + n, cap - n, " (stage ");
            n += ui_num_str((uint32_t)br.status_code, buf + n);
            buf[n] = '\0';
            if (br.err_rc != 0u)
            {
                n += br_str_put(buf + n, cap - n, ": ");
                n += br_str_put(buf + n, cap - n, br_err_reason(br.err_rc));
                buf[n] = '\0';
            }
            n += br_str_put(buf + n, cap - n, ")");
        }
        else if (br.status_code == 0u)
            (void)br_str_put(buf, cap, "Error page from the proxy");
        return;
    }
    (void)br_str_put(buf, cap, "Tunnel: 10.0.2.2:8088");
}

#endif /* APPS_BROWSER_STATUS_H */
