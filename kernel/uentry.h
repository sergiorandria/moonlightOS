/* kernel/uentry.h - symbols shared between the S-mode kernel (kboot.c)
 * and the U-mode demo image (user.c).
 *
 * One declaration site, so both translation units are checked against it
 * (-Wmissing-prototypes / -Wmissing-variable-declarations stay clean).
 * Declarations only: user.c may not define globals through this header,
 * see the Stage-1 constraint at the top of user.c. */
#ifndef V2_UENTRY_H
#define V2_UENTRY_H

#include <stdint.h>

void user_a_main(void);
void user_b_main(void);
void mem_server_main(void);
void test_cap_thread(void);
int user_stacks_init(void); /* 0 ok, -1 a registration was rejected (R1.1) */

#endif /* V2_UENTRY_H */
