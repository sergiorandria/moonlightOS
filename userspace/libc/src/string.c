/* libc string. When built into the kernel image (__MOONLIGHT_KERNEL__),
 * memcpy/memset/memmove/memcmp/strlen/strcmp/strncmp/strncpy come from
 * minilib.c (same semantics); everything else is defined here
 * unconditionally. */
#include <string.h>
#include <stdlib.h>
#include "string_core.h"
#include "string_search.h"
#include "string_token.h"
#include "string_copy.h"
#include "string_posix.h"
#include "string_verscmp.h"
