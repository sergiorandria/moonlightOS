/*
 * console_ansi.h - ANSI escape-sequence parser.
 *
 * Verbatim split from console.c; included only by that translation
 * unit. Not standalone: shares console state, paint-run helpers and
 * RPC declarations defined in earlier unity headers.
 */
#ifndef CONSOLE_ANSI_H
#define CONSOLE_ANSI_H

/*
 * Process ANSI escape sequence
 */
void console_process_ansi(console_state_t *cons, char ch)
{
    if (cons->ansi_state == 1)
    { /* After ESC */
        if (ch == '[')
        {
            cons->ansi_state = 2;
            cons->ansi_param_count = 0;
            for (int i = 0; i < CONSOLE_ANSI_MAX_PARAMS; i++)
                cons->ansi_params[i] = 0;
        }
        else
        {
            cons->ansi_state = 0; /* Unknown sequence, reset */
        }
        return;
    }

    if (cons->ansi_state == 2)
    { /* Inside CSI sequence */
        if (ch >= '0' && ch <= '9')
        {
            /* Build parameter */
            if (cons->ansi_param_count < CONSOLE_ANSI_MAX_PARAMS)
            {
                cons->ansi_params[cons->ansi_param_count] = cons->ansi_params[cons->ansi_param_count] * 10 + (ch - '0');
            }
        }
        else if (ch == ';')
        {
            /* Next parameter. Cap at the last usable slot: the terminating
             * command consumes count+1 entries, so an uncapped count let a
             * long "1;1;..." sequence drive the SGR loop past
             * ansi_params[8] (S2). Extra parameters are dropped, which is
             * the terminal-safe behavior. */
            if (cons->ansi_param_count + 1 < CONSOLE_ANSI_MAX_PARAMS)
                cons->ansi_param_count++;
        }
        else
        {
            /* Command character. At most ANSI_MAX_PARAMS entries exist. */
            uint32_t param_count = cons->ansi_param_count + 1;
            if (param_count > CONSOLE_ANSI_MAX_PARAMS)
                param_count = CONSOLE_ANSI_MAX_PARAMS;

            switch (ch)
            {
            case 'H': /* Cursor position */
            case 'f':
                console_flush_run(cons);
                cons->cursor_y = cons->ansi_params[0] > 0 ? cons->ansi_params[0] - 1 : 0;
                cons->cursor_x = cons->ansi_params[1] > 0 ? cons->ansi_params[1] - 1 : 0;
                if (cons->cursor_y >= CONSOLE_HEIGHT)
                    cons->cursor_y = CONSOLE_HEIGHT - 1;
                if (cons->cursor_x >= CONSOLE_WIDTH)
                    cons->cursor_x = CONSOLE_WIDTH - 1;
                break;

            case 'J': /* Erase display */
                if (cons->ansi_params[0] == 2)
                {
                    console_clear(cons);
                }
                break;

            case 'm': /* Graphics mode (colors: flush, rest of run is stale) */
                console_flush_run(cons);
                for (uint32_t i = 0; i < param_count; i++)
                {
                    uint32_t param = cons->ansi_params[i];
                    if (param == 0)
                    { /* Reset */
                        cons->fg_color = COLOR_WHITE;
                        cons->bg_color = COLOR_BLACK;
                        cons->attr = 0;
                    }
                    else if (param >= 30 && param <= 37)
                    { /* Foreground */
                        cons->fg_color = param - 30;
                    }
                    else if (param >= 40 && param <= 47)
                    { /* Background */
                        cons->bg_color = param - 40;
                    }
                    else if (param == 1)
                    { /* Bold */
                        cons->attr |= ATTR_BOLD;
                    }
                }
                break;
            }

            cons->ansi_state = 0; /* End sequence */
        }
    }
}

#endif /* CONSOLE_ANSI_H */
