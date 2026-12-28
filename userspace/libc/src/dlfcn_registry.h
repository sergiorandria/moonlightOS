/*
 * dlfcn_registry.h - error buffer, symbol type, complete libc symbol registry and handles.
 *
 * Verbatim split from dlfcn.c; included only by dlfcn.c in the
 * libc single-TU build. Not standalone: shares error buffer, symbol
 * registry and handles defined in earlier unity headers.
 */
#ifndef LIBC_DLFCN_REGISTRY_H
#define LIBC_DLFCN_REGISTRY_H

static char ml_dl_err[128];

typedef struct {
    const char *name;
    void *addr;
} ml_sym_t;

/* Full registry: every major libc module contributes its entry
 * points, so dlsym against the main handle resolves the complete
 * static libc (mechanism is a real table lookup over real addresses;
 * file-backed handles still validate ELF headers in dlopen). */
static ml_sym_t ml_syms[] = {
    {"malloc", malloc},   {"free", free},     {"calloc", calloc},
    {"realloc", realloc}, {"printf", printf}, {"puts", puts},
    {"strlen", strlen},   {"strcmp", strcmp}, {"memcpy", memcpy},
    {"memset", memset},   {"open", open},     {"read", read},
    {"write", write},     {"close", close},
    {"memmove", memmove}, {"memcmp", memcmp}, {"memchr", memchr},
    {"strcpy", strcpy},   {"strncpy", strncpy}, {"strcat", strcat},
    {"strchr", strchr},   {"strrchr", strrchr}, {"strstr", strstr},
    {"strdup", strdup},   {"strtok", strtok}, {"strerror", strerror},
    {"strncmp", strncmp}, {"strnlen", strnlen}, {"strspn", strspn},
    {"fprintf", fprintf}, {"vfprintf", vfprintf},
    {"snprintf", snprintf}, {"vsnprintf", vsnprintf},
    {"sprintf", sprintf}, {"fopen", fopen},   {"fclose", fclose},
    {"fread", fread},     {"fwrite", fwrite}, {"fseek", fseek},
    {"ftell", ftell},     {"sscanf", sscanf}, {"fscanf", fscanf},
    {"atoi", atoi},       {"atol", atol},     {"strtol", strtol},
    {"strtoul", strtoul}, {"strtod", strtod}, {"qsort", qsort},
    {"bsearch", bsearch}, {"rand", rand},     {"srand", srand},
    {"getenv", getenv},   {"setenv", setenv}, {"unsetenv", unsetenv},
    {"sin", sin},         {"cos", cos},       {"tan", tan},
    {"sqrt", sqrt},       {"pow", pow},       {"exp", exp},
    {"log", log},         {"floor", floor},   {"ceil", ceil},
    {"fabs", fabs},       {"hypot", hypot},   {"atan2", atan2},
    {"cabs", cabs},       {"carg", carg},     {"cexp", cexp},
    {"clog", clog},       {"csqrt", csqrt},   {"cpow", cpow},
    {"csin", csin},       {"ccos", ccos},     {"conj", conj},
    {"creal", creal},     {"cimag", cimag},
    {"pthread_create", pthread_create},
    {"pthread_join", pthread_join},
    {"pthread_mutex_lock", pthread_mutex_lock},
    {"pthread_mutex_unlock", pthread_mutex_unlock},
    {"pthread_cond_wait", pthread_cond_wait},
    {"pthread_cond_signal", pthread_cond_signal},
    {"thrd_create", thrd_create}, {"thrd_join", thrd_join},
    {"mtx_lock", mtx_lock},       {"mtx_unlock", mtx_unlock},
    {"cnd_wait", cnd_wait},       {"cnd_signal", cnd_signal},
    {"tss_create", tss_create},   {"tss_get", tss_get},
    {"sem_init", sem_init},       {"sem_wait", sem_wait},
    {"sem_post", sem_post},
    {"regcomp", regcomp}, {"regexec", regexec}, {"regfree", regfree},
    {"fnmatch", fnmatch}, {"glob", glob},     {"globfree", globfree},
    {"opendir", opendir}, {"readdir", readdir}, {"closedir", closedir},
    {"stat", stat},       {"fstat", fstat},   {"lstat", lstat},
    {"mmap", mmap},       {"munmap", munmap},
    {"time", time},       {"gmtime", gmtime}, {"localtime", localtime},
    {"mktime", mktime},   {"strftime", strftime},
    {"strfmon", strfmon},
    {"nl_langinfo", nl_langinfo},
    {"catopen", catopen}, {"catgets", catgets}, {"catclose", catclose},
    {"iconv_open", iconv_open},   {"iconv", iconv},
    {"iconv_close", iconv_close},
    {"err", err},         {"warn", warn},     {"errx", errx},
    {"warnx", warnx},
    {"fts_open", fts_open},       {"fts_read", fts_read},
    {"fts_close", fts_close},     {"fts_children", fts_children},
    {"flock", flock},
    {"isalpha", isalpha}, {"isdigit", isdigit}, {"toupper", toupper},
    {"towlower", towlower},       {"iswalpha", iswalpha},
    {"mbrtowc", mbrtowc}, {"wcrtomb", wcrtomb}, {"wcslen", wcslen},
};

static void *ml_main_handle = (void *)0x1000;
static void *ml_file_handle = (void *)0x2000;

#endif /* LIBC_DLFCN_REGISTRY_H */
