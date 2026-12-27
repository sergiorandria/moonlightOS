/*
 * br_html.h - block tags, tag state and streaming HTML feed.
 *
 * Verbatim split from browser.h; included only by that header. Not
 * standalone: shares document state and text helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_BR_HTML_H
#define GUI_BR_HTML_H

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

#endif /* GUI_BR_HTML_H */
