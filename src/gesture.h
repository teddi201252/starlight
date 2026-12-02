#pragma once
// The mouse gestures in Starlight (docs/gesture-plan.md, phase 3;
// design/gesture/): Caps held and the pointer moved draws a trail; when
// Caps is let go the trace is read (libpeos, peos/gesture.h) and a sign
// says what it was.
#include "starlight.h"
#include "starlight_input.h"

// The input of a frame (after the pointer moved): starts, follows and ends
// a gesture. 1 while a gesture is drawn: the mouse's moves are its, not the
// apps' (the caller takes them out of the frame); 2 when it just ended: what
// is under the pointer now should know (the caller counts it as a move).
int sl_gesture_input(sl_ctx_t *ctx, sl_input_frame_t *frame);
// Every frame: the sign's time.
void sl_gesture_tick(sl_ctx_t *ctx);
// The layer: the trail and the sign, in the damage only.
void sl_gesture_render(sl_ctx_t *ctx);
// When the sign goes.
void sl_gesture_wake(void);
