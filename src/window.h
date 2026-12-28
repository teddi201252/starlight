#pragma once 
#include "starlight.h"
#include "starlight_input.h"
#include "render/pixels.h"

typedef struct sl_window sl_window_t;
typedef struct app_instance app_instance_t;

typedef void (*sl_app_on_input_fn)(sl_ctx_t *ctx, const sl_input_frame_t *frame,
                                   const peos_input_event_t *event, void *userdata);
typedef void (*sl_app_on_render_fn)(sl_ctx_t *ctx, const sl_window_t *win, void *userdata);
typedef void (*sl_app_on_close_fn)(void *userdata);
// Asked before a window starts closing (its button, Caps+W, the dock): 1 when
// the app takes it over (work not saved: it asks the user), and the window stays.
typedef int (*sl_app_on_close_request_fn)(void *userdata);
// The window became the active one or stopped being it, or was minimized or
// shown again (SLUI SDK 1.0.29, "EVENT ACTIVE").
typedef void (*sl_app_on_active_fn)(void *userdata, int active, int minimized);

#include "render/win_bar.h"

enum { SL_WIN_BTN_CLOSE = 0, SL_WIN_BTN_MIN = 1, SL_WIN_BTN_MAX = 2, SL_WIN_BTN_NONE = -1 };
enum { SL_WIN_ITEM_DOT = SL_BAR_DOT, SL_WIN_ITEM_TITLE = SL_BAR_TITLE };   // the bar's other items (layout=)

// The frame's measures, from the skin's "metrics window" (docs/
// skin-colors-plan.md, phase 9); the system's skin gives the Soft UI frame
// (design/starlight-soft-ui, tavola Finestre): a raised body with radius 32,
// a 40 px title bar 18 px from the top, the app's body 18 px below it with
// 22 px of pearl around, 28 px round buttons 10 px apart on the left, the
// accent dot on the right, the title centred. Read when the skin changes
// (sl_window_metrics_load), never per frame.
enum { SL_WIN_INACTIVE_DOT = 0, SL_WIN_INACTIVE_BUTTONS = 1, SL_WIN_INACTIVE_NONE = 2 };
typedef struct {
    uint32_t radius, bar, pad_x, pad_top, pad_bottom, body_gap, btn, btn_gap;
    uint32_t btn_h;              // a box button's height (btn is its width); a round one is btn x btn
    uint32_t btn_x;              // the outermost button's distance from its side (pad_x if not said)
    uint32_t title_x;            // with title=left and no dot opposite: the title's distance from that side
    uint8_t title_caps;          // the title in capitals (title_caps=yes, phase 17)
    uint32_t resize_in, resize_out, resize_corner;   // the band that resizes: inside, outside the frame, at the corners
    uint32_t title_track;        // px more between its letters (title_track=)
    uint32_t bar_x;              // the title bar sprite's inset from the sides (with "titlebar" in the skin)
    uint8_t buttons_right;       // the buttons on the right, the accent dot on the left
    uint8_t title_left;          // the title beside the buttons, not centred
    uint8_t inactive;            // a window not in front: SL_WIN_INACTIVE_*
    uint8_t accent_dot;          // the accent dot of the window in front
    uint8_t btn_round;           // round buttons (their hit is a circle), else boxes
    uint8_t nbtn;                // how many buttons, in order[]
    int8_t order[3];             // SL_WIN_BTN_*, from the side they are on inwards
    // The bar from left to right (render/win_bar.h, docs/skin-colors-plan.md,
    // phase 17): the skin's layout=LEFT:MIDDLE:RIGHT, or the same made from
    // buttons, order, title and accent_dot.
    sl_bar_layout_t lay;
    // From the body's sprite: inside this inset the window is opaque (the
    // compositor draws nothing under it), and the inside (pearl, title bar,
    // app) is what the window's cache keeps. see_through: the body itself
    // is not opaque (a skin with transparent windows): nothing is opaque,
    // the body is drawn whole under the inside, which is drawn again where
    // what is under it changes.
    uint32_t inset;
    uint8_t see_through;
} sl_win_metrics_t;
extern sl_win_metrics_t g_sl_win;

#define SL_WIN_RADIUS (g_sl_win.radius)
#define SL_WIN_PAD_X (g_sl_win.pad_x)
#define SL_WIN_PAD_TOP (g_sl_win.pad_top)
#define SL_WIN_BAR_H (g_sl_win.bar)
#define SL_WIN_BODY_TOP (g_sl_win.pad_top + g_sl_win.bar + g_sl_win.body_gap)
#define SL_WIN_PAD_BOTTOM (g_sl_win.pad_bottom)
#define SL_WIN_OPAQUE_INSET (g_sl_win.inset)
#define SL_WIN_BTN (g_sl_win.btn)
#define SL_WIN_BTN_H (g_sl_win.btn_h)
#define SL_WIN_BTN_GAP (g_sl_win.btn_gap)
// What the frame adds around the body: a window asked for W x H by an app
// gets this much more so that its body keeps W-4 x H-23 as before.
#define SL_WIN_FRAME_EXTRA_W (2u * SL_WIN_PAD_X - 4u)
#define SL_WIN_FRAME_EXTRA_H (SL_WIN_BODY_TOP + SL_WIN_PAD_BOTTOM - 23u)

typedef struct {
    int32_t x, y;
    uint32_t w, h;
} sl_win_rect_t;

struct app_instance {
    uint32_t pid;
    uint32_t tid;
    sl_app_on_input_fn on_input;
    sl_app_on_render_fn on_render;
    sl_app_on_close_fn on_close;
    sl_app_on_close_request_fn on_close_request;   // may be NULL
    sl_app_on_active_fn on_active;                 // may be NULL
    void *userdata;
};

struct sl_window {
    sl_ctx_t *ctx;

    // Window info
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t z_index;
    uint8_t focused;
    uint8_t minimized;          // hidden; the dock brings it back
    uint8_t told_state;         // what the app was last told: bit 0 active, 1 minimized, 7 told at all
    uint8_t maximized;          // restore_* holds the rect to go back to
    // In full screen (SLUI HOST FULLSCREEN, SLUI SDK 1.0.36; a browser's
    // video): the whole screen, no frame or title bar, over the dock and
    // the top bar (sl_windows_render_fullscreen); fs_* holds the rect to
    // go back to.
    uint8_t fullscreen;
    uint32_t fs_x, fs_y, fs_w, fs_h;
    uint8_t widget;             // an app's widget on the desktop (widgets.c): no frame, its card is under it; the margin around its body
    uint8_t dragging;           // moved by its title bar: shown from the cache
    int8_t pressed_btn;         // title bar button under a press, SL_WIN_BTN_NONE
    uint32_t top_bar_height;    // the title bar: dragging starts here
    uint32_t restore_x, restore_y, restore_w, restore_h;
    // Made smaller (or moved) to fit a smaller screen: where it was, to go
    // back there when the screen grows again. fit_w 0: not fitted. The user
    // moving or resizing it forgets it (sl_windows_remember).
    uint32_t fit_x, fit_y, fit_w, fit_h;
    // Resizing (Soft UI plan, phase 12): the frame's limits, from app.ini
    // (0 = none: the screen), and whether it may change at all.
    uint32_t min_w, min_h, max_w, max_h;
    uint8_t resizable;
    uint8_t veil_alpha;   // SLUI VEIL: night over all of the window (a modal dialog's)
    char title[64];

    // Task
    app_instance_t* task;
    uint8_t* client_surface;
    size_t client_cap;          // bytes allocated: a resize reallocates only to grow
    uint32_t client_width;
    uint32_t client_height;
    uint32_t client_stride;
    uint8_t *anim_underlay;
    uint32_t anim_underlay_stride;
    uint32_t anim_underlay_height;
    uint8_t cache_valid;
    uint8_t force_redraw;
    // The app's content changed (it sent a frame, the mouse or the keys
    // changed it, a caret blinks): the inside is drawn again. Nothing else
    // draws it again: the cursor passing over, a window above moving.
    uint8_t content_pending;
    uint8_t render_due;         // decided before the frame is composed (sl_window_prepare_render); 2: in part
    // Only the app's own pixels changed ("HOST PIXELS_DAMAGE"): the inside is
    // drawn again only where they did (part_*, on the screen).
    uint8_t pixels_pending;
    uint32_t part_x, part_y, part_w, part_h;
    uint8_t cache_clipped;      // the cache holds only what was on screen
    uint16_t target_fps;        // its frame rate now (focused, active, idle)
    uint8_t anim_opacity;
    uint16_t fps_focused;
    uint16_t fps_unfocused;
    uint64_t next_render_ns;
    uint64_t last_activity_ns;
    uint64_t opened_ns;         // when it opened: the wait cursor until the app shows something
    // A number of its own (screen capture, capture.c): never 0, never given twice
    // while Starlight runs; the array of windows moves them, this stays.
    uint32_t serial;
};

int sl_window_init(sl_window_t *win, sl_ctx_t *ctx, app_instance_t* task, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
void sl_window_shutdown(sl_window_t *win);
// Before the frame is composed: whether the inside is drawn again this
// frame. If so, the caller puts the inside in the damage, so that what lies
// over it (other windows, the dock, a veil) is composed again over it.
int sl_window_prepare_render(sl_window_t *win, uint64_t now);
int sl_window_render(sl_window_t *win);

// The app's area, where its on_render draws.
void sl_window_paint_rect(const sl_window_t *win, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
void sl_window_body_rect(const sl_window_t *win, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
// Everything the window touches on screen, shadow included.
sl_win_rect_t sl_window_inside(const sl_window_t *win);   // the app's part, in the frame
sl_win_rect_t sl_window_outer_rect(const sl_window_t *win);
// Mark the window dirty: all of it (moved, focus changed) or the body only
// (the app redrew).
void sl_window_dirty_all(const sl_ctx_t *ctx, const sl_window_t *win);
void sl_window_dirty_body(const sl_ctx_t *ctx, sl_window_t *win);
// The inside (title bar and body) in the damage.
void sl_window_dirty_inside(const sl_ctx_t *ctx, const sl_window_t *win);
// Night at alpha over the window's rounded shape, within the ctx clip.
void sl_window_draw_veil(sl_ctx_t *ctx, const sl_window_t *win, uint8_t alpha);
// Which title bar button is at (x, y), or SL_WIN_BTN_NONE.
int sl_window_button_at(const sl_window_t *win, uint32_t x, uint32_t y);
// The skin's frame measures again (g_sl_win): at the start and when the skin
// changes (sl_windows_theme_changed).
void sl_window_metrics_load(sl_ctx_t *ctx);
// A skin's see-through window (g_sl_win.see_through), shown and framed.
uint8_t sl_window_see_through(const sl_window_t *win);
// After the damage is whole: something changed under a see-through window.
// 2: it is due in part_x .. part_h only (the box of the change, with its own
// part), which the caller makes dirty; 1: due whole (fading); 0: nothing.
int sl_window_see_through_hit(sl_window_t *win);
void sl_window_button_rect(const sl_window_t *win, int button, uint32_t *x, uint32_t *y);
void sl_window_set_fps_profile(sl_window_t *win, uint16_t focused_fps, uint16_t unfocused_fps);
void sl_window_mark_activity(sl_window_t *win, uint64_t now_ns);
