#pragma once
// A recording of the screen (docs/release-1.0.0-plan.md, phase 17;
// design/schermate): the region chosen with the screenshot tool (shot.c),
// into a WebM video in /videos. A process of its own encodes it
// (peos/screenrec.h); Starlight gives it the composed frame's pixels in
// shared memory, only when the region changed and at most 30 times a second,
// with the pointer drawn on them. The line around the region and the time in
// the top bar are drawn after that copy, with what they cover put back at the
// next frame's start (as the software pointer): they are never in the video.

#include "starlight.h"

#define SL_REC_SYSTEM 1u   // the sounds asked: what the computer plays
#define SL_REC_MIC 2u      // the microphone

void sl_rec_start(sl_ctx_t *ctx, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t sound);
// Recording now (not while the file is being closed).
int sl_rec_active(void);
// Ended by the user: the notification comes when the file is closed.
void sl_rec_stop(sl_ctx_t *ctx, const char *why);
// Ended, and the file waited for (5 s at most): before the power goes.
void sl_rec_finish(sl_ctx_t *ctx, const char *why);
void sl_rec_tick(sl_ctx_t *ctx);
void sl_rec_wake(void);
// The frame's start: what the line and the time covered, back in its place.
void sl_rec_frame_begin(sl_ctx_t *ctx);
// Composed, nothing over it yet: the region to the process, when it is due.
void sl_rec_frame(sl_ctx_t *ctx, int changed);
void sl_rec_render(sl_ctx_t *ctx);
// The time in the top bar: a click on it stops (1: it was there).
int sl_rec_click(sl_ctx_t *ctx, uint32_t x, uint32_t y);
int sl_rec_cursor(uint32_t x, uint32_t y);
// A rounded rectangle (a disc: hx = hy = r) of colour rgb centred at cx,cy,
// half sizes hx,hy, its edge smooth, with a glow of that many px around it.
void sl_rec_shape(sl_ctx_t *ctx, float cx, float cy, float hx, float hy, float r, float glow, const uint8_t rgb[3]);
// The red of "recording" on an accent surface: darker when that is light, the
// letters' colour when it is red itself.
void sl_rec_red(int on_accent, uint8_t rgb[3]);
