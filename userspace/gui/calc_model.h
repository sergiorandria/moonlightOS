/*
 * calc_model.h - calculator state machine and entry handling.
 *
 * Verbatim split from calc.h; included only by that header. Not
 * standalone: shares the value model, layout and arithmetic helpers
 * defined in earlier unity headers.
 */
#ifndef CALC_MODEL_H
#define CALC_MODEL_H

/* ---- model ------------------------------------------------------------- */

static inline void calc_init(calc_t *c)
{
    if (!c)
        return;
    c->acc.mant = 0;
    c->acc.dec = 0;
    c->cur.mant = 0;
    c->cur.dec = 0;
    c->op = CALC_OP_NONE;
    c->typing = 0;
    c->err = CALC_ERR_NONE;
    c->nlen = 0;
    c->has_point = 0;
    c->frac_digits = 0;
    c->ent[0] = '\0';
}

/* Parse the entry buffer ("123.45", maybe with a leading '-') into a value. */
static inline void calc_entry_value(const calc_t *c, calc_num_t *out)
{
    int64_t m = 0;
    int dec = 0, i = 0, neg = 0;
    if (c->ent[0] == '-')
    {
        neg = 1;
        i = 1;
    }
    for (; i < (int)c->nlen; i++) /* bound: CALC_ENT_MAX */
    {
        char ch = c->ent[i];
        if (ch == '.')
            continue;
        if (ch < '0' || ch > '9')
            break;
        if (m <= (CALC_MANT_MAX - 9) / 10)
            m = m * 10 + (ch - '0');
    }
    dec = c->frac_digits;
    while (dec > 0 && dec > CALC_DEC_MAX)
    {
        /* more decimals than the value keeps: drop the last digit */
        m /= 10;
        dec--;
    }
    out->mant = neg ? -m : m;
    out->dec = (int8_t)dec;
}

/* Commit the typed entry into `cur` (leaving typing mode). */
static inline void calc_commit(calc_t *c)
{
    if (!c->typing)
        return;
    calc_entry_value(c, &c->cur);
    c->typing = 0;
    c->nlen = 0;
    c->has_point = 0;
    c->frac_digits = 0;
    c->ent[0] = '\0';
}

static inline void calc_digit(calc_t *c, int d)
{
    if (c->err != CALC_ERR_NONE)
        calc_init(c);
    if (!c->typing)
    {
        /* A digit after an operation (or after =) starts a fresh entry. */
        c->typing = 1;
        c->nlen = 0;
        c->has_point = 0;
        c->frac_digits = 0;
        c->ent[0] = '\0';
    }
    if (c->has_point && c->frac_digits >= CALC_DEC_MAX)
        return; /* no more decimals than a value can hold */
    if ((int)c->nlen >= CALC_ENT_MAX)
        return;
    c->ent[c->nlen++] = (char)('0' + d);
    c->ent[c->nlen] = '\0';
    if (c->has_point)
        c->frac_digits++;
}

static inline void calc_dot(calc_t *c)
{
    if (c->err != CALC_ERR_NONE)
        calc_init(c);
    if (!c->typing)
    {
        c->typing = 1;
        c->nlen = 0;
        c->has_point = 0;
        c->frac_digits = 0;
        c->ent[0] = '\0';
    }
    if (c->has_point)
        return; /* one point per entry */
    c->has_point = 1;
    /* 98 shows "0." for a leading point, and so must the entry text: a
     * bare "." would leave the display with no integer digit. */
    if (c->nlen == 0 && (int)c->nlen < CALC_ENT_MAX)
        c->ent[c->nlen++] = '0';
    if ((int)c->nlen < CALC_ENT_MAX)
    {
        c->ent[c->nlen++] = '.';
        c->ent[c->nlen] = '\0';
    }
}

/* Give the operator the value it should work on. */
static inline calc_num_t calc_operand(calc_t *c)
{
    if (c->typing)
        calc_commit(c);
    return c->cur;
}

static inline void calc_operator(calc_t *c, int op)
{
    calc_num_t r;
    if (c->err != CALC_ERR_NONE)
        return;
    if (c->op != CALC_OP_NONE && c->typing)
    {
        /* Chain: apply the pending op to the entry just typed. */
        calc_num_t b = calc_operand(c);
        if (!calc_apply(&r, &c->acc, &b, c->op))
        {
            c->err = (c->op == CALC_OP_DIV && b.mant == 0) ? CALC_ERR_DIV0 : CALC_ERR_OVER;
            return;
        }
        /* The running total becomes the new left operand: 2+3+4 must be
         * 9, so acc moves to 5 before the next '+' is pending. */
        c->cur = r;
        c->acc = r;
    }
    else
    {
        c->acc = calc_operand(c);
    }
    c->op = (int8_t)op;
}

static inline void calc_equals(calc_t *c)
{
    calc_num_t r, b;
    if (c->err != CALC_ERR_NONE || c->op == CALC_OP_NONE)
        return;
    b = calc_operand(c);
    if (!calc_apply(&r, &c->acc, &b, c->op))
    {
        c->err = (c->op == CALC_OP_DIV && b.mant == 0) ? CALC_ERR_DIV0 : CALC_ERR_OVER;
        c->op = CALC_OP_NONE;
        return;
    }
    c->cur = r;
    c->acc = r;
    c->op = CALC_OP_NONE;
}

/* C: everything. CE: the current entry only (the pending op survives). */
static inline void calc_clear_all(calc_t *c) { calc_init(c); }

static inline void calc_clear_entry(calc_t *c)
{
    if (c->err != CALC_ERR_NONE)
    {
        calc_init(c);
        return;
    }
    c->cur.mant = 0;
    c->cur.dec = 0;
    c->typing = 0;
    c->nlen = 0;
    c->has_point = 0;
    c->frac_digits = 0;
    c->ent[0] = '\0';
}

static inline void calc_backspace(calc_t *c)
{
    if (c->err != CALC_ERR_NONE)
    {
        calc_init(c);
        return;
    }
    if (!c->typing || c->nlen == 0)
        return;
    if (c->has_point && c->frac_digits > 0)
        c->frac_digits--;
    c->nlen--;
    if (c->ent[c->nlen] == '.')
        c->has_point = 0;
    c->ent[c->nlen] = '\0';
    if (c->nlen == 0 || (c->nlen == 1 && c->ent[0] == '-'))
        c->typing = 0;
}

#endif /* CALC_MODEL_H */
