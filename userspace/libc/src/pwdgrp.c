/* libc pwd/grp: the two-row user database (root + nobody). */
#include <pwd.h>
#include <grp.h>
#include <string.h>
#include <errno.h>
#include "pwdgrp_data.h"
#include "pwdgrp_user.h"
#include "pwdgrp_group.h"
#include "pwdgrp_enum.h"
#include "pwdgrp_list.h"
