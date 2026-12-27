/*
 * calc_display.h - value and display formatting.
 *
 * Verbatim split from calc.h; included only by that header. Not
 * standalone: shares the value model, layout and arithmetic helpers
 * defined in earlier unity headers.
 */
#ifndef GUI_CALC_DISPLAY_H
#define GUI_CALC_DISPLAY_H

/* ---- display ----------------------------------------------------------- */

/* Render the value the display shows into `out` (22 bytes is enough).
 * Integers print without a trailing '.', fractions trim trailing zeros -
 * the 98 display does neither padding nor exponents. */
static inline void calc_format(calc_num_t v, char *out, uint32_t cap)
{
    char tmp[32];
    uint32_t n = 0, i;
    int64_t m = v.mant;
    int64_t scale = calc_pow10(v.dec);
    int64_t whole, frac;
    int neg = m < 0;
    if (neg)
        m = -m;
    whole = m / scale;
    frac = m % scale;

    if (neg && n + 1u < cap)
        tmp[n++] = '-';
    /* whole part, most significant first */
    {
        char digits[20];
        int d = 0;
        if (whole == 0)
            digits[d++] = '0';
        while (whole > 0 && d < 20)
        {
            digits[d++] = (char)('0' + (int)(whole % 10));
            whole /= 10;
        }
        while (d > 0 && n + 1u < cap)
            tmp[n++] = digits[--d];
    }
    if (frac != 0)
    {
        char digits[CALC_DEC_MAX + 1];
        int d = v.dec;
        while (d > 0)
        {
            digits[d - 1] = (char)('0' + (int)(frac % 10));
            frac /= 10;
            d--;
        }
        /* trim trailing zeros */
        while (v.dec > 0 && digits[v.dec - 1] == '0')
            v.dec--;
        if (v.dec > 0 && n + 1u < cap)
            tmp[n++] = '.';
        for (i = 0; i < (uint32_t)v.dec && n + 1u < cap; i++)
            tmp[n++] = digits[i];
    }
    tmp[n] = '\0';
    for (i = 0; i < n && i + 1u < cap; i++)
        out[i] = tmp[i];
    out[i] = '\0';
}

static inline void calc_display(const calc_t *c, char *out, uint32_t cap)
{
    if (!c || !out || cap == 0)
        return;
    if (c->err == CALC_ERR_DIV0)
    {
        const char *s = "Cannot divide by zero.";
        uint32_t i = 0;
        while (s[i] != '\0' && i + 1u < cap)
        {
            out[i] = s[i];
            i++;
        }
        out[i] = '\0';
        return;
    }
    if (c->err == CALC_ERR_OVER)
    {
        const char *s = "Overflow";
        uint32_t i = 0;
        while (s[i] != '\0' && i + 1u < cap)
        {
            out[i] = s[i];
            i++;
        }
        out[i] = '\0';
        return;
    }
    if (c->typing)
    {
        uint32_t n = 0;
        while (n < c->nlen && n + 1u < cap)
        {
            out[n] = c->ent[n];
            n++;
        }
        out[n] = '\0';
        return;
    }
    calc_format(c->cur, out, cap);
}

#endif /* GUI_CALC_DISPLAY_H */
