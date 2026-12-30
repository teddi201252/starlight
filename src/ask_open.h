#pragma once

// "Open it?" for an app that is not among the installed ones (design/apri-app;
// docs/release-1.0.0-plan.md, phase 21, question 15): its name, the folder it
// is in, what it may do and which folders it may use, Cancel and Open. It is
// Starlight's own, over every window, on a veil: while it shows, the mouse,
// the keys and the controllers are all its, and no app gets them.

#include "focus.h"
#include "peos/path_scope_abi.h"
#include "starlight_input.h"
#include "starlight_internal.h"

typedef struct {
    char title[64];                     // as its app.ini or its String.lang says it
    char folder[256];                   // where it is: always shown
    uint64_t caps;
    peos_path_grant_t paths[PEOS_PATH_MAX_GRANTS];
    uint32_t path_count;
    uint8_t own_folder;                 // its app.ini names no folder: only its own (and the window's few files)
} sl_ask_open_t;

// Asks; answer is called once, with 1 (Open) or 0. 0: another question is
// there already, this one is not asked.
int sl_ask_open(sl_ctx_t *ctx, const sl_ask_open_t *what, void (*answer)(sl_ctx_t *ctx, int yes));
int sl_ask_open_busy(void);
// The input of this frame: 1 when all of it was the question's. A key that
// was down before it, or that closed it, is sorted out of `in` too.
int sl_ask_open_input(sl_ctx_t *ctx, sl_input_frame_t *in);
int sl_ask_open_cursor(const sl_ctx_t *ctx, uint32_t x, uint32_t y);   // -1: not shown
void sl_ask_open_render(sl_ctx_t *ctx);
int sl_ask_open_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);        // 1: shown, its two buttons alone
