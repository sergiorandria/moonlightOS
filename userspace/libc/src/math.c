/* libc math: self-contained C99 double/float library (no libm).
 *
 * Strategy per family (all real, no placeholders):
 *  - classification/rounding/scaling: exact IEEE-754 bit manipulation.
 *  - sqrt/cbrt: Newton iteration from an exponent-derived seed.
 *  - exp/log: range reduction (k*ln2 / frexp) + short Taylor/atanh
 *    series; pow/exp2/log10/... are exact scalings of those two.
 *  - trig: reduction to [-pi/4,pi/4] + Taylor to x^13 (error < 3e-14
 *    there); asin/acos/atan via atan2 identities with a double-angle
 *    fallback near +-1. Large-arg reduction (|x| > 1e6) loses precision
 *    like most soft-float libms; documented, still bounded (no garbage).
 *  - erf/erfc: Abramowitz-Stegun 7.1.26 (1e-7). lgamma/tgamma: Lanczos
 *    g=7. fma: Dekker/Veltkamp exact product + TwoSum (single rounding).
 */
#include <math.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <float.h>
#include <stdint.h>

_Static_assert(sizeof(double) == 8, "need IEEE-754 double");
_Static_assert(sizeof(float) == 4, "need IEEE-754 float");
#include "math_bits.h"
#include "math_basic.h"
#include "math_round.h"
#include "math_scale.h"
#include "math_sqrt.h"
#include "math_exp.h"
#include "math_trig.h"
#include "math_special.h"
#include "math_nan.h"
#include "math_gamma_ext.h"
#include "math_bessel.h"
#include "math_bessel_n.h"
