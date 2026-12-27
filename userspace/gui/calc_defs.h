/*
 * calc_defs.h - value model, operation/error codes and calculator state.
 *
 * Verbatim split from calc.h; included only by that header. Not
 * standalone: shares the value model, layout and arithmetic helpers
 * defined in earlier unity headers.
 */
#ifndef CALC_DEFS_H
#define CALC_DEFS_H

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

#endif /* CALC_DEFS_H */
