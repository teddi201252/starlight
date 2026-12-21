#pragma once
// The screenshot tool (docs/release-1.0.0-plan.md, phase 15; design/schermate):
// Caps+F freezes the screen and shows a box to choose, its four corners
// moved with the mouse (the whole box dragged from inside), the screen
// dimmed outside it; from each corner a cord to the screen's corner that
// swings like an elastic when the corner moves (a damped spring, worked out
// only while something moves). Enter (or Scatta) saves the box, Esc cancels.
// Caps+Shift+F and Print save the whole screen without asking. The picture
// goes to /pictures, named by the date and time, and a notification says
// so (a click opens it in Orion). All of it from the skin: corners, cords,
// bar and buttons are the theme's surfaces and its accent.

#include "starlight.h"
#include "starlight_input.h"

// Asked by a key: whole 0 the box to choose, 1 the whole screen at once.
void sl_shot_start(sl_ctx_t *ctx, int whole);
// Open (the box shown, or the screen about to be frozen): its input is all.
int sl_shot_active(void);
// The frame's input while active: the keys, the mouse.
void sl_shot_input(sl_ctx_t *ctx, const sl_input_frame_t *in);
// Once a frame, composed and before the pointer: the screen frozen when asked.
void sl_shot_frame(sl_ctx_t *ctx);
// The layer: the frozen screen, the veil, the box, the cords, the bar.
void sl_shot_render(sl_ctx_t *ctx);
// The next frame while a cord swings.
void sl_shot_wake(void);
// The pointer over the box, a corner, a button; -1 when closed.
int sl_shot_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y);
