#pragma once

// "Scegli una cartella per ..." (design/scegli-un-file/, Cartella;
// docs/release-1.0.0-plan.md, phase 21, question 16): an app asks for a
// folder or a file of the user's, the user chooses it here and gives it, or
// not. The window is Starlight's, over everything, on a veil: the asking app
// gets none of the mouse and the keys, and learns only the answer.
//
// Starlight draws the title, the sentence that says what is given, and the
// two buttons; the places and the rows in the middle are drawn by a program
// of the system's it starts for this (apps/scegli.app), which may read the
// disk and nothing else, hosted without a frame as a widget is. That program
// only says which path is chosen; the path is checked here, written in the
// sentence, and that same one is given.

#include "focus.h"
#include "starlight_input.h"
#include "starlight_internal.h"

// Asks for app (its userdata), which gets EVENT GRANTED in any case.
void sl_pick_ask(sl_ctx_t *ctx, void *app, int files, uint32_t rights, const char *exts, const char *start);
int sl_pick_busy(void);
int sl_pick_hosts(const void *userdata);              // it is the program in the middle
void sl_pick_at(sl_ctx_t *ctx, const char *path);     // what it says is chosen
int sl_pick_mark(const sl_ctx_t *ctx, const void *userdata);   // its picture changed: 1 when it is it
int sl_pick_input(sl_ctx_t *ctx, sl_input_frame_t *in);        // 1: the frame was all the window's
void sl_pick_tick(sl_ctx_t *ctx);
void sl_pick_wake(void);
int sl_pick_cursor(const sl_ctx_t *ctx, uint32_t x, uint32_t y);   // -1: not shown
void sl_pick_render(sl_ctx_t *ctx);
int sl_pick_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);
