/*
 * v2_main_faillabel.h - demo failure wipe and denial path.
 *
 * Verbatim split from cryptblk/v2_main.c; included only inside cryptblk_main after the demo_fail label. Not standalone: uses cryptblk_main locals.
 */
#ifndef CRYPTBLK_MAIN_FAILLABEL_H
#define CRYPTBLK_MAIN_FAILLABEL_H

    crypt_wipe(seed, sizeof(seed));
    cr_demo_fail(&st);

#endif /* CRYPTBLK_MAIN_FAILLABEL_H */
