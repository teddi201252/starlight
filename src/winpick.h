#pragma once

// The windows of an app that has more than one (design/piu-finestre): a click
// on its tile in the dock opens a card beside it with a small picture of each;
// one comes in front, one closes with its cross, "New" opens another.

#include "focus.h"
#include "starlight_internal.h"

void sl_winpick_show(sl_ctx_t *ctx, size_t item);
void sl_winpick_close(sl_ctx_t *ctx);
int sl_winpick_open(void);
// The press before this release closed the card of that app: its tile does
// not open it again.
int sl_winpick_just_closed(size_t item);
int sl_winpick_covers(uint32_t x, uint32_t y);
// A press: 1 if the card took it. One elsewhere closes it, and does nothing
// else (but on the dock).
int sl_winpick_handle_click(sl_ctx_t *ctx, uint32_t x, uint32_t y);
int sl_winpick_handle_key(sl_ctx_t *ctx, const peos_input_event_t *ev);
int sl_winpick_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y);   // -1: not ours
int sl_winpick_focus_items(sl_focus_list_t *l);                 // the controller's ring: 1 while open
void sl_winpick_tick(sl_ctx_t *ctx);                            // a window came, went or changed: the card follows
void sl_winpick_render(sl_ctx_t *ctx);
