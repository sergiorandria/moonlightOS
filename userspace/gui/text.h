/* userspace/gui/text.h - proportional advances for the 8x16 bitmap font.
 *
 * A cell font is fixed-pitch: every glyph owns 8 columns whether or not it
 * inks them, so chrome set in it reads like a terminal. Tahoma is
 * proportional, so "i" and "M" are different widths. The glyph shapes here
 * already carry that difference - each letter inks only part of its cell and
 * leaves its right side blank - so the fix is to advance by the ink and give
 * the blank right side back to the line. The left bearing stays part of the
 * glyph, because that is what spaces the letter from the one before it: trim
 * that too and words close up into a smear.
 *
 * Console output keeps the cell grid (a terminal must), so only the
 * chrome/surface text paths use this.
 *
 * Portable C99, stdint.h only; the host tests check the advances directly. */
#ifndef GUI_TEXT_H
#define GUI_TEXT_H
#include <stdint.h>

#define TEXT_GLYPH_W 8u
#define TEXT_GLYPH_H 16u
#define TEXT_SPACE_W 4u /* a space inks nothing; keep a word gap */

/* Pixels to advance for one glyph. `glyph` is its 16-row bitmap, bit 7 =
 * leftmost column. An inkless glyph still gets a column so a run cannot
 * collapse. */
static inline uint32_t text_adv(char c, const uint8_t *glyph)
{
    uint32_t gy, gx, last = 0u, adv;

    if (glyph == 0 || c == ' ')
        return TEXT_SPACE_W;
    for (gy = 0; gy < TEXT_GLYPH_H; gy++) /* bound: 16 */
    {
        uint8_t bits = glyph[gy];
        for (gx = 0; gx < TEXT_GLYPH_W; gx++) /* bound: 8 */
            if ((bits & (0x80u >> gx)) != 0u && gx + 1u > last)
                last = gx + 1u;
    }
    adv = last + 1u; /* one blank column after the ink */
    if (adv > TEXT_GLYPH_W)
        adv = TEXT_GLYPH_W;
    return adv;
}

/* Decimal digits of n into buf (no libc in the server or the apps).
 * Returns the length written; buf must hold at least 10 bytes. */
static inline uint32_t ui_num_str(uint32_t n, char *buf)
{
    char tmp[10];
    uint32_t i = 0, j;
    if (n == 0u)
    {
        buf[0] = '0';
        return 1u;
    }
    while (n != 0u && i < (uint32_t)sizeof(tmp)) /* bound: 10 */
    {
        tmp[i++] = (char)('0' + (int)(n % 10u));
        n /= 10u;
    }
    for (j = 0; j < i; j++) /* bound: 10 */
        buf[j] = tmp[i - 1u - j];
    return i;
}

#endif /* GUI_TEXT_H */
