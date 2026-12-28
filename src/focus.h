#pragma once
// The ring of the controller's cross (docs/gamepad-desktop-plan.md, phase 2;
// design/starlight-gamepad/). When the cross is used on Starlight's own
// pieces (not inside the app in front), a neon ring marks one of them: a
// dock tile, a top bar item, a widget of the desktop, a button of the window
// in front, a tile of the app manager, a row of a menu. The ring is where
// the hidden pointer is: moving it puts the pointer at the piece's centre,
// so the piece shows as under the mouse (the dock's name pill, the menu's
// lit row), and A is a click there, X the right button.
//
// Each part of Starlight says which pieces can be chosen now (the
// sl_*_focus_items below); the cross goes to the nearest one in its
// direction. A menu, the app manager, the system menu or the notification
// centre open: only their pieces.
//
// Nothing runs when the ring is not shown; the ring is drawn on top of the
// composed frame (a stroke and a faint glow along its edge, no blur).

#include <stddef.h>
#include <stdint.h>

#include "starlight.h"

typedef struct {
    int32_t x, y;        // the piece
    uint32_t w, h;
    uint32_t r;          // its corners' radius
    uint32_t pad;        // the ring's distance from it
    uint32_t id;         // the same piece from one frame to the next (SL_FOCUS_ID)
} sl_focus_item_t;

#define SL_FOCUS_ID(src, i) (((uint32_t)(src) << 16) | ((uint32_t)(i) & 0xFFFFu))
enum {
    SL_FOCUS_SRC_DOCK = 1,
    SL_FOCUS_SRC_FIN,
    SL_FOCUS_SRC_MGR,
    SL_FOCUS_SRC_MGR_CAT,
    SL_FOCUS_SRC_MENU,
    SL_FOCUS_SRC_BAR,
    SL_FOCUS_SRC_SYSMENU,
    SL_FOCUS_SRC_DIALOG,
    SL_FOCUS_SRC_DESK,
    SL_FOCUS_SRC_WIN,
    SL_FOCUS_SRC_GUIDE,
    SL_FOCUS_SRC_OSK,
    SL_FOCUS_SRC_MGR_SEARCH,
    SL_FOCUS_SRC_HUB,
    SL_FOCUS_SRC_NOTE,      // the notification centre's rows (2 i) and their crosses (2 i + 1)
    SL_FOCUS_SRC_WIDGET,    // the desktop being changed: its buttons, the panel; a widget's menu
};

#define SL_FOCUS_MAX 160u

typedef struct {
    sl_focus_item_t item[SL_FOCUS_MAX];
    uint32_t n;
} sl_focus_list_t;

static inline void sl_focus_add(sl_focus_list_t *l, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t r,
                                uint32_t pad, uint32_t id) {
    if (!l || l->n >= SL_FOCUS_MAX || w == 0u || h == 0u) return;
    sl_focus_item_t *it = &l->item[l->n++];
    it->x = x;
    it->y = y;
    it->w = w;
    it->h = h;
    it->r = r;
    it->pad = pad;
    it->id = id;
}

// The parts' pieces. Each returns 1 when what it added is modal (only its
// pieces may be chosen: a menu open), 0 otherwise.
int sl_launcher_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);   // a menu, the app manager, or the dock
int sl_sysmenu_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);    // its dialog, its menu, or the logo
int sl_notify_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);     // the time (the centre)
int sl_widgets_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);    // the desktop being changed, a widget's menu
void sl_desk_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);      // the desktop's widgets not covered
void sl_windows_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);   // the window in front's buttons

// Once a frame from the input, while the cross is used on Starlight
// (gamepad.c): `dirs` the cross's presses since the last frame (0 up,
// 1 down, 2 left, 3 right), in order. 1 and *x, *y: the pointer goes there.
int sl_focus_input(sl_ctx_t *ctx, const uint8_t *dirs, uint32_t ndirs, int32_t *x, int32_t *y);
// The ring hidden (the pointer used, or the cross gone into the app).
void sl_focus_off(sl_ctx_t *ctx);
int sl_focus_shown(void);
// The piece with the ring (its SL_FOCUS_ID), 0 when the ring is not shown.
uint32_t sl_focus_current(void);
// The next time the ring is placed, on this piece if it is there (Artemis
// shown again: on the app it opened).
void sl_focus_prefer(uint32_t id);
// A provider with nothing yet but about to (the app manager widening): the
// ring stays where it is this frame instead of going.
void sl_focus_hold(void);
// Something only Starlight's pieces may take is open (a menu, the app manager...).
int sl_focus_modal(sl_ctx_t *ctx);
// At a frame's start: what the ring covered put back (as the software
// pointer's restore). After the frame is composed: what it covers saved,
// the ring drawn on it.
void sl_focus_frame_begin(sl_ctx_t *ctx);
void sl_focus_render(sl_ctx_t *ctx);
