/* libc time + ctype. */
#include <time.h>
#include <sys/time.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <errno.h>
#include <bits/ml_sys.h>

long __ml_ret(long r);

#include "time_clock.h"
#include "time_calendar.h"
#include "time_strftime.h"
#include "time_strptime.h"
#include "time_itimer.h"
#include "time_getdate.h"
