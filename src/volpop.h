#pragma once

// The volume from the top bar (docs/release-1.0.0-plan.md, phase 20): a click
// on its symbol opens a card under it with a vertical slider, the level and
// mute. The wheel on the symbol or on the card changes it too.

#include "starlight_internal.h"

// A click: 1 if the symbol or the card took it (one elsewhere closes the card).
int sl_volpop_handle_click(sl_ctx_t *ctx, uint32_t x, uint32_t y);
int sl_volpop_open(void);
uint8_t sl_volpop_held(void);                   // the slider held down: the mouse is its own
void sl_volpop_drag(sl_ctx_t *ctx, uint32_t y);
void sl_volpop_release(sl_ctx_t *ctx, uint32_t y);
int sl_volpop_wheel(sl_ctx_t *ctx, uint32_t x, uint32_t y, int32_t delta);   // 1: taken
int sl_volpop_handle_key(sl_ctx_t *ctx, const peos_input_event_t *ev);
int sl_volpop_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y);   // -1: not ours
// The level changed (from anywhere): the open card shows it.
void sl_volpop_changed(sl_ctx_t *ctx);
void sl_volpop_render(sl_ctx_t *ctx);
