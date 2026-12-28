/* libc iconv: real UTF conversion engine (no stubs).
 *
 * Supported names (case-insensitive, '-'/'_' ignored):
 *   UTF-8, UTF8, ASCII, US-ASCII, ISO-8859-1, LATIN1,
 *   UTF-16, UTF-16LE, UTF-16BE, UTF-32, UTF-32LE, UTF-32BE.
 * Decode is strict UTF-8/16/32 (overlongs, surrogates, >U+10FFFF
 * are EILSEQ); truncated sequences are EINVAL; short output is
 * E2BIG with the standard -1/errno contract and resume-able
 * pointers. State (pending surrogate for UTF-16) lives in the
 * descriptor; reset with inbuf==NULL. */
#include <iconv.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>

#include "iconv_state.h"

#include "iconv_names.h"

#include "iconv_api.h"

#include "iconv_decode.h"

#include "iconv_encode.h"

#include "iconv_convert.h"
