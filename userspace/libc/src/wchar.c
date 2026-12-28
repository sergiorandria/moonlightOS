/* Moonlight libc - wchar: strict UTF-8 codec + wide strings.
 *
 * Sole locale is UTF-8 (like the rest of this libc): the codec accepts
 * exactly the valid UTF-8 forms and rejects overlongs, surrogates and
 * >U+10FFFF with EILSEQ. mbstate_t resume works across split reads
 * (partial bytes accumulate in the state, validated on completion).
 */
#include <wchar.h>
#include <uchar.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <time.h>
#include <wctype.h>
#include "wchar_utf8.h"
#include "wchar_strings.h"
#include "wchar_num.h"
#include "wchar_stdio.h"
#include "wchar_printf.h"
#include "wchar_uchar.h"
#include "wchar_inttypes.h"
#include "wchar_restart.h"
#include "wchar_width.h"
#include "wchar_case.h"
#include "wchar_time.h"
#include "wchar_memstream.h"
