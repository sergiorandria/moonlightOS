/* libc scanf: vsscanf over a string cursor, vfscanf over getc/ungetc.
 * One shared engine. Pushback discipline: at most the final rejector
 * (plus up to 2 exponent-lookahead chars) is pushed back, so ML_PBN (4)
 * always suffices; a short %c at EOF keeps what it consumed (input
 * failure, stream at EOF). %n counts every consumed char, including
 * skipped whitespace. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <stddef.h>
#include <inttypes.h>
#include <limits.h>
#include <errno.h>
#include <wchar.h>
#include <stdarg.h>
#include "scanf_input.h"
#include "scanf_tok_int.h"
#include "scanf_tok_float.h"
#include "scanf_engine.h"
#include "scanf_conv_str.h"
#include "scanf_conv_num.h"
#include "scanf_api.h"
