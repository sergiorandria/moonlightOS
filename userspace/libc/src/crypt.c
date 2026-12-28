/* libc crypt: SHA-256/SHA-512 password hashing ($5$/$6$,
 * Ulrich Drepper⣿SHA-crypt) plus traditional DES setkey/encrypt.
 * Self-contained (local SHA-256/512 cores); every declared entry
 * point is fully implemented. */
#include <crypt.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <stdint.h>
#include "crypt_sha256.h"
#include "crypt_sha512.h"
#include "crypt_b64.h"
#include "crypt_setting.h"
#include "crypt_sha_crypt.h"
#include "crypt_api.h"
#include "crypt_des_tables.h"
#include "crypt_des.h"
