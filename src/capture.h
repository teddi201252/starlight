#pragma once
// Screen capture for the apps (docs/media-plan.md, phase 6, step 2 b; SLUI
// SDK 1.0.34; the shared memory in peos/capture.h). Only an app whose
// process holds "screen.capture" (the app host checks it):
//   "HOST CAPTURE_LIST tw th": the whole screen and the open windows in the
//     dock's order, each with a thumbnail, in a shared memory region;
//   "HOST CAPTURE_START source fps max_w max_h" / "HOST CAPTURE_STOP": the
//     frames of one source in a three-slot ring, a new one only when the
//     source changed and no sooner than 1/fps after the last one;
//   "HOST CAPTURE_ACK": the app read a frame Starlight was holding back.
//
// No work at rest: a window's frames come from what its cache gets anew
// (sl_capture_window_drawn, as the window is drawn), the screen's from the
// frame's damage; a change too early is kept and one wake is asked for its
// time (sl_wake_at), never a periodic timer.

#include <stddef.h>
#include <stdint.h>

#include "starlight.h"

typedef struct sl_window sl_window_t;

// From the app host (app: the app's userdata, it lives as long as Starlight).
void sl_capture_list(sl_ctx_t *ctx, void *app, uint32_t tw, uint32_t th);
// The inside of a window made small, for Starlight itself (winpick.c): tw x th
// all covered, from its top left, 0xFFRRGGBB. 0: not drawn yet.
int sl_capture_window_thumb(const sl_ctx_t *ctx, const sl_window_t *win, uint32_t *dst, uint32_t tw, uint32_t th);
void sl_capture_start(sl_ctx_t *ctx, void *app, uint32_t source, uint32_t fps, uint32_t max_w, uint32_t max_h);
void sl_capture_stop(void *app);
void sl_capture_ack(void *app);
// The app ended: its regions freed, nothing told.
void sl_capture_app_gone(void *app);

// From the windows: the cache of win got these pixels anew (x, y from the
// inside's top left), and a window went (its capture ends).
void sl_capture_window_drawn(const sl_window_t *win, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
void sl_capture_window_gone(uint32_t serial);

// Once a frame, after it is composed and before the pointer is drawn on it
// (each capture draws its own: a window's only when the pointer is over it):
// screen_changed when the frame has damage besides the pointer's. The
// captures that are due copy their frame and tell their app.
void sl_capture_frame(sl_ctx_t *ctx, int screen_changed);

// In starlight_windows.c: the windows that can be shared, in the dock's
// order (bundles[i]: the app's bundle folder, "" for none), and a window by
// its serial (NULL when it went).
size_t sl_windows_capture_order(const sl_ctx_t *ctx, sl_window_t **out, const char **bundles, size_t max);
sl_window_t *sl_window_by_serial(uint32_t serial);

// In app_host.c: a line to the app (when it said hello), its process.
void sl_app_host_line(void *app, const char *line, size_t len);
int64_t sl_app_host_pid(const void *app);
