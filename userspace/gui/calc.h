/* userspace/gui/calc.h - Windows 98 Calculator (window id 0).
 *
 * The standard view, not the scientific one: a display and 25 buttons over
 * five rows, with "0" spanning two columns and "=" spanning two rows, which
 * is exactly how 98 lays it out. C, CE, Backspace, +/- and sqrt sit on the
 * top row; % and 1/x on the right column; the four operators run down the
 * fourth.
 *
 * ARITHMETIC. There is no floating point in this image: the gui ELF is
 * freestanding (-nostdlib) and nothing links compiler-rt's soft-float
 * helpers, so a `double` would fail to link. Values are therefore decimal
 * fixed point - a 12-digit mantissa and a count of decimals, 0..CALC_DEC_MAX -
 * which is what a pocket calculator actually computes in and what lets the
 * host tests pin the exact digits. Multiplication and division scale the
 * smaller operand down until the product fits int64, which is the same
 * truncation the 98 calculator performs when the result cannot hold every
 * digit: a REPRESENTABLE result, never a wrapped one.
 *
 * Errors are the two the 98 calculator shows: "Cannot divide by zero." and
 * "Overflow". After either, only C (or CE) clears it, and the next digit
 * starts a new entry - the same dead-end a user already knows.
 *
 * Portable C99, stdint.h only, no host calls: tests/test_calc.c drives the
 * model and the hit geometry directly.
 */
#ifndef GUI_CALC_H
#define GUI_CALC_H

#include <stdint.h>

/* ---- value model ------------------------------------------------------- */

#define CALC_DIGITS 12                        /* significant decimal digits */
#define CALC_DEC_MAX 6                        /* decimals kept */
#define CALC_MANT_MAX 999999999999LL          /* CALC_DIGITS nines */

typedef struct
{
    int64_t mant; /* value = mant / 10^dec; sign lives in mant */
    int8_t dec;   /* 0..CALC_DEC_MAX */
} calc_num_t;

/* Pending binary operation. 0 means "none". */
#define CALC_OP_NONE 0
#define CALC_OP_ADD 1
#define CALC_OP_SUB 2
#define CALC_OP_MUL 3
#define CALC_OP_DIV 4

#define CALC_ERR_NONE 0
#define CALC_ERR_DIV0 1 /* "Cannot divide by zero." */
#define CALC_ERR_OVER 2 /* "Overflow" */

#define CALC_ENT_MAX 14 /* digits + '.' typed, before normalising */

typedef struct
{
    calc_num_t acc; /* left operand of the pending op (or the result) */
    calc_num_t cur; /* what the display shows when not typing */
    int8_t op;      /* CALC_OP_* */
    uint8_t typing; /* 1 while the entry buffer is live */
    uint8_t err;    /* CALC_ERR_* */
    uint8_t nlen;       /* bytes used in ent */
    uint8_t has_point;  /* the entry already contains '.' */
    uint8_t frac_digits; /* digits typed after the point (0..CALC_DEC_MAX) */
    char ent[CALC_ENT_MAX + 1];
} calc_t;

/* ---- keys -------------------------------------------------------------- */

#define CALC_K_D0 0
#define CALC_K_D1 1
#define CALC_K_D2 2
#define CALC_K_D3 3
#define CALC_K_D4 4
#define CALC_K_D5 5
#define CALC_K_D6 6
#define CALC_K_D7 7
#define CALC_K_D8 8
#define CALC_K_D9 9
#define CALC_K_C 10
#define CALC_K_CE 11
#define CALC_K_BACK 12
#define CALC_K_NEG 13
#define CALC_K_SQRT 14
#define CALC_K_PCT 15
#define CALC_K_INV 16
#define CALC_K_ADD 17
#define CALC_K_SUB 18
#define CALC_K_MUL 19
#define CALC_K_DIV 20
#define CALC_K_DOT 21
#define CALC_K_EQ 22
#define CALC_K_N 23

/* ---- layout ------------------------------------------------------------ */

#define CALC_COLS 5
#define CALC_ROWS 5
#define CALC_KEY_W 34u
#define CALC_KEY_H 24u
#define CALC_GAP 4u
#define CALC_PAD 6u
#define CALC_DISPLAY_H 28u

#define CALC_GRID_W (CALC_COLS * CALC_KEY_W + (CALC_COLS - 1) * CALC_GAP)
#define CALC_CLIENT_W (CALC_PAD * 2u + CALC_GRID_W)
#define CALC_CLIENT_H (CALC_PAD * 2u + CALC_DISPLAY_H + CALC_GAP + CALC_ROWS * CALC_KEY_H + (CALC_ROWS - 1) * CALC_GAP)

/* The key in each grid cell. '=' owns (−1) row 3's column 4 continues into
 * row 4, and '0' owns column 1 of row 4; those cells are CALC_K_NONE here
 * and the painter/hit test skip them. */
#define CALC_K_NONE (-1)

static inline int calc_cell_key(int row, int col)
{
    static const int8_t grid[CALC_ROWS][CALC_COLS] = {
        {CALC_K_C, CALC_K_CE, CALC_K_BACK, CALC_K_NEG, CALC_K_SQRT},
        {CALC_K_D7, CALC_K_D8, CALC_K_D9, CALC_K_DIV, CALC_K_PCT},
        {CALC_K_D4, CALC_K_D5, CALC_K_D6, CALC_K_MUL, CALC_K_INV},
        {CALC_K_D1, CALC_K_D2, CALC_K_D3, CALC_K_SUB, CALC_K_EQ},
        {CALC_K_D0, CALC_K_NONE, CALC_K_DOT, CALC_K_ADD, CALC_K_NONE},
    };
    if (row < 0 || row >= CALC_ROWS || col < 0 || col >= CALC_COLS)
        return CALC_K_NONE;
    return grid[row][col];
}

static inline uint32_t calc_key_x(int col)
{
    return CALC_PAD + (uint32_t)col * (CALC_KEY_W + CALC_GAP);
}

static inline uint32_t calc_key_y(int row)
{
    return CALC_PAD + CALC_DISPLAY_H + CALC_GAP + (uint32_t)row * (CALC_KEY_H + CALC_GAP);
}

/* Cell rectangle, widened for the two spanning keys. */
static inline void calc_key_rect(int row, int col, uint32_t *x, uint32_t *y,
                                 uint32_t *w, uint32_t *h)
{
    int k = calc_cell_key(row, col);
    *x = calc_key_x(col);
    *y = calc_key_y(row);
    *w = CALC_KEY_W;
    *h = CALC_KEY_H;
    if (k == CALC_K_D0)
        *w = 2u * CALC_KEY_W + CALC_GAP;
    if (k == CALC_K_EQ)
        *h = 2u * CALC_KEY_H + CALC_GAP;
}

/* Key under a client-local point, or CALC_K_NONE. The gaps between buttons
 * are dead space - a press there does nothing, as in 98. */
static inline int calc_key_at(uint32_t lx, uint32_t ly)
{
    int col, row;
    uint32_t x, y, w, h;
    if (lx < CALC_PAD || ly < calc_key_y(0))
        return CALC_K_NONE;

    for (row = 0; row < CALC_ROWS; row++) /* bound: CALC_ROWS */
    {
        for (col = 0; col < CALC_COLS; col++) /* bound: CALC_COLS */
        {
            if (calc_cell_key(row, col) == CALC_K_NONE && !(row == 4 && col == 1))
                continue;
            if (row == 4 && col == 1)
                continue; /* the second half of the wide zero */
            calc_key_rect(row, col, &x, &y, &w, &h);
            if (lx >= x && lx < x + w && ly >= y && ly < y + h)
                return calc_cell_key(row, col);
        }
    }
    /* The '=' key's second row: row 4, column 4 is CALC_K_NONE in the grid
     * but is painted and clickable as part of the tall equals. */
    {
        int k = calc_cell_key(3, 4);
        calc_key_rect(3, 4, &x, &y, &w, &h);
        if (k == CALC_K_EQ && lx >= x && lx < x + w && ly >= y && ly < y + h)
            return CALC_K_EQ;
    }
    return CALC_K_NONE;
}

/* ---- arithmetic -------------------------------------------------------- */

static inline int64_t calc_pow10(int n)
{
    int64_t p = 1;
    while (n-- > 0) /* bound: CALC_DEC_MAX */
        p *= 10;
    return p;
}

/* Drop decimals past CALC_DEC_MAX, rounding half away from zero, and clamp
 * to the mantissa bound. Returns 0 on overflow (caller sets the error). */
static inline int calc_normalize(calc_num_t *v)
{
    while (v->dec > CALC_DEC_MAX)
    {
        int64_t q = v->mant / 10;
        int64_t r = v->mant % 10;
        if (r >= 5 || r <= -5)
            q += (v->mant < 0) ? -1 : 1;
        v->mant = q;
        v->dec--;
    }
    while (v->dec > 0 && v->mant != 0 && (v->mant % 10) == 0)
    {
        v->mant /= 10;
        v->dec--;
    }
    if (v->mant > CALC_MANT_MAX || v->mant < -CALC_MANT_MAX)
        return 0;
    return 1;
}

/* a + b (sign = sgn). Caller guarantees the mantissas fit. */
static inline int calc_add_into(calc_num_t *out, const calc_num_t *a, const calc_num_t *b, int sgn)
{
    int dec = (a->dec > b->dec) ? a->dec : b->dec;
    int64_t am = a->mant, bm = b->mant;
    int i;
    for (i = a->dec; i < dec; i++) /* bound: CALC_DEC_MAX */
        am *= 10;
    for (i = b->dec; i < dec; i++) /* bound: CALC_DEC_MAX */
        bm *= 10;
    out->mant = am + (sgn < 0 ? -bm : bm);
    out->dec = (int8_t)dec;
    return calc_normalize(out);
}

static inline int64_t calc_abs64(int64_t v) { return v < 0 ? -v : v; }

/* Scale `m` (decimal shift d) down until |m| * |other| cannot wrap int64,
 * dropping the same number of decimals: the truncation a calculator makes
 * when the product cannot keep every digit. */
static inline void calc_fit_product(int64_t *m, int *d, int64_t other)
{
    int64_t lim = 9223372036854775807LL / (calc_abs64(other) ? calc_abs64(other) : 1);
    while (calc_abs64(*m) > lim && *m != 0 && *d > -CALC_DIGITS)
    {
        *m /= 10;
        (*d)--;
    }
}

/* binary op on two normalised values; 1 = ok */
static inline int calc_apply(calc_num_t *out, const calc_num_t *a, const calc_num_t *b, int op)
{
    if (op == CALC_OP_ADD || op == CALC_OP_SUB)
        return calc_add_into(out, a, b, op == CALC_OP_SUB ? -1 : 1);

    if (op == CALC_OP_MUL)
    {
        int64_t m = a->mant, o = b->mant;
        int d = a->dec + b->dec;
        if (m != 0 && o != 0)
        {
            calc_fit_product(&m, &d, o);
            calc_fit_product(&o, &d, m);
            out->mant = m * o;
        }
        else
            out->mant = 0;
        out->dec = (int8_t)((d < 0) ? 0 : (d > 64 ? 64 : d));
        /* d < 0 cannot happen: both dec >= 0. */
        return calc_normalize(out);
    }

    if (op == CALC_OP_DIV)
    {
        if (b->mant == 0)
            return 0; /* caller reports "Cannot divide by zero." */
        /* numerator scaled up until it fills the mantissa: long division
         * with the decimal point placed by counting the shifts. */
        {
            int64_t num = a->mant;
            int64_t den = b->mant;
            int shift = 0;
            int d;
            /* Scale the numerator until it fills the mantissa, so the
             * quotient carries as many significant digits as fit. */
            while (calc_abs64(num) != 0 && calc_abs64(num) <= CALC_MANT_MAX / 10 &&
                   shift < CALC_DIGITS + CALC_DEC_MAX)
            {
                num *= 10;
                shift++;
            }
            out->mant = num / den;
            d = shift + a->dec - b->dec;
            if (d < 0)
            {
                /* result needs whole-number scaling: multiply back */
                while (d < 0 && calc_abs64(out->mant) < CALC_MANT_MAX / 10)
                {
                    out->mant *= 10;
                    d++;
                }
            }
            out->dec = (int8_t)((d < 0) ? 0 : (d > 64 ? 64 : d));
            return calc_normalize(out);
        }
    }
    return 0;
}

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

#endif /* GUI_CALC_H */
