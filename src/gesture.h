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
// gestures.cfg changed (Settings): read again when the next gesture starts.
void sl_gesture_reload(void);

// A gesture's shape (peos/gesture.h's text) drawn in a box for an app
// (SLUI GESTURE): small (a line and its start, the list's), the trail with
// an arrow's head at its end (the one chosen), the trail (being recorded),
// or grey dots (one already used). The trails in the theme's neon, the
// others in rgb.
enum {
    SL_GESTURE_SHAPE_SMALL = 0,
    SL_GESTURE_SHAPE_ARROW = 1,
    SL_GESTURE_SHAPE_TRAIL = 2,
    SL_GESTURE_SHAPE_GREY = 3,
};
void sl_gesture_draw_shape(sl_ctx_t *ctx, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t style,
                           const uint8_t rgb[3], const char *text);
