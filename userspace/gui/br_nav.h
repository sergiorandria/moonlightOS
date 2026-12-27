/*
 * br_nav.h - scrolling, line access, back stack and history.
 *
 * Verbatim split from browser.h; included only by that header. Not
 * standalone: shares document state and text helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_BR_NAV_H
#define GUI_BR_NAV_H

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

#endif /* GUI_BR_NAV_H */
