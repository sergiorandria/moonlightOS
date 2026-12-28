/* libc monetary: real strfmon over localeconv.
 *
 * Parses the full POSIX format language: %n / %i with flags
 * (=fill, ^nodb, +paren/space, -left, !nosym, (paren-neg, thousands
 * grouping, (width), #left-prec, .prec, field widths. Values are
 * double rounded to frac_digits (default 2) and laid out with the
 * currency symbol / sign placement from localeconv. No stubs. */
#include <monetary.h>
#include <locale.h>
#include <stdarg.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <errno.h>

#include "monetary_output.h"

#include "monetary_body.h"

#include "monetary_format.h"
