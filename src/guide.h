#pragma once
// The Guide button's panel (docs/gamepad-desktop-plan.md, phase 3;
// design/starlight-gamepad/, "Il tasto Guida"). The controller's Guide
// button opens it over everything, a veil on the rest: close the app in
// front, the desktop, the open apps (one chosen comes to the front), the
// volume, power off and restart (asked first, as from the system menu).
// While it is open no app gets the controllers: a game in front gets
// everything released and its vibration stops (gamepad.c); closed, the game
// gets them back. The controller's ring moves on its pieces (focus.h); the
// mouse works too. Guide again, B (Esc) or a click outside close it.

#include "starlight_internal.h"
#include "focus.h"

// Guide pressed: opened, or closed.
void sl_guide_toggle(sl_ctx_t *ctx);
int sl_guide_open(void);
// A click: 1 if the panel took it (open: every click is its own).
int sl_guide_handle_click(sl_ctx_t *ctx, uint32_t x, uint32_t y);
// Esc closes; while open no key reaches anything else (1: taken).
int sl_guide_handle_key(sl_ctx_t *ctx, const peos_input_event_t *ev);
// The pointer over the panel (-1: not open); the piece under it lit.
int sl_guide_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y);
// Its pieces for the ring (modal while open).
int sl_guide_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);
// The ring on the volume: left and right change it (1: done).
int sl_guide_adjust(sl_ctx_t *ctx, uint32_t id, int step);
// A layer: the veil and the panel.
void sl_guide_render(sl_ctx_t *ctx);
