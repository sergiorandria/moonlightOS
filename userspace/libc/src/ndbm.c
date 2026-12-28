/* libc ndbm: single-file hash database.
 *
 * File layout: header page (magic + bucket count + count), then fixed
 * 512-byte buckets holding up to 8 slots each (hash, key/value offsets
 * into the trailing data area). Keys/values are length-prefixed blobs.
 * All mutating ops take an exclusive fcntl lock, readers a shared one.
 */
#include <ndbm.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdint.h>
#include "ndbm_core.h"
#include "ndbm_open.h"
#include "ndbm_fetch.h"
#include "ndbm_mutate.h"
#include "ndbm_iter.h"
#include "ndbm_misc.h"
