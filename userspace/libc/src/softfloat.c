/* libc softfloat: integer-only IEEE-754 runtime for rv64imac (no F/D).
 * All double/float arithmetic in libc routes here (compiler-rt names),
 * so freestanding programs link without libgcc. Rounding honors the
 * soft fenv mode (__ml_fenv_round). Subnormals, NaNs and infinities
 * follow the standard; operations never use FP instructions (that
 * would recurse into these very helpers under -mabi=lp64 -march=imac).
 *
 * long double on this target is 128-bit quad: the only quad ops the
 * library needs are exact double<->quad converts (all long-double
 * producers/consumers are double-valued). */
#include <stdint.h>
#include <limits.h>
#include "softfloat_core.h"
#include "softfloat_double.h"
#include "softfloat_compare.h"
#include "softfloat_intconv.h"
#include "softfloat_float.h"
#include "softfloat_quad.h"
