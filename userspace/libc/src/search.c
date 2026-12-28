/* libc search: hsearch hash table, tsearch BST, lsearch list,
 * insque/remque queues. All pure in-memory structures. */
#include <search.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include "search_hsearch.h"

#include "search_tsearch.h"

#include "search_lsearch.h"

#include "search_queue.h"
