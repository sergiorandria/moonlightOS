/* libc getopt (permuting, glibc-style default). Single-threaded globals.
 * optstring: leading '-' returns each non-option as code 1 (optarg set);
 * leading '+' (or POSIXLY_CORRECT in the environment) stops at the first
 * non-option. A leading ':' makes missing arguments return ':' instead of
 * '?'. Errors print to stderr unless opterr == 0. At end of options,
 * argv is permuted so argv[optind..argc) are the operands in order. */
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "getopt_state.h"

#include "getopt_permute.h"

#include "getopt_short.h"

#include "getopt_long.h"

#include "getopt_long_api.h"
