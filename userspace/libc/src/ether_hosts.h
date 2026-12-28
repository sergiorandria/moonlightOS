/*
 * ether_hosts.h - ethers line parsing and host lookups.
 *
 * Verbatim split from ether.c; included only by ether.c in the libc
 * single-TU build. Not standalone: shares hex helper defined in
 * earlier unity headers.
 */
#ifndef LIBC_ETHER_HOSTS_H
#define LIBC_ETHER_HOSTS_H

int ether_line(const char *line, struct ether_addr *addr, char *hostname) {
    const char *p;
    char tmp[18];
    int i = 0;
    if (!line || !addr || !hostname) return -1;
    while (*line == ' ' || *line == '\t') line++;
    if (*line == '#' || *line == '\0' || *line == '\n') return -1;
    /* /etc/ethers format: address first, hostname second. */
    p = line;
    {
        int k = 0;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && k < 17)
            tmp[k++] = *p++;
        tmp[k] = '\0';
        if (!ether_aton_r(tmp, addr)) return -1;
    }
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0' || *p == '\n') return -1;
    while (*p && *p != ' ' && *p != '\t' && *p != '\n' && i < 255) {
        hostname[i] = *p;
        i++;
        p++;
    }
    hostname[i] = '\0';
    return 0;
}

int ether_hostton(const char *hostname, struct ether_addr *addr) {
    FILE *fp;
    char line[512], name[256];
    struct ether_addr a;
    if (!hostname || !addr) return -1;
    fp = fopen("/etc/ethers", "r");
    if (!fp) return -1;
    while (fgets(line, sizeof(line), fp)) {
        if (ether_line(line, &a, name) != 0) continue;
        if (strcmp(name, hostname) == 0) {
            *addr = a;
            fclose(fp);
            return 0;
        }
    }
    fclose(fp);
    return -1;
}

int ether_ntohost(char *hostname, const struct ether_addr *addr) {
    FILE *fp;
    char line[512], name[256];
    struct ether_addr a;
    if (!hostname || !addr) return -1;
    fp = fopen("/etc/ethers", "r");
    if (!fp) return -1;
    while (fgets(line, sizeof(line), fp)) {
        if (ether_line(line, &a, name) != 0) continue;
        if (memcmp(a.ether_addr_octet, addr->ether_addr_octet, 6) == 0) {
            strcpy(hostname, name);
            fclose(fp);
            return 0;
        }
    }
    fclose(fp);
    return -1;
}

#endif /* LIBC_ETHER_HOSTS_H */
