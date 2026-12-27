/*
 * menu_wire.h - packed wire records, label words and record store.
 *
 * Verbatim split from menu.h; included only by that header. Not
 * standalone: shares menu types and constants defined in earlier
 * unity headers.
 */
#ifndef GUI_MENU_WIRE_H
#define GUI_MENU_WIRE_H

/* ---- wire record ------------------------------------------------------- *
 * w1 packs the whole record: kind (2 bits), bar (3), item index (5),
 * command id (16) and flags (2). The label rides in w2/w3 as 16 NUL-padded
 * bytes. One record per call keeps every request inside V2_MSG_MAX. */
static inline uint32_t menu_w1(uint32_t kind, uint32_t bar, uint32_t item, uint32_t cmd,
                               uint32_t flags)
{
    return (kind & 0x3u) | ((bar & 0x7u) << 2) | ((item & 0x1Fu) << 5) |
           ((cmd & 0xFFFFu) << 10) | ((flags & 0x3u) << 26);
}

static inline uint32_t menu_w1_kind(uint32_t w1)
{
    return w1 & 0x3u;
}

static inline uint32_t menu_w1_bar(uint32_t w1)
{
    return (w1 >> 2) & 0x7u;
}

static inline uint32_t menu_w1_item(uint32_t w1)
{
    return (w1 >> 5) & 0x1Fu;
}

static inline uint32_t menu_w1_cmd(uint32_t w1)
{
    return (w1 >> 10) & 0xFFFFu;
}

static inline uint32_t menu_w1_flags(uint32_t w1)
{
    return (w1 >> 26) & 0x3u;
}

/* Eight label bytes as one word: half 0 carries bytes 0..7, half 1 the
 * rest. The client packs with this and the server unpacks with it. Copy
 * through a bounded buffer first so a short label never reads past its
 * own NUL ("&File" must yield zero for the second word). */
static inline uint64_t menu_label_word(const char *s, uint32_t half)
{
    uint64_t v = 0;
    char buf[MENU_LABEL];
    uint32_t base = half * 8u, i;

    menu_label_copy(buf, s);
    for (i = 0; i < 8u; i++) /* bound: 8 */
    {
        uint32_t k = base + i;
        v |= (uint64_t)(uint8_t)buf[k] << (8u * i);
    }
    return v;
}

/* Apply one wire record. Returns 0 when accepted, -1 when the indexes are
 * out of range. Records may arrive bar-first (the app's normal order) or
 * item-first: counts grow to cover whatever the record names. */
static inline int menu_store(menu_t *m, uint32_t w1, uint64_t lo, uint64_t hi)
{
    uint32_t kind = menu_w1_kind(w1);
    uint32_t bar = menu_w1_bar(w1);
    uint32_t item = menu_w1_item(w1);
    char label[MENU_LABEL];
    uint32_t i;

    if (kind > (uint32_t)MENU_KIND_MAX || bar >= (uint32_t)MENU_BARS)
        return -1;
    for (i = 0; i < (uint32_t)MENU_LABEL; i++) /* bound: MENU_LABEL */
    {
        uint32_t k = i & 7u;
        uint64_t w = i < 8u ? lo : hi;
        label[i] = (char)((w >> (8u * k)) & 0xFFu);
    }
    label[MENU_LABEL - 1u] = '\0';

    if (kind == (uint32_t)MENU_KIND_BAR)
    {
        menu_label_copy(m->bar[bar].label, label);
        if (m->nbars < bar + 1u)
            m->nbars = (uint8_t)(bar + 1u);
        return 0;
    }
    if (item >= (uint32_t)MENU_ITEMS)
        return -1;
    m->bar[bar].item[item].kind = (uint8_t)kind;
    m->bar[bar].item[item].flags = (uint8_t)(menu_w1_flags(w1) & MENU_F_MAX);
    m->bar[bar].item[item].cmd = (uint16_t)menu_w1_cmd(w1);
    if (kind == (uint32_t)MENU_KIND_SEP)
    {
        m->bar[bar].item[item].label[0] = '\0';
        m->bar[bar].item[item].cmd = 0u;
        m->bar[bar].item[item].flags = 0u;
    }
    else
    {
        menu_label_copy(m->bar[bar].item[item].label, label);
    }
    if (m->bar[bar].nitems < item + 1u)
        m->bar[bar].nitems = (uint8_t)(item + 1u);
    if (m->nbars < bar + 1u)
        m->nbars = (uint8_t)(bar + 1u);
    return 0;
}

#endif /* GUI_MENU_WIRE_H */
