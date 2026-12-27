/*
 * ex_render.h - type column text and row icon selection.
 *
 * Verbatim split from explorer.h; included only by that header. Not
 * standalone: shares the node model and geometry defined in earlier
 * unity headers.
 */
#ifndef EX_RENDER_H
#define EX_RENDER_H

/* ---- row text and art -------------------------------------------------- */

/* Explorer type column, derived from the node name so the node table stays
 * the single source of truth for what an entry is. "Directory" is the Linux
 * word for a folder; there is no drive type here because the tree starts at
 * the filesystem root rather than at a drive letter. */
static inline const char *ex_type_name(uint32_t id)
{
    const char *s = ex_name(id);
    uint32_t n = 0;
    if (ex_kind(id) == (uint8_t)EX_KIND_FOLDER || ex_kind(id) == (uint8_t)EX_KIND_ROOT)
        return "Directory";
    while (s[n] != '\0' && n < 64u) /* bound: 64 */
        n++;
    if (n >= 4u && s[n - 4u] == '.' && s[n - 1u] == 't')
        return "Text Document";
    if (n >= 4u && s[n - 4u] == '.' && s[n - 1u] == 'g')
        return "Log File";
    return "File";
}

/* A row icon: the folder or the document from icons.h, so a row and the
 * desktop shortcut use the same art. */
static inline const char *const *ex_icon_art(uint32_t id)
{
    return ex_is_folder(id) ? icon_folder : icon_file;
}

#endif /* EX_RENDER_H */
