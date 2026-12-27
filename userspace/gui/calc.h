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

#include "calc_defs.h"
#include "calc_layout.h"
#include "calc_arith.h"
#include "calc_model.h"
#include "calc_ops.h"
#include "calc_display.h"
#include "calc_input.h"
#include "calc_names.h"

#endif /* GUI_CALC_H */
