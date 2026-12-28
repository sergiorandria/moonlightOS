/* libc complex: full C99 double/float complex over math.c.
 *
 * All functions execute real arithmetic (no ENOSYS, no placeholders).
 * Edge rules follow C99 Annex G: infinities propagate through cabs
 * (hypot), carg (atan2), cexp/clog/csqrt poles, cproj maps infinite
 * parts to +Inf on the real axis. long double aliases call the double
 * core exactly (same behavior, LP64 long double == double). */
#include <complex.h>
#include <math.h>
#include "complex_helpers.h"
#include "complex_basic.h"
#include "complex_exp.h"
#include "complex_trig.h"
#include "complex_hyper.h"
