/* userspace/gui/browser.h - Browser document model and address bar.
 *
 * The Browser is a standalone app (apps/browser): its compartment owns the
 * pixels, the history and the page text, and the desktop keeps running while
 * it fetches. The model here is deliberately transport-free so the host
 * tests can drive every rule without QEMU: URL normalisation, the streaming
 * HTML-to-text stripper, greedy word wrap, scrolling and the Back stack.
 * The address bar doubles as the search box: a phrase with no dot in its
 * host part becomes a DuckDuckGo Lite query (BR_SEARCH_URL).
 *
 * The text page is a fixed buffer of BR_MAX_TEXT bytes. The stripper feeds
 * it one byte at a time (the transport decrypts a frame and calls br_feed
 * for each plaintext byte), collapses runs of whitespace, decodes the
 * handful of HTML entities a text page needs, and turns block tags into
 * line breaks. After the last byte br_wrap() builds the line table the
 * painter reads; nothing here allocates.
 *
 * Portable C99, stdint.h/stddef.h only. tests/test_browser.c covers the
 * parser, the wrapper, the history and every bound.
 */
#ifndef GUI_BROWSER_H
#define GUI_BROWSER_H

#include <stddef.h>
#include <stdint.h>

#define BR_MAX_URL 120
#define BR_MAX_TEXT 12288
#define BR_MAX_LINES 256
#define BR_COLS 48
#define BR_ROWS 15
#define BR_HIST 4

/* The start page is also the default address: it exercises the tunnel on
 * the first Enter (the host proxy serves it locally, so the demo works
 * even when the machine has no internet route). */
#define BR_HOME_URL "http://10.0.2.2:8088/"

/* Where a bare word or phrase goes. The address bar is a browser's one input,
 * so typing `moonlight os` must not become http://moonlightos (a DNS failure):
 * it becomes a search. The proxy fetches the engine over HTTPS, and the
 * results page prints each result's URL as text, which is how the user gets
 * an address to type (this browser has no clickable links). */
#define BR_SEARCH_URL "https://lite.duckduckgo.com/lite/?q="

typedef struct
{
    char url[BR_MAX_URL + 1];
    uint16_t url_len;

    char text[BR_MAX_TEXT + 1];
    uint16_t text_len;

    uint16_t line_start[BR_MAX_LINES];
    uint16_t line_len[BR_MAX_LINES];
    uint16_t nlines;
    uint16_t scroll;

    char hist[BR_HIST][BR_MAX_URL + 1];
    uint8_t hist_n;

    /* Streaming parser state. */
    uint8_t in_tag;
    uint8_t tag_close;
    uint8_t tag_len;
    char tag[8];
    uint8_t in_ent;
    uint8_t ent_len;
    char ent[12];
    uint8_t skip;       /* 1 inside <script>, 2 inside <style> */
    uint8_t pending_sp; /* a whitespace run is waiting for its word */
    uint8_t truncated;

    /* Status line: 0 idle, 1 fetching, 2 ok, 3 error. */
    uint8_t status;
    uint16_t status_code; /* bytes fetched, or the transport stage that failed */
    /* On status 3 from a connect failure, the net service's reason in word 1:
     * 1 no route, 2 SYN send failed, 3 timeout, 4 refused. 0 when the failure
     * was not a connect (the stage alone says where it broke). */
    uint16_t err_rc;
} br_state;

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

/* ---- text output ------------------------------------------------------- */

static void br_text_reset(br_state *s)
{
    s->text_len = 0;
    s->text[0] = '\0';
    s->nlines = 0;
    s->scroll = 0;
    s->truncated = 0;
    s->in_tag = s->tag_close = s->tag_len = 0;
    s->in_ent = s->ent_len = 0;
    s->skip = 0;
    s->pending_sp = 0;
    s->tag[0] = '\0';
    s->ent[0] = '\0';
}

static void br_out(br_state *s, char c)
{
    if (s->text_len >= BR_MAX_TEXT)
    {
        s->truncated = 1;
        return;
    }
    s->text[s->text_len++] = c;
    s->text[s->text_len] = '\0';
}

/* One visible space, but never at the start of the page or right after a
 * newline: HTML source indentation must not become leading blanks. */
static void br_space(br_state *s)
{
    if (s->text_len == 0u)
        return;
    if (s->text[s->text_len - 1u] == ' ' || s->text[s->text_len - 1u] == '\n')
        return;
    br_out(s, ' ');
}

static void br_newline(br_state *s)
{
    if (s->text_len == 0u)
        return;
    while (s->text_len > 0u && s->text[s->text_len - 1u] == ' ')
        s->text_len--;
    s->text[s->text_len] = '\0';
    if (s->text_len >= 2u && s->text[s->text_len - 1u] == '\n' &&
        s->text[s->text_len - 2u] == '\n')
        return; /* at most one blank line, however the source nests tags */
    br_out(s, '\n');
}

static void br_emit(br_state *s, char c)
{
    if (s->skip)
        return;
    if (s->pending_sp)
    {
        br_space(s);
        s->pending_sp = 0;
    }
    br_out(s, c);
}

/* Decode one collected entity. Unknown names are emitted literally so a
 * page cannot lose text just because it used an entity we do not know. */
static void br_entity(br_state *s)
{
    char out = 0;
    if (s->ent_len == 0u)
    {
        br_emit(s, '&');
        return;
    }
    if (s->ent[0] == '#')
    {
        unsigned long v = 0;
        uint8_t i = 1, hex = 0;
        if (s->ent[i] == 'x' || s->ent[i] == 'X')
        {
            hex = 1;
            i++;
        }
        for (; i < s->ent_len; i++) /* bound: ent_len <= 11 */
        {
            char c = s->ent[i];
            if (hex)
            {
                if (c >= '0' && c <= '9')
                    v = v * 16u + (unsigned long)(c - '0');
                else if (c >= 'a' && c <= 'f')
                    v = v * 16u + (unsigned long)(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F')
                    v = v * 16u + (unsigned long)(c - 'A' + 10);
                else
                    break;
            }
            else if (c >= '0' && c <= '9')
                v = v * 10u + (unsigned long)(c - '0');
            else
                break;
            if (v > 255u)
                v = 255u;
        }
        out = (v >= 32u && v <= 126u) ? (char)v : ' ';
    }
    else if (s->ent_len == 3 && s->ent[0] == 'a' && s->ent[1] == 'm' && s->ent[2] == 'p')
        out = '&';
    else if (s->ent_len == 2 && s->ent[0] == 'l' && s->ent[1] == 't')
        out = '<';
    else if (s->ent_len == 2 && s->ent[0] == 'g' && s->ent[1] == 't')
        out = '>';
    else if (s->ent_len == 4 && s->ent[0] == 'q' && s->ent[1] == 'u' &&
             s->ent[2] == 'o' && s->ent[3] == 't')
        out = '"';
    else if (s->ent_len == 4 && s->ent[0] == 'a' && s->ent[1] == 'p' &&
             s->ent[2] == 'o' && s->ent[3] == 's')
        out = '\'';
    else if (s->ent_len == 4 && s->ent[0] == 'n' && s->ent[1] == 'b' &&
             s->ent[2] == 's' && s->ent[3] == 'p')
        out = ' ';
    if (out)
        br_emit(s, out);
    else
    {
        br_emit(s, '&');
        for (uint8_t i = 0; i < s->ent_len; i++) /* bound: ent_len <= 11 */
            br_emit(s, s->ent[i]);
        br_emit(s, ';');
    }
}

/* Is `name` one of the block tags that starts a new visual line? */
static int br_block_tag(const char *name)
{
    static const char *const block[] = {
        "p", "br", "div", "li", "tr", "td", "th", "h1", "h2", "h3",
        "h4", "h5", "h6", "ul", "ol", "table", "blockquote", "pre",
        "header", "footer", "section", "article", "nav", "hr", "title"};
    for (unsigned i = 0; i < sizeof(block) / sizeof(block[0]); i++) /* bound: 25 */
        if (name[0] == block[i][0])
        {
            const char *a = name;
            const char *b = block[i];
            while (*a && *a == *b)
            {
                a++;
                b++;
            }
            if (*a == '\0' && *b == '\0')
                return 1;
        }
    return 0;
}

static void br_tag_done(br_state *s)
{
    s->tag[s->tag_len] = '\0';
    if (s->tag_len == 6u && s->tag[0] == 's' && s->tag[1] == 'c' &&
        s->tag[2] == 'r' && s->tag[3] == 'i' && s->tag[4] == 'p' &&
        s->tag[5] == 't')
    {
        if (s->tag_close)
        {
            if (s->skip == 1)
                s->skip = 0;
        }
        else
            s->skip = 1;
    }
    else if (s->tag_len == 5u && s->tag[0] == 's' && s->tag[1] == 't' &&
             s->tag[2] == 'y' && s->tag[3] == 'l' && s->tag[4] == 'e')
    {
        if (s->tag_close)
        {
            if (s->skip == 2)
                s->skip = 0;
        }
        else
            s->skip = 2;
    }
    else if (!s->skip && !s->tag_close && br_block_tag(s->tag))
        br_newline(s);
    s->in_tag = 0;
    s->tag_close = 0;
    s->tag_len = 0;
}

/* Feed one HTML byte. The transport calls this per decrypted byte, so a
 * response never needs a second page-sized buffer. */
static void br_feed(br_state *s, uint8_t b)
{
    char c = (char)b;

    if (s->in_tag)
    {
        if (c == '>')
        {
            br_tag_done(s);
            return;
        }
        if (s->tag_len == 0u && c == '/')
        {
            s->tag_close = 1;
            return;
        }
        if (s->tag_len == 0u && (c == '!' || c == '?'))
            return; /* comment/doctype: swallow to the '>' */
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (s->tag_len < 7u && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
            s->tag[s->tag_len++] = c;
        return;
    }

    if (s->in_ent)
    {
        if (c == ';')
        {
            br_entity(s);
            s->in_ent = 0;
            s->ent_len = 0;
            return;
        }
        if (s->ent_len < 11u && ((c >= '0' && c <= '9') ||
                                 (c >= 'a' && c <= 'z') ||
                                 (c >= 'A' && c <= 'Z') || c == '#'))
        {
            s->ent[s->ent_len++] = c;
            return;
        }
        /* Not an entity after all: flush it literally and reprocess. */
        br_emit(s, '&');
        for (uint8_t i = 0; i < s->ent_len; i++) /* bound: ent_len <= 11 */
            br_emit(s, s->ent[i]);
        s->in_ent = 0;
        s->ent_len = 0;
    }

    if (c == '<')
    {
        s->in_tag = 1;
        s->tag_close = 0;
        s->tag_len = 0;
        return;
    }
    if (c == '&')
    {
        s->in_ent = 1;
        s->ent_len = 0;
        return;
    }
    if (c == '\n' || c == '\r' || c == '\t' || c == ' ')
    {
        s->pending_sp = 1;
        return;
    }
    if (b >= 32u && b <= 126u)
        br_emit(s, c);
    /* Other bytes (UTF-8 continuation, control codes) are dropped: this
     * page uses the 8-bit UI font and inventing glyphs would be worse than
     * omitting them. */
}

/* Finish the stream: flush a dangling entity, then build the line table. */
static void br_finish(br_state *s);

/* ---- greedy word wrap -------------------------------------------------- */

static void br_add_line(br_state *s, uint16_t start, uint16_t len)
{
    if (s->nlines >= BR_MAX_LINES)
        return;
    while (len > 0u && s->text[start + len - 1u] == ' ')
        len--;
    s->line_start[s->nlines] = start;
    s->line_len[s->nlines] = len;
    s->nlines++;
}

static void br_wrap(br_state *s)
{
    uint16_t pos = 0;
    s->nlines = 0;
    while (pos < s->text_len && s->nlines < BR_MAX_LINES)
    {
        uint16_t i = pos, line_end, last_space = 0;
        int have_space = 0;

        if (s->text[pos] == '\n')
        {
            br_add_line(s, pos, 0);
            pos++;
            continue;
        }
        while (i < s->text_len && (uint16_t)(i - pos) < BR_COLS && s->text[i] != '\n')
        {
            if (s->text[i] == ' ')
            {
                last_space = i;
                have_space = 1;
            }
            i++;
        }
        if (i >= s->text_len || s->text[i] == '\n' || (uint16_t)(i - pos) < BR_COLS)
            line_end = i;
        else if (have_space && last_space > pos)
            line_end = last_space;
        else
            line_end = (uint16_t)(pos + BR_COLS);
        if (line_end <= pos)
            line_end = (uint16_t)(pos + 1u);
        br_add_line(s, pos, (uint16_t)(line_end - pos));
        pos = line_end;
        if (pos < s->text_len && s->text[pos] == ' ')
            pos++;
        if (pos < s->text_len && s->text[pos] == '\n')
            pos++;
    }
}

static void br_finish(br_state *s)
{
    if (s->in_ent)
    {
        br_emit(s, '&');
        for (uint8_t i = 0; i < s->ent_len; i++) /* bound: ent_len <= 11 */
            br_emit(s, s->ent[i]);
        s->in_ent = 0;
        s->ent_len = 0;
    }
    br_wrap(s);
}

/* ---- fighting the page ------------------------------------------------ */

static void br_scroll_by(br_state *s, int delta)
{
    int max = (int)s->nlines - (int)BR_ROWS;
    int v = (int)s->scroll + delta;
    if (max < 0)
        max = 0;
    if (v < 0)
        v = 0;
    if (v > max)
        v = max;
    s->scroll = (uint16_t)v;
}

/* Row `r` of the visible page, or NULL past the end. */
static const char *br_line(const br_state *s, uint16_t r)
{
    uint16_t i = (uint16_t)(s->scroll + r);
    if (i >= s->nlines)
        return NULL;
    return &s->text[s->line_start[i]];
}

static uint16_t br_line_len(const br_state *s, uint16_t r)
{
    uint16_t i = (uint16_t)(s->scroll + r);
    if (i >= s->nlines)
        return 0;
    return s->line_len[i];
}

/* Return 1 when there is a page to go back to. */
static int br_back(br_state *s)
{
    if (s->hist_n == 0u)
        return 0;
    s->hist_n--;
    br_url_set(s, s->hist[s->hist_n]);
    s->hist[s->hist_n][0] = '\0';
    return 1;
}

static void br_hist_push(br_state *s, const char *url)
{
    uint8_t i;
    if (!url || !url[0])
        return;
    if (s->hist_n > 0u && s->hist[s->hist_n - 1u][0] != '\0')
    {
        const char *prev = s->hist[s->hist_n - 1u];
        uint8_t k = 0;
        while (prev[k] && url[k] && prev[k] == url[k]) /* bound: BR_MAX_URL */
            k++;
        if (prev[k] == '\0' && url[k] == '\0')
            return; /* reloading the same page is not a history entry */
    }
    if (s->hist_n >= BR_HIST)
    {
        for (i = 1; i < BR_HIST; i++) /* bound: BR_HIST */
            for (uint8_t j = 0; j <= BR_MAX_URL; j++)
                s->hist[i - 1u][j] = s->hist[i][j];
        s->hist_n = BR_HIST - 1u;
    }
    br_copy_url(url, s->hist[s->hist_n], sizeof(s->hist[0]));
    if (s->hist[s->hist_n][0] != '\0')
        s->hist_n++;
}

/* A short, dependency-free error/status page. */
static void br_text_line(br_state *s, const char *p)
{
    while (p && *p) /* bound: caller's NUL-terminated literal */
        br_out(s, *p++);
}

static void br_message(br_state *s, const char *title, const char *body)
{
    br_text_reset(s);
    br_text_line(s, title);
    br_newline(s);
    br_newline(s);
    br_text_line(s, body);
    br_finish(s);
}

/* The page a fresh Browser shows. Kept as plain text (not HTML) so it is
 * also a readable stand-in when the proxy is not running. */
static void br_start_page(br_state *s)
{
    static const char *const lines[] = {
        "MoonlightOS Browser",
        "",
        "This window speaks to a small proxy on the host over an encrypted",
        "tunnel. Type an address and press Enter: the guest encrypts the",
        "request with ChaCha20-Poly1305, the host decrypts it, fetches the",
        "page, and encrypts the answer back. The guest has no TLS stack;",
        "the proxy owns HTTPS. See docs/ARCHITECTURE.md.",
        "",
        "The default address is the proxy's own home page:",
        "http://10.0.2.2:8088/",
        "",
        "Try a real site:",
        "http://example.com/",
        "",
        "Words instead of an address search (DuckDuckGo Lite), so",
        "typing moonlight os opens the results, not a DNS failure.",
        "",
        "Keys: Enter fetch, Backspace edit, Up/Down scroll,",
        "Back button returns to the previous address."};
    br_text_reset(s);
    for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) /* bound: 19 */
    {
        br_text_line(s, lines[i]);
        if (i + 1u < sizeof(lines) / sizeof(lines[0]))
            br_newline(s);
    }
    br_finish(s);
}

static void br_init(br_state *s)
{
    s->hist_n = 0;
    for (uint8_t i = 0; i < BR_HIST; i++) /* bound: BR_HIST */
        s->hist[i][0] = '\0';
    s->status = 0;
    s->status_code = 0;
    s->err_rc = 0;
    br_url_set(s, "");
    br_start_page(s);
}

#endif /* GUI_BROWSER_H */
