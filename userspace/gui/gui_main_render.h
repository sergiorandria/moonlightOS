/*
 * gui_main_render.h - render-message drain and RPC dispatch.
 *
 * Verbatim split from gui_hw.c; included only inside gui_main in gui_hw.c. Not standalone: uses gui_main notify locals.
 */
#ifndef GUI_MAIN_RENDER_H
#define GUI_MAIN_RENDER_H

        /* Render drain: the console posts FILL/PUTS/CURSOR/SCROLL and the
         * demo client posts WM calls here; neither RECVs (client calls get
         * a reply on the sender's endpoint). WAIT returns instantly while
         * our endpoint has backlog (0x10 = queued); only this thread RECVs
         * ep 10, so one blocking RECV per wake is race-free. */
        if ((unsigned long)notify & 0x10UL)
        {
            uint64_t m[4] = {0, 0, 0, 0};
            unsigned long sender = 0;
            /* Every wire message is at most V2_MSG_MAX (4) words. RECV
             * returns the sender's word count; the zero-filled tail keeps
             * the unused lanes harmless for the shorter tags. */
            if (gui_render_recv(m, &sender) > 0)
                gui_rpc_dispatch(m, sender);
        }

#endif /* GUI_MAIN_RENDER_H */
