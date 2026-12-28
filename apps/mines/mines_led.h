/*
 * mines_led.h - digit colours and three-digit LED fields.
 *
 * Verbatim split from mines/main.c; included only by main.c in
 * the mines single-TU build. Not standalone: shares app, game and
 * letterbox state defined in earlier unity headers.
 */
#ifndef MINES_LED_H
#define MINES_LED_H

/* 98's digit colours, 1..8. */
static uint32_t digit_color(uint8_t n)
{
    static const uint32_t c[9] = {0u,        0x0000FFu, 0x008000u, 0xFF0000u, 0x000080u,
                                  0x800000u, 0x008080u, 0x000000u, 0x808080u};
    return n <= 8u ? c[n] : WIN98_TEXT;
}

/* Three-digit LED field: mine counter or cells left, black box behind it.
 * Always three characters wide, so the field never jitters as it changes. */
static void led(uint32_t x, uint32_t y, int value)
{
    char b[4];
    int neg = value < 0;
    if (neg)
        value = -value;
    if (value > 999)
        value = 999;
    b[0] = (char)('0' + (value / 100) % 10);
    b[1] = (char)('0' + (value / 10) % 10);
    b[2] = (char)('0' + value % 10);
    b[3] = '\0';
    if (neg)
    {
        b[0] = '-';
        b[1] = (char)('0' + (value / 10) % 10);
        b[2] = (char)('0' + value % 10);
    }
    app_fill(&app, x + ms_ox, y + ms_oy, 28u, MS_CELL, WIN98_DARK);
    app_text(&app, x + 2u + ms_ox, y + ms_oy, b, 28u, 0xFF0000u);
}

#endif /* MINES_LED_H */
