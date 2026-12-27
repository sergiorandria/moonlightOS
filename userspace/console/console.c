/*
 * console.c - Console Service Implementation
 *
 * Text rendering and buffer management for MoonlightOS.
 * Receives input from GUI, outputs rendering commands to GUI.
 * Provides text I/O interface to TTY service.
 */

#include "console.h"
#ifdef __riscv
#include "../lib/moonlight.h"
#endif
#include "services/ipc_helpers.h"
#include "services/ipc_protocol.h"
#include <stdint.h>

#include "console_state.h"
#include "console_run.h"
#include "console_lifecycle.h"
#include "console_rpc.h"
#include "console_write.h"
#include "console_ansi.h"
#include "console_screen.h"
#include "console_render.h"
