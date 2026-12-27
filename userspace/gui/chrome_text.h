/*
 * chrome_text.h - optical text centring helper.
 *
 * Verbatim split from chrome.h; included only by that header. Not
 * standalone: shares palette and layout constants defined in earlier
 * unity headers.
 */
#ifndef GUI_CHROME_TEXT_H
#define GUI_CHROME_TEXT_H

/* Optical centring of chrome text. The 8x16 cell carries its ink in rows
 * 2..10 (ascender to baseline) and leaves rows 11..15 empty, so a cell
 * that is merely centred in a band leaves the glyphs about 2px high. This
 * returns the cell origin that centres the INK, which is what the eye
 * reads: the caption, task buttons and menu rows all use it. */
static inline uint32_t chrome_text_y(uint32_t band_h, uint32_t font_h)
{
    uint32_t y = (band_h - font_h) / 2u;
    return y + 2u;
}

#endif /* GUI_CHROME_TEXT_H */
