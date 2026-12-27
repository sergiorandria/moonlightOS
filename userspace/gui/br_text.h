/*
 * br_text.h - text buffer reset, emit, spacing and entity decoding.
 *
 * Verbatim split from browser.h; included only by that header. Not
 * standalone: shares document state and text helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_BR_TEXT_H
#define GUI_BR_TEXT_H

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

#endif /* GUI_BR_TEXT_H */
