/*
 * calc_input.h - keyboard character mapping.
 *
 * Verbatim split from calc.h; included only by that header. Not
 * standalone: shares the value model, layout and arithmetic helpers
 * defined in earlier unity headers.
 */
#ifndef CALC_INPUT_H
#define CALC_INPUT_H

/* Keyboard: digits, '.', '+', '-', '*', '/', '=', Enter, Esc, Backspace,
 * '%' and 'r' (sqrt), exactly the characters a user would expect to work. */
static inline int calc_key_from_char(char ch)
{
    if (ch >= '0' && ch <= '9')
        return CALC_K_D0 + (ch - '0');
    switch (ch)
    {
    case '.':
    case ',':
        return CALC_K_DOT;
    case '+':
        return CALC_K_ADD;
    case '-':
        return CALC_K_SUB;
    case '*':
    case 'x':
        return CALC_K_MUL;
    case '/':
        return CALC_K_DIV;
    case '=':
    case '\r':
    case '\n':
        return CALC_K_EQ;
    case '\b':
        return CALC_K_BACK;
    case 27: /* Esc: C */
        return CALC_K_C;
    case 127: /* Delete: CE */
        return CALC_K_CE;
    case '%':
        return CALC_K_PCT;
    case 'r':
    case '@':
        return CALC_K_SQRT;
    case 'n':
        return CALC_K_NEG;
    case 'i':
        return CALC_K_INV;
    default:
        return CALC_K_NONE;
    }
}

#endif /* CALC_INPUT_H */
