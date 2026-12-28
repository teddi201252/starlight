#pragma once

// The desktop's widgets (docs/release-1.0.0-plan.md, phase 18; design/
// widget-desktop): the list the user keeps (widgets.cfg), changing it (the
// right button on the desktop: drag, take away, the panel that adds), a
// widget's menu, and the widgets of the apps.
//
// An app's widget is the app itself, started with "--widget NAME --number N"
// and the rights of its app.ini: it draws with SLUI as in a window, but in
// the desktop's layer, on a card of the theme. It is one more app_host slot:
// ended, only its card says so. desktop.c draws PeOS's own and asks here for
// the rest.

#include "starlight.h"
#include "starlight_input.h"
#include "widget_layout.h"
#include "focus.h"

extern sl_wg_item_t g_sl_wg[SL_WG_MAX];
extern uint32_t g_sl_wg_n;

int sl_widgets_kind(const sl_wg_item_t *it);        // SL_DW_CLOCK..SL_DW_NET, SL_DW_APP
int sl_widgets_night(const sl_wg_item_t *it);       // an app's, on the dark card
uint32_t sl_widgets_radius(const sl_wg_item_t *it); // an app's card
void sl_widgets_hand_dirty(sl_ctx_t *ctx);           // what the one being dragged shows changed (it is drawn each frame)
int sl_widgets_lifted(uint32_t i);                  // in the hand of the mouse: not in the desktop's layer

// The list read (the first time) and each one's place on this screen.
void sl_widgets_place(sl_ctx_t *ctx);
// The apps changed (the start too): which widgets there are, those whose app
// went, those whose program is new.
void sl_widgets_catalog(sl_ctx_t *ctx);
// Every frame, after the desktop's: starts them one at a time, draws those
// that sent a frame, tells them when they are covered.
void sl_widgets_tick(sl_ctx_t *ctx);
void sl_widgets_wake(void);

// An app's widget drawn into px at r (its card is there already), in clip.
void sl_widgets_app_draw(sl_ctx_t *ctx, const sl_wg_item_t *it, uint8_t *px, size_t stride, const sl_wg_rect_t *r,
                         const sl_wg_rect_t *clip);
// The mouse on it: 1 when it is on one of its controls (then a press is its).
int sl_widgets_app_input(sl_ctx_t *ctx, int i, const sl_input_frame_t *in);
// Clicked where it has no control: its app opened, or itself again if it ended.
void sl_widgets_app_open(sl_ctx_t *ctx, int i);
// The app with this userdata is a widget's and has something new: 1.
int sl_widgets_mark(const void *userdata);

// The desktop being changed (the windows are not shown meanwhile), the panel
// open too with add; a widget's menu at the pointer (1: there is one there).
void sl_widgets_edit(sl_ctx_t *ctx, int add);
int sl_widgets_editing(void);
int sl_widgets_menu_open(sl_ctx_t *ctx, uint32_t x, uint32_t y);
int sl_widgets_input(sl_ctx_t *ctx, const sl_input_frame_t *in);   // 1: all taken
int sl_widgets_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y);
void sl_widgets_render(sl_ctx_t *ctx);
