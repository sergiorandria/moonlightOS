/*
 * calc_names.h - key caption lookup.
 *
 * Verbatim split from calc.h; included only by that header. Not
 * standalone: shares the value model, layout and arithmetic helpers
 * defined in earlier unity headers.
 */
#ifndef CALC_NAMES_H
#define CALC_NAMES_H

/* Caption of one key. Digits come back in a one-byte static buffer (a
 * calculator has ten of them and no formatter in a freestanding build), so
 * a caller copies the text if it needs to keep it. Shared by the display
 * server's hosted window and the standalone app so the two cannot drift. */
static inline const char *calc_key_name(int k)
{
    static char digit[2];
    switch (k)
    {
    case CALC_K_C:
        return "C";
    case CALC_K_CE:
        return "CE";
    case CALC_K_BACK:
        return "<-";
    case CALC_K_NEG:
        return "+/-";
    case CALC_K_SQRT:
        return "sqrt";
    case CALC_K_PCT:
        return "%";
    case CALC_K_INV:
        return "1/x";
    case CALC_K_ADD:
        return "+";
    case CALC_K_SUB:
        return "-";
    case CALC_K_MUL:
        return "*";
    case CALC_K_DIV:
        return "/";
    case CALC_K_DOT:
        return ".";
    case CALC_K_EQ:
        return "=";
    default:
        digit[0] = (char)('0' + (k - CALC_K_D0));
        digit[1] = '\0';
        return digit;
    }
}

#endif /* CALC_NAMES_H */
