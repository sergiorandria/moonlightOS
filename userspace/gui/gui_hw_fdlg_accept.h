/*
 * gui_hw_fdlg_accept.h - common file dialog path resolution and accept.
 *
 * Verbatim split from gui_hw_modals.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_FDLG_ACCEPT_H
#define GUI_HW_FDLG_ACCEPT_H

/* Resolve the field/selction into fdlg_result. 1 = acceptable (the caller
 * closes OK), 0 = not yet (folder navigation may have happened). */
static int fdlg_accept(void)
{
    char chosen[CHROME_FDLG_NAME_MAX + 1];
    uint32_t n = 0, i, count;
    uint32_t sel_id = EX_NONE;

    count = ex_child_count(&fdlg_ex, fdlg_ex.folder);
    if (fdlg_sel >= 0 && (uint32_t)fdlg_sel < count)
        sel_id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, (uint32_t)fdlg_sel);

    /* Enter on a selected folder navigates into it (open mode idiom),
     * unless the user typed a different name over it. */
    if (sel_id != (uint32_t)EX_NONE && ex_is_folder(sel_id))
    {
        const char *nm = ex_name(sel_id);
        uint32_t k = 0;
        int match = 1;
        while (k < fdlg_len && nm[k] != '\0')
        {
            if (nm[k] != fdlg_name[k])
                match = 0;
            k++;
        }
        if (nm[k] != '\0')
            match = 0;
        if (fdlg_len == 0u || match)
        {
            ex_goto(&fdlg_ex, sel_id);
            fdlg_sel = -1;
            fdlg_set_field("");
            frame_dirty = 1;
            return 0;
        }
    }

    if (fdlg_len > 0u)
    {
        for (i = 0; i < fdlg_len; i++) /* bound: NAME_MAX */
            chosen[n++] = fdlg_name[i];
    }
    else if (sel_id != (uint32_t)EX_NONE && !ex_is_folder(sel_id))
    {
        const char *nm = ex_name(sel_id);
        while (nm[n] != '\0' && n < (uint32_t)CHROME_FDLG_NAME_MAX) /* bound: NAME_MAX */
            n++;
        for (i = 0; i < n; i++) /* bound: NAME_MAX */
            chosen[i] = nm[i];
    }
    if (n == 0u)
        return 0;
    chosen[n] = '\0';

    if (fdlg_mode == GUI_FDLG_OPEN && chosen[0] != '/')
    {
        /* A relative name must be a live file in this folder. An absolute
         * path is taken as typed: the dialog's tree is the fixed explorer
         * table, while real files live in the shell's table, and the
         * readback capture surfaces the shell's own verdict. */
        const char *base = chosen;
        const char *p = chosen;
        uint32_t r;
        int found = 0;
        while (*p != '\0')
        {
            if (*p == '/')
                base = p + 1;
            p++;
        }
        for (r = 0; r < count; r++) /* bound: folder children */
        {
            uint32_t id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, r);
            const char *nm = ex_name(id);
            uint32_t k = 0;
            if (ex_is_folder(id))
                continue;
            while (nm[k] != '\0' && base[k] != '\0' && nm[k] == base[k])
                k++;
            if (nm[k] == '\0' && base[k] == '\0')
            {
                found = 1;
                break;
            }
        }
        if (!found)
            return 0;
    }

    /* Build the result path: a leading '/' is taken as typed. */
    fdlg_result_len = 0u;
    if (chosen[0] != '/')
    {
        char path[64];
        ex_path(&fdlg_ex, path, (uint32_t)sizeof(path));
        for (i = 0; path[i] != '\0' && fdlg_result_len < sizeof(fdlg_result) - 1u; i++)
            fdlg_result[fdlg_result_len++] = path[i]; /* bound: result cap */
        if (fdlg_result_len > 0u && fdlg_result[fdlg_result_len - 1u] != '/' &&
            fdlg_result_len < sizeof(fdlg_result) - 1u)
            fdlg_result[fdlg_result_len++] = '/';
    }
    for (i = 0; chosen[i] != '\0' && fdlg_result_len < sizeof(fdlg_result) - 1u; i++)
        fdlg_result[fdlg_result_len++] = chosen[i]; /* bound: result cap */
    fdlg_result[fdlg_result_len] = '\0';
    return fdlg_result_len > 0u;
}

static void fdlg_try_accept(void)
{
    if (fdlg_accept())
        fdlg_close(GUI_FDLG_OK);
    frame_dirty = 1;
}

#endif /* GUI_HW_FDLG_ACCEPT_H */
