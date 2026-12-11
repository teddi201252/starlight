#pragma once
// The dictation (docs/gamepad-desktop-plan.md, phase 7; peos/dictation.h):
// one at a time, for the field that has the keys: an app's text field, the
// app manager's search, Artemis's. Started from the keyboard on the screen
// (its key, R2) or from a keyboard (Caps+V held). While it goes on it looks
// at the service's connection each frame; with none it does nothing.

#include "starlight.h"
#include "window.h"

enum { SL_DICT_OFF = 0, SL_DICT_STARTING, SL_DICT_LISTENING, SL_DICT_WRITING };
enum { SL_DICT_T_APP = 1, SL_DICT_T_SEARCH, SL_DICT_T_HUB };

// The service and its model downloaded (a look at the files).
int sl_dict_available(void);
// A dictation for target (win: the app's window, SL_DICT_T_APP); from_osk:
// the keyboard on the screen shows its state, else the pill by the field.
// 0 when one goes on already, or the files are not there.
int sl_dict_start(sl_ctx_t *ctx, int target, sl_window_t *win, int from_osk);
// The listening ends: what was said is written (let go of R2 or Caps+V).
void sl_dict_stop(sl_ctx_t *ctx);
// Ended now, nothing written.
void sl_dict_cancel(sl_ctx_t *ctx, const char *why);
int sl_dict_state(void);
// Each frame: nothing when no dictation goes on.
void sl_dict_tick(sl_ctx_t *ctx);
// The pill by the field (a dictation not from the keyboard on the screen).
void sl_dict_render(sl_ctx_t *ctx);
// Caps+V, from the input: pressed (1) or let go (0).
void sl_dict_key(sl_ctx_t *ctx, int pressed);
