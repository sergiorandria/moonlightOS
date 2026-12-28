/* libc regex: Thompson NFA over a compiled program. Supports
 * concatenation, alternation, *, +, ?, (), [], ., ^, $, escapes,
 * {m,n} intervals, backrefs rejected (EINVALID→REG_BADPAT where the
 * construct needs memory beyond regular languages). BRE/ERE differ
 * in which metachars need backslashes. */
#include <regex.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>

#include "regex_compile.h"
#include "regex_parse.h"
#include "regex_match.h"
