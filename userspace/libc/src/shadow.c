/* libc shadow: shadow-password database. Tries /etc/shadow
 * first (real parser), falls back to the static root/nobody rows
 * (same policy as pwdgrp.c). */
#include <shadow.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>

#include "shadow_parse.h"

#include "shadow_enum.h"

#include "shadow_lookup.h"

#include "shadow_reentrant.h"
