/* console.c - SBI console + timer + boot logging (SRP: console).
 *
 * Split out of kboot.c (SOLID Sprint 1b, production-ready).
 * Matches kernel.h's console.c. */
#include <stdint.h>

#include "kinternal.h"

#include "console_sbi.h"

#include "console_ring.h"

#include "console_hart.h"

#include "console_log.h"

#include "console_format.h"
