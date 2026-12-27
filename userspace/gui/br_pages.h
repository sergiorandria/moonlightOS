/*
 * br_pages.h - status pages, start page and initialisation.
 *
 * Verbatim split from browser.h; included only by that header. Not
 * standalone: shares document state and text helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_BR_PAGES_H
#define GUI_BR_PAGES_H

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

#endif /* GUI_BR_PAGES_H */
