/* libc fenv: soft rounding/exception cell + riscv fcsr mirroring.
 *
 * Our own rint/nearbyint consult ml_round_mode (FE_TONEAREST default);
 * fesetround additionally writes fcsr.frm on riscv so hardware ops
 * follow the same mode. Exception flags accumulate in software on both
 * platforms (no trap dependency); feclearexcept/fetestexcept are pure
 * cell ops, feraiseexcept also attempts the hardware raise on riscv
 * (fclass-less dummy op omitted: flags are the portable contract).
 */
#include <fenv.h>
#include <errno.h>

#include "fenv_state.h"

#include "fenv_excepts.h"

#include "fenv_round.h"

#include "fenv_env.h"

#include "fenv_traps.h"
