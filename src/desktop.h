#pragma once

// The desktop layer (Soft UI plan, phase 6): the baked background with the
// top bar, the clock and the month calendar drawn on it, kept in a buffer as
// big as the screen. Restoring the desktop under a window is a row copy from
// it; each region is redrawn only when what it shows changes (the clock once
// a minute, the calendar at midnight, the bar on focus, address or volume).

#include "starlight.h"
#include "starlight_input.h"
#include "widget_layout.h"

#include <time.h>

// Build the layer from ctx->bg_frame (after it is baked) and point
// ctx->desk_frame at it. Safe to call again after the background changes.
void sl_desk_build(sl_ctx_t *ctx);
// Once a frame: redraws the regions whose data changed and marks them dirty.
void sl_desk_tick(sl_ctx_t *ctx);
// The battery as the poller last read it: percent (-1: none) and PEOS_BATTERY_*.
void sl_desk_battery(int32_t *pct, uint32_t *flags);
// The clock's next minute, the pill's end, the first start's hello.
void sl_desk_wake(const sl_ctx_t *ctx);
void sl_desk_free(sl_ctx_t *ctx);
// The local time as "hh:mm" (the timezone of settings.cfg).
void sl_desk_local_hhmm(const sl_ctx_t *ctx, char *out, size_t cap);
// The local date and time (the screenshots' names).
void sl_desk_local_tm(const sl_ctx_t *ctx, struct tm *out);
// Where the bar's things on the right begin (the music's pill, the network...); 0: not drawn yet.
int32_t sl_desk_bar_left(void);
// The network in words (the address, or "asking", "offline"): 1 with an address.
int sl_desk_net_text(char *out, size_t cap);

// The widgets answer the mouse on the desktop (outside windows and dock):
// hover lights them, a click is their shortcut, the volume follows a drag
// and the wheel. covered: something else is under the mouse.
void sl_desk_hover(sl_ctx_t *ctx, const sl_input_frame_t *in, uint8_t covered);
int sl_desk_press(sl_ctx_t *ctx, const sl_input_frame_t *in);    // 1: a widget took it
uint8_t sl_desk_held(void);                                      // a widget is held down
void sl_desk_drag(sl_ctx_t *ctx, const sl_input_frame_t *in);
void sl_desk_release(sl_ctx_t *ctx, const sl_input_frame_t *in);
int sl_desk_wheel(sl_ctx_t *ctx, const sl_input_frame_t *in);    // 1: taken
void sl_desk_let_go(sl_ctx_t *ctx);
void sl_desk_open(sl_ctx_t *ctx, int i);                         // what a click on PeOS's widget i opens

// The widgets (docs/release-1.0.0-plan.md, phase 18): this file draws them,
// widgets.c keeps the list, the changing of it and those of the apps.
enum { SL_DW_CLOCK = 0, SL_DW_CAL, SL_DW_VOL, SL_DW_CPU, SL_DW_NET, SL_DW_COUNT, SL_DW_APP = SL_DW_COUNT };
#define SL_WG_PEOS "peos:"
void sl_desk_widget_size(int kind, uint32_t *w, uint32_t *h);
uint32_t sl_desk_widgets_default(const sl_ctx_t *ctx, sl_wg_item_t *items);   // the desktop as it comes
void sl_desk_widget_room(const sl_ctx_t *ctx, sl_wg_rect_t *r);               // where they may be
int sl_desk_widget_at(int32_t x, int32_t y);                                  // the one there, or -1
void sl_desk_item_shape(const sl_wg_item_t *it, sl_wg_rect_t *r, uint32_t *radius);
void sl_desk_item_draw(sl_ctx_t *ctx, const sl_wg_item_t *it, uint8_t *px, size_t stride, const sl_wg_rect_t *r,
                       const sl_wg_rect_t *clip, int dark);
void sl_desk_relayout(sl_ctx_t *ctx);                                         // the list changed
void sl_desk_repaint_rect(sl_ctx_t *ctx, const sl_wg_rect_t *r);              // a widget's place again
// The volume, mute and screen light keys: 1 when taken.
int sl_desk_handle_key(sl_ctx_t *ctx, const peos_input_event_t *ev);
// The system volume (0..100), and setting it as the volume widget does
// (save: written to audio.cfg, at the end of a drag).
int32_t sl_desk_volume_level(void);
void sl_desk_volume_set_level(sl_ctx_t *ctx, int32_t v, uint8_t save);
// Mute, or back to the level before it (the mute key, the volume's card).
void sl_desk_volume_mute(sl_ctx_t *ctx);
uint8_t sl_desk_volume_muted(void);
// Where the volume's symbol and number are in the top bar: 0 when not shown.
int sl_desk_volume_place(int32_t *x0, int32_t *x1);
// The vessel moved (the volume widget dragged about): its water with it.
void sl_desk_water_shake(sl_ctx_t *ctx, int32_t dx, int32_t dy);
// The pill those keys show at the bottom of the screen, for a moment (a layer).
void sl_desk_pill_render(sl_ctx_t *ctx);
// The hand over a widget, or -1.
int sl_desk_cursor(uint32_t x, uint32_t y);

// The top bar's height: the time at its right opens the notification centre.
// The top bar's height: soft's 44, or the skin's "metrics bar h=" (phase 14).
extern uint32_t g_sl_bar_h;
#define SL_DESK_BAR_HEIGHT g_sl_bar_h
// Where the time in the top bar starts (its left edge); 0 before it is drawn.
uint32_t sl_desk_time_x(void);
