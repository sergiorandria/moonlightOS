/*
 * calc_ops.h - unary operations, percent and key dispatch.
 *
 * Verbatim split from calc.h; included only by that header. Not
 * standalone: shares the value model, layout and arithmetic helpers
 * defined in earlier unity headers.
 */
#ifndef CALC_OPS_H
#define CALC_OPS_H

static inline void calc_negate(calc_t *c)
{
    if (c->err != CALC_ERR_NONE)
        return;
    if (c->typing)
    {
        if (c->ent[0] == '-')
        {
            int i;
            for (i = 0; i < (int)c->nlen; i++) /* bound: CALC_ENT_MAX */
                c->ent[i] = c->ent[i + 1];
            c->nlen--;
        }
        else if ((int)c->nlen < CALC_ENT_MAX)
        {
            int i;
            for (i = (int)c->nlen; i >= 0; i--) /* bound: CALC_ENT_MAX+1 */
                c->ent[i + 1] = c->ent[i];
            c->ent[0] = '-';
            c->nlen++;
        }
        return;
    }
    c->cur.mant = -c->cur.mant;
}

/* sqrt and 1/x act immediately on the display, like 98's unary keys. */
static inline void calc_sqrt(calc_t *c)
{
    calc_num_t v;
    int64_t m, r = 0, bit;
    int dec;
    if (c->err != CALC_ERR_NONE)
        return;
    v = calc_operand(c);
    if (v.mant < 0)
    {
        c->err = CALC_ERR_OVER; /* a real calculator reports invalid input */
        return;
    }
    if (v.mant == 0)
    {
        c->cur = v;
        return;
    }
    /* Integer square root on the mantissa scaled by an EVEN power of ten,
     * so the answer's decimal count is exactly half the scaling: the scale
     * stops at 1e12 to keep both m and m*m inside int64. */
    dec = v.dec;
    m = v.mant;
    if (dec & 1)
    {
        m *= 10;
        dec++;
    }
    while (m < 1000000000000LL && dec + 2 <= 2 * CALC_DEC_MAX) /* bound: 12 */
    {
        m *= 100;
        dec += 2;
    }
    /* The bitwise square root needs the largest power of FOUR at or below
     * m, so the shift is by two: shifting by one leaves a non-square bit
     * and returned sqrt(2*m) instead of sqrt(m). */
    bit = 1LL << 46;
    while (bit > m)
        bit >>= 2;
    while (bit != 0)
    {
        if (m >= r + bit)
        {
            m -= r + bit;
            r = (r >> 1) + bit;
        }
        else
            r >>= 1;
        bit >>= 2;
    }
    c->cur.mant = r;
    c->cur.dec = (int8_t)(dec / 2);
    (void)calc_normalize(&c->cur);
    c->typing = 0;
}

static inline void calc_inv(calc_t *c)
{
    calc_num_t one, v;
    if (c->err != CALC_ERR_NONE)
        return;
    v = calc_operand(c);
    if (v.mant == 0)
    {
        c->err = CALC_ERR_DIV0;
        return;
    }
    one.mant = 1;
    one.dec = 0;
    if (!calc_apply(&c->cur, &one, &v, CALC_OP_DIV))
        c->err = CALC_ERR_OVER;
    c->typing = 0;
}

/* Percent, with the two meanings the 98 calculator gives it:
 *   200 + 10 %  -> the display shows 20, and '=' gives 220 (10% OF 200);
 *   200 * 10 %  -> the display shows 0.1, and '=' gives 20 (10% AS a factor).
 * Getting this wrong is the classic calculator bug: 200+10% must not be
 * 200 + 0.1. */
static inline void calc_percent(calc_t *c)
{
    calc_num_t p, hundred, pct;
    if (c->err != CALC_ERR_NONE)
        return;
    p = calc_operand(c);
    hundred.mant = 100;
    hundred.dec = 0;
    if (!calc_apply(&pct, &p, &hundred, CALC_OP_DIV))
    {
        c->err = CALC_ERR_OVER;
        return;
    }
    if (c->op == CALC_OP_ADD || c->op == CALC_OP_SUB)
    {
        /* a share OF the pending left operand */
        if (!calc_apply(&c->cur, &c->acc, &pct, CALC_OP_MUL))
        {
            c->err = CALC_ERR_OVER;
            return;
        }
    }
    else
        c->cur = pct; /* '*' and '/' take it as a plain factor */
    c->typing = 0;
}

static inline void calc_key(calc_t *c, int key)
{
    if (!c)
        return;
    if (key >= CALC_K_D0 && key <= CALC_K_D9)
    {
        calc_digit(c, key - CALC_K_D0);
        return;
    }
    switch (key)
    {
    case CALC_K_C:
        calc_clear_all(c);
        break;
    case CALC_K_CE:
        calc_clear_entry(c);
        break;
    case CALC_K_BACK:
        calc_backspace(c);
        break;
    case CALC_K_NEG:
        calc_negate(c);
        break;
    case CALC_K_SQRT:
        calc_sqrt(c);
        break;
    case CALC_K_PCT:
        calc_percent(c);
        break;
    case CALC_K_INV:
        calc_inv(c);
        break;
    case CALC_K_ADD:
        calc_operator(c, CALC_OP_ADD);
        break;
    case CALC_K_SUB:
        calc_operator(c, CALC_OP_SUB);
        break;
    case CALC_K_MUL:
        calc_operator(c, CALC_OP_MUL);
        break;
    case CALC_K_DIV:
        calc_operator(c, CALC_OP_DIV);
        break;
    case CALC_K_DOT:
        calc_dot(c);
        break;
    case CALC_K_EQ:
        calc_equals(c);
        break;
    default:
        break;
    }
}

#endif /* CALC_OPS_H */
