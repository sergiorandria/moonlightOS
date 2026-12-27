/*
 * br_url.h - URL validation, search, normalisation and address editing.
 *
 * Verbatim split from browser.h; included only by that header. Not
 * standalone: shares document state and text helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_BR_URL_H
#define GUI_BR_URL_H

/* Short label for err_rc, for the status strip. */
static const char *br_err_reason(uint16_t rc)
{
    if (rc == 4u)
        return "refused";
    if (rc == 3u)
        return "timeout";
    if (rc == 1u)
        return "no route";
    if (rc == 2u)
        return "send failed";
    return "";
}

/* Printable ASCII, space included: a search phrase needs its blanks. */
static inline int br_url_ok_char(char c)
{
    return c >= 32 && c <= 126;
}

/* Copy at most cap-1 bytes of `s` as an address: printable ASCII, but no
 * spaces. The address bar accepts a space so a phrase can be typed, and a
 * URL never contains one (a phrase goes through br_query_text instead). */
static void br_copy_url(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    while (s && *s && n + 1u < cap) /* bound: cap */
    {
        char c = *s++;
        if (c != ' ' && br_url_ok_char(c))
            out[n++] = c;
    }
    out[n] = '\0';
}

/* 1 when the text looks like a host: a dot in the part before the first '/'.
 * A scheme is recognised before this is called, so it is not tested here. A
 * bare word is a search, which is what every other browser does with it. */
static int br_is_host(const char *s)
{
    size_t i;
    for (i = 0; s[i] != '\0' && s[i] != '/'; i++) /* bound: BR_MAX_URL */
    {
        if (s[i] == '.')
            return 1;
    }
    return 0;
}

/* Copy a search phrase: printable ASCII, blanks kept, trailing blanks
 * trimmed. (br_copy_url drops spaces, which is right for an address and
 * wrong for `moonlight os`.) Returns the copied length. */
static size_t br_query_text(const char *in, char *out, size_t cap)
{
    size_t n = 0;
    if (!out || cap == 0u)
        return 0;
    while (in && in[n] != '\0' && n + 1u < cap) /* bound: cap */
    {
        char c = in[n];
        if (!br_url_ok_char(c))
            break;
        out[n] = c;
        n++;
    }
    while (n > 0u && out[n - 1u] == ' ')
        n--;
    out[n] = '\0';
    return n;
}

/* Percent-encode the phrase into the search URL. Space is '+', the
 * unreserved set is copied, everything else is %XX. Truncation stops on a
 * whole escape, so a clipped query is still a valid URL. */
static uint16_t br_search_url(const char *q, char *out, size_t cap)
{
    size_t n = 0, i;
    if (!out || cap == 0u)
        return 0;
    out[0] = '\0';
    if (cap < sizeof(BR_SEARCH_URL))
        return 0;
    for (i = 0; BR_SEARCH_URL[i] != '\0'; i++) /* bound: sizeof(BR_SEARCH_URL) */
        out[n++] = BR_SEARCH_URL[i];
    out[n] = '\0';
    for (i = 0; q[i] != '\0' && n + 1u < cap; i++) /* bound: BR_MAX_URL */
    {
        unsigned char c = (unsigned char)q[i];
        if (c == ' ')
            out[n++] = '+';
        else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
                 c == '_' || c == '.' || c == '~')
            out[n++] = (char)c;
        else
        {
            static const char hex[] = "0123456789ABCDEF";
            if (n + 3u >= cap)
                break;
            out[n++] = '%';
            out[n++] = hex[c >> 4];
            out[n++] = hex[c & 0x0Fu];
        }
        out[n] = '\0';
    }
    return (uint16_t)n;
}

/* Normalise what the user typed into a URL the proxy can parse:
 *  - trim/skip whitespace;
 *  - an empty box means the start page;
 *  - a scheme is kept as typed (the proxy accepts http and https);
 *  - text with no scheme but a host shape gets http://;
 *  - anything else is a search phrase (see BR_SEARCH_URL).
 * `in` and `out` may be the same buffer (the address bar normalises itself
 * in place), so the input is copied before `out` is touched.
 * Returns the stored length, or 0 when it could not fit. */
static uint16_t br_normalize(const char *in, char *out, size_t cap)
{
    char tmp[BR_MAX_URL + 1];
    char q[BR_MAX_URL + 1];
    size_t n = 0, i;
    int has_scheme = 0;

    if (!out || cap < 9u)
        return 0;
    if (!in)
        in = "";
    while (*in == ' ' || *in == '\t' || *in == '\r' || *in == '\n')
        in++;
    /* Copy the input before touching `out`: br_url_set() normalises the
     * address box in place, so `in` and `out` are the same buffer there.
     * Clearing out[0] first wiped the typed text and silently resolved
     * every address (and search) to the start page. */
    br_copy_url(in, tmp, sizeof(tmp));
    (void)br_query_text(in, q, sizeof(q));
    out[0] = '\0';
    if (tmp[0] == '\0')
        br_copy_url(BR_HOME_URL, out, cap);
    else
    {
        for (i = 0; tmp[i] != '\0'; i++) /* bound: BR_MAX_URL */
        {
            if (tmp[i] == ':' && tmp[i + 1u] == '/' && tmp[i + 2u] == '/')
            {
                has_scheme = 1;
                break;
            }
        }
        if (has_scheme)
            br_copy_url(tmp, out, cap);
        else if (br_is_host(tmp))
        {
            br_copy_url("http://", out, cap);
            n = 7u;
            br_copy_url(tmp, out + n, cap - n);
        }
        else if (q[0] == '\0')
            br_copy_url(BR_HOME_URL, out, cap);
        else
            return br_search_url(q, out, cap);
    }
    for (n = 0; out[n] != '\0'; n++) /* bound: BR_MAX_URL */
        ;
    if (n > (size_t)BR_MAX_URL)
        n = BR_MAX_URL;
    return (uint16_t)n;
}

static void br_url_set(br_state *s, const char *url)
{
    uint16_t n = br_normalize(url, s->url, sizeof(s->url));
    s->url_len = n;
}

static int br_url_insert(br_state *s, char c)
{
    if (!br_url_ok_char(c) || s->url_len >= BR_MAX_URL)
        return 0;
    s->url[s->url_len++] = c;
    s->url[s->url_len] = '\0';
    return 1;
}

static int br_url_backspace(br_state *s)
{
    if (s->url_len == 0u)
        return 0;
    s->url[--s->url_len] = '\0';
    return 1;
}

static inline void br_url_clear(br_state *s)
{
    s->url_len = 0;
    s->url[0] = '\0';
}

#endif /* GUI_BR_URL_H */
