/*
 * br_wrap.h - greedy word wrap and stream finish.
 *
 * Verbatim split from browser.h; included only by that header. Not
 * standalone: shares document state and text helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_BR_WRAP_H
#define GUI_BR_WRAP_H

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

#endif /* GUI_BR_WRAP_H */
