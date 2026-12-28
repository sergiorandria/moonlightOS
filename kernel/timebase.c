/* timebase.c - rdtime frequency from the DTB (was: hardcoded 10 MHz).
 *
 * OpenSBI passes the flattened device tree in a1 (_start preserves it into
 * kboot). QEMU virt always reports timebase-frequency = 10000000, which is
 * why the hardcoded TICK_DELTA worked there and nowhere else by
 * construction: on real hardware rdtime commonly runs at the core clock,
 * so every rdtime budget and the scheduler quantum scaled wrong by the
 * ratio core_freq/10MHz. This TU parses just that one property out of the
 * DTB structure block (bounded token walk, totalsize-validated) before
 * paging exists, and exposes hz + the 10 ms scheduler delta. Any parse
 * failure leaves the historical 10 MHz default in place. */
#include <stddef.h>
#include <stdint.h>

#include "dev.h" /* UART_MMIO_PHYS expected value */
#include "kinternal.h"

#include "timebase_state.h"

#include "timebase_fdt.h"

#include "timebase_scan.h"

#include "timebase_walk.h"

#include "timebase_envelope.h"

#include "timebase_init.h"

#include "timebase_accessors.h"
