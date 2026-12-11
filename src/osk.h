#pragma once
// The keyboard on the screen (docs/gamepad-desktop-plan.md, phase 4;
// design/starlight-gamepad/, "La tastiera sullo schermo"). It opens when a
// text field takes the keyboard after a controller's command: a field of
// the app in front (a SLUI text field or area), or the app manager's search
// chosen with the ring. Its keys are the chosen layout's (keyboard_layout.c:
// the same key codes as the keyboard, with Shift when needed), so it types
// as the real keyboard does, with the same events. The ring moves on its
// keys; A types the one under it, B deletes, X is a space, Menu Enter, LT
// the capitals, Y hides it. The mouse can click its keys too. It closes
// when the field loses the keyboard.

#include "starlight_internal.h"
#include "starlight_input.h"
#include "focus.h"

// Once a frame, after the input is read: opens or closes it, and a click on
// one of its keys becomes that key's events in `in` (the click itself is
// then nobody else's).
void sl_osk_input(sl_ctx_t *ctx, sl_input_frame_t *in);
int sl_osk_open(void);
// The pointer over it (-1: not over it); the key under it lit.
int sl_osk_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y);
// Its keys for the ring (modal while open).
int sl_osk_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);
// A layer: the keyboard and what the buttons do.
void sl_osk_render(sl_ctx_t *ctx);
// The dictation's state changed (dictate.c): the field's row again.
void sl_osk_dictation_changed(sl_ctx_t *ctx);
