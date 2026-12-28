/*
 * v2_main_boot.h - boot ruleset v0 initialization.
 *
 * Verbatim split from firewall/v2_main.c; included only inside firewall_main in v2_main.c. Not standalone: uses firewall_main locals.
 */
#ifndef FIREWALL_BOOT_H
#define FIREWALL_BOOT_H

    /* Boot ruleset v0: DNS out, HTTPS to Ask, everything else DENY.
     * Sized FW_MAX_RULES so a validated reload can swap in place. */
    fw_rule_t rules[FW_MAX_RULES];
    unsigned long nrules = 3;

    rules[0] = (fw_rule_t){.src_qube = 0,
                           .proto = (unsigned long)FW_PROTO_UDP,
                           .dport = 53,
                           .verdict = FW_ALLOW};
    rules[1] = (fw_rule_t){.src_qube = 0,
                           .proto = (unsigned long)FW_PROTO_TCP,
                           .dport = 443,
                           .verdict = FW_ASK};
    rules[2] = (fw_rule_t){.src_qube = FW_ANY_QUBE,
                           .proto = (unsigned long)FW_ANY_PROTO,
                           .dport = (unsigned long)FW_ANY_PORT,
                           .verdict = FW_DENY};

#endif /* FIREWALL_BOOT_H */
