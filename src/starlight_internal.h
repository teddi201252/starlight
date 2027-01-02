#pragma once

#include "starlight.h"
#include "clipboard.h"
#include "tween.h"
#include "window.h"
#include "render/blit.h"

#include <stddef.h>
#include <stdint.h>

// The cursors of the Soft UI set (Soft UI plan, phase 11): which one shows
// depends on what is under the mouse.
typedef enum {
    SL_CUR_ARROW = 0,
    SL_CUR_HAND,
    SL_CUR_TEXT,
    SL_CUR_RESIZE_H,
    SL_CUR_RESIZE_V,
    SL_CUR_RESIZE_NWSE,
    SL_CUR_RESIZE_NESW,
    SL_CUR_MOVE,
    SL_CUR_WAIT,
    SL_CUR_NO,
    SL_CUR_NONE,     // nothing shown: an app's pixels that draw their own (SLUI SDK 1.0.15)
    SL_CUR_COUNT
} sl_cursor_kind_t;

void sl_audio_init(uint8_t start_sound);   // start_sound: play start.wav now (Settings, Audio)
void sl_audio_shutdown(void);
void sl_audio_play_copy_effect(void);

int sl_init(sl_ctx_t *ctx);
void sl_shutdown(sl_ctx_t *ctx);
void sl_reload_display(sl_ctx_t *ctx);
// ctx->language into effect (Technical Alpha plan, phase 4).
void sl_apply_language(sl_ctx_t *ctx);
void sl_reload_theme(sl_ctx_t *ctx);
// The skin's surfaces in the theme's colours, baked or from the cache
// (skin_colors.c, docs/skin-colors-plan.md).
void sl_skin_colors_apply(sl_ctx_t *ctx);
// A skin baked on its thread put on when it is done (every frame).
void sl_skin_colors_tick(sl_ctx_t *ctx);
// A bake on its thread not back yet (the start waits for it: intro.c).
int sl_skin_colors_busy(void);
int sl_handle_input(sl_ctx_t *ctx);
void sl_render_full(sl_ctx_t *ctx);
void sl_render_dirty_background(sl_ctx_t *ctx);
int sl_present(sl_ctx_t *ctx);
void sl_frame_pace(uint64_t *next_deadline_ns, int64_t input_fd, int drew);

void sl_cursor_init(sl_ctx_t *ctx);
// Show this cursor (nothing to do if it shows already): a new image for the
// hardware cursor, or the one the software cursor draws.
void sl_cursor_set(sl_ctx_t *ctx, sl_cursor_kind_t kind);
// The skin changed (a theme, a set of cursors): the cursor shown again from it.
void sl_cursor_skin_changed(sl_ctx_t *ctx);
// Once a frame: pick the cursor for what is under the mouse.
void sl_cursor_update(sl_ctx_t *ctx);
void sl_render_cursor(sl_ctx_t *ctx);
// The pointer in a picture of the screen (rec.c): its rect in the frame and
// which one it is (0: none shown); drawn into t, whose 0,0 is the frame's ox,oy.
int sl_cursor_place(const sl_ctx_t *ctx, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h, int *kind);
void sl_cursor_draw_into(const sl_ctx_t *ctx, const sl_target_t *t, int32_t ox, int32_t oy);
void sl_sw_cursor_capture(sl_ctx_t *ctx, uint32_t x, uint32_t y);
void sl_sw_cursor_restore(sl_ctx_t *ctx);
// The software cursor's rectangle now, marked dirty.
void sl_sw_cursor_dirty(sl_ctx_t *ctx);
// With the interface scaled, the cursor on the screen over the rects just
// enlarged (phase 17 of docs/skin-colors-plan.md).
int sl_cursor_put_screen(const sl_ctx_t *ctx, uint8_t *dst, size_t stride, const peos_fb_rect_t *rects, size_t n,
                         peos_fb_rect_t *place);
void sl_hw_cursor_sync_pos(sl_ctx_t *ctx);

void sl_windows_create_test(sl_ctx_t *ctx, size_t count);
void sl_windows_create_default(sl_ctx_t *ctx);
// The theme was reloaded: every window draws its inside again.
void sl_windows_theme_changed(sl_ctx_t *ctx);
void sl_windows_screen_changed(sl_ctx_t *ctx);
// The language changed: the dock and the app manager read the apps' titles again.
void sl_windows_language_changed(sl_ctx_t *ctx);
void sl_windows_render_all(sl_ctx_t *ctx);
// Full screen (SLUI HOST FULLSCREEN): task's window over all of the screen
// (on) or back; 0: not possible (not the window in front). The window in
// full screen now (NULL: none; one no longer in front is taken out and its
// app told); its layer.
int sl_windows_set_fullscreen(sl_ctx_t *ctx, const app_instance_t *task, int on);
sl_window_t *sl_windows_fullscreen(sl_ctx_t *ctx);
void sl_windows_render_fullscreen(sl_ctx_t *ctx);
void sl_windows_focus_at_cursor(uint32_t x, uint32_t y);
// The opaque inside of the top window on screen, which covers whatever is
// under it this frame (none while it fades or if every window is minimized).
int sl_windows_cover(int32_t x, int32_t y, uint32_t w, uint32_t h);   // one window covers all of it (widgets.c)
int sl_windows_top_opaque_rect(const sl_ctx_t *ctx, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
int sl_windows_close_at_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y);
// The cursor each part wants at x,y (sl_cursor_kind_t), or -1: not theirs.
int sl_launcher_cursor(const sl_ctx_t *ctx, uint32_t x, uint32_t y);
int sl_launcher_handle_middle_click(sl_ctx_t *ctx, uint32_t x, uint32_t y);   // the wheel on a tile: another window
// The windows of an app (winpick.c), item its index in the catalog: how many
// are open, and the i-th, in the order of their numbers ("Orbit", "Orbit 2").
#define SL_APP_WINDOWS_MAX 12u
size_t sl_launcher_windows(size_t item, sl_window_t **out, size_t cap);
int sl_launcher_may_new(size_t item);            // it can have one more
int sl_launcher_new_window(sl_ctx_t *ctx, size_t item);
// A window of its own that an app asks for ("HOST NEW_WINDOW"): by is its
// app_host userdata. One at a time for each app; close_own closes it.
int sl_windows_open_own(sl_ctx_t *ctx, void *by, int64_t by_pid, const char *word, const char *title);
void sl_windows_close_own(sl_ctx_t *ctx, const void *by, int64_t by_pid);
void sl_launcher_window_front(sl_ctx_t *ctx, uint32_t serial);
void sl_launcher_window_close(sl_ctx_t *ctx, uint32_t serial);   // as its button: the app may ask first
int sl_launcher_tile_place(sl_ctx_t *ctx, size_t item, uint32_t *right, uint32_t *mid_y);   // the dock's right edge, the tile's middle
void sl_launcher_tile_raise(sl_ctx_t *ctx, size_t item);         // as under the mouse; (size_t)-1: none
int sl_windows_cursor(const sl_ctx_t *ctx, uint32_t x, uint32_t y);
// An app was just opened and has not shown anything yet.
uint8_t sl_windows_launching(void);
// Resizing a window by its edges (Soft UI plan, phase 12).
int sl_windows_resize_press(sl_ctx_t *ctx, uint32_t x, uint32_t y);   // 1: an edge was taken
uint8_t sl_windows_resizing(void);
void sl_windows_resize_move(sl_ctx_t *ctx, uint32_t x, uint32_t y);
void sl_windows_resize_release(sl_ctx_t *ctx);
// Remember where a window is (windows.cfg): it opens there again.
void sl_windows_remember(sl_window_t *win);
void sl_windows_toggle_maximize(sl_ctx_t *ctx);
// The windows from the keyboard (Caps+Tab, Caps+W, Caps+M, Caps+Space).
void sl_windows_key_next(sl_ctx_t *ctx);
void sl_windows_key_close(sl_ctx_t *ctx);
void sl_windows_key_minimize(sl_ctx_t *ctx);
void sl_launcher_key_toggle(sl_ctx_t *ctx);
// A window (not minimized) covers x,y.
int sl_windows_any_at(uint32_t x, uint32_t y);
// The window on top at x,y (not minimized, not closing), or NULL.
sl_window_t *sl_windows_top_at(uint32_t x, uint32_t y);
// Open (or bring forward) the app with this title, case aside: 0 if none.
// Opens the app of the bundle <id>.app ("calendario"): 0 if not installed.
int sl_windows_open_app_id(sl_ctx_t *ctx, const char *id);
int sl_windows_open_app_id_with(sl_ctx_t *ctx, const char *id, const char *file);
int sl_windows_open_app_title(sl_ctx_t *ctx, const char *title);
// Its title in the chosen language, or NULL.
const char *sl_windows_app_title(const char *id);
int sl_windows_title_button_held(sl_ctx_t *ctx, uint32_t x, uint32_t y);
int sl_windows_title_button_release(sl_ctx_t *ctx, uint32_t x, uint32_t y);
void sl_windows_destroy_all(void);
void sl_windows_mark_focused_activity(void);
int sl_windows_open_app_bundle_path(sl_ctx_t *ctx, const char *bundle_path);
// The same, with a file for it ("" none), asked by an app (by: its
// userdata; NULL: Starlight itself). An app of the catalog (directly in
// /system/apps or /apps) opens: 1. For any other the user is asked first
// (ask_open.h), and 0 comes back.
int sl_windows_open_bundle(sl_ctx_t *ctx, const char *bundle_path, const char *file, void *by);
void sl_window_move(sl_window_t *win, uint32_t new_x, uint32_t new_y);
sl_window_t* sl_window_get_focused(void);
// The window of an app, wherever it is in the stack now, or NULL.
sl_window_t *sl_windows_find_task(const app_instance_t *task);
// The menu of the app in front, as from its dock tile (the controller's Menu).
void sl_windows_app_menu(sl_ctx_t *ctx);
// Dictated words into a search (sl_search_append) and into the app manager's.
size_t sl_search_append(char *query, size_t cap, const char *text);
void sl_launcher_search_insert(sl_ctx_t *ctx, const char *text);
// The window's app has gestures=off in its app.ini (gesture.c).
int sl_windows_gestures_off(const sl_window_t *win);
// The app of that bundle opened, or its window in front (gesture.c).
int sl_launcher_open_bundle(sl_ctx_t *ctx, const char *bundle_path);
// The app's name in the dock and the app manager, or NULL when there is none.
const char *sl_launcher_title_for_bundle(const char *bundle_path);
// For the widgets (widgets.c): the i-th app's bundle ("" none, NULL past the
// last); an app_host slot for a widget of one; a sentence of its String.lang.
const char *sl_launcher_path_at(size_t i);
int sl_launcher_widget_slot(size_t slot, const char *bundle_path, const char *args, uint64_t caps);
int sl_launcher_runs_here(const char *min_peos);   // 0: it wants a newer PeOS than this
void sl_bundle_text(const char *bundle_dir, const char *key, char *out, size_t cap);
void sl_launcher_render(sl_ctx_t *ctx);
// The label of the hovered dock tile, over everything but a dialog's veil.
void sl_dock_label_render(sl_ctx_t *ctx);
// The highest y of a window: its card starts under the top bar.
uint32_t sl_windows_top(const sl_ctx_t *ctx);
int sl_launcher_handle_click(sl_ctx_t *ctx, uint32_t x, uint32_t y);
// The app manager is open: keys type in its search field.
uint8_t sl_launcher_manager_open(void);
// The Guide button's panel (guide.c): the open windows (the one in front
// first), the app tile of one, bringing one to the front, all down to the
// dock; the title of the window in front (NULL: none).
size_t sl_windows_guide_apps(size_t *idx, size_t cap);
void sl_windows_guide_draw_app(sl_ctx_t *ctx, const sl_target_t *t, size_t win, int hi, int32_t x, int32_t y);
const char *sl_windows_guide_title(size_t win);
void sl_windows_guide_front(sl_ctx_t *ctx, size_t win);
void sl_windows_guide_desktop(sl_ctx_t *ctx);
const char *sl_windows_front_title(void);
// Artemis (artemis.c): the apps by name (not hidden), each one's
// title, bundle, category, dock place, open window; its tile (kind 0 the
// row, 1 the grid, 2 a cover's icon); opened (to full screen), closed; the
// app in full screen sent down to the dock.
size_t sl_hub_apps(size_t *idx, size_t cap);
const char *sl_hub_app_title(size_t i);
const char *sl_hub_app_bundle(size_t i);
int sl_hub_app_category(size_t i);
int sl_hub_app_in_dock(size_t i);
uint32_t sl_hub_categories(void);
const char *sl_hub_category_label(uint32_t c);
int sl_hub_app_open(size_t i);
void sl_hub_app_facts(size_t i, char *version, size_t vcap, int *system);
void sl_hub_draw_app(sl_ctx_t *ctx, const sl_target_t *t, size_t i, int kind, int32_t x, int32_t y);
// Its cover (app.ini cover=) at w x h, corners r: 0 when it has none.
int sl_hub_draw_cover(sl_ctx_t *ctx, const sl_target_t *t, size_t i, int32_t x, int32_t y, uint32_t w, uint32_t h,
                      uint32_t r);
int sl_hub_open_app(sl_ctx_t *ctx, size_t i);
void sl_hub_close_app(sl_ctx_t *ctx, size_t i);
void sl_hub_app_down(sl_ctx_t *ctx);
// The app manager's search field, open all the way (osk.c); 0: not open.
int sl_launcher_search_rect(sl_ctx_t *ctx, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
uint8_t sl_launcher_handle_wheel(sl_ctx_t *ctx, int32_t wheel);
uint8_t sl_launcher_scrollbar_press(sl_ctx_t *ctx);
void sl_launcher_scrollbar_drag(sl_ctx_t *ctx);
uint8_t sl_launcher_scrollbar_release(void);
void sl_launcher_handle_key(sl_ctx_t *ctx, const peos_input_event_t *ev, uint8_t caps_lock_on);
// Esc with the dock's or the desktop's menu open: closed (1: the key is taken).
int sl_launcher_menu_key(sl_ctx_t *ctx, const peos_input_event_t *ev);
int sl_launcher_handle_right_click(sl_ctx_t *ctx, uint32_t x, uint32_t y);
void sl_launcher_handle_context_hover(sl_ctx_t *ctx);
void sl_launcher_handle_hover(sl_ctx_t *ctx);
uint32_t sl_launcher_reserved_left(const sl_ctx_t *ctx);
// The app manager, open or opening, covers this point (it takes the mouse).
int sl_launcher_covers_point(const sl_ctx_t *ctx, uint32_t x, uint32_t y);
// The left button came up: a pressed dock tile pops back.
void sl_launcher_handle_release(sl_ctx_t *ctx);
// An app held down in the dock or the app manager (a click on its release, or a drag).
int sl_launcher_drag_held(void);
void sl_launcher_drag_move(sl_ctx_t *ctx, uint32_t x, uint32_t y);
// Redraw the dock (a badge changed).
void sl_launcher_mark_dirty(sl_ctx_t *ctx);

void sl_dirty_reset(void);
// The time of the frame being made, set once at its start: what is drawn
// by the time (a caret that blinks, a card that slides) is the same in every
// layer and in a composition done again (--check-damage).
void sl_frame_time_set(uint64_t ns);
uint64_t sl_frame_time_ns(void);
// What the desktop waits for when nothing moves (docs/system-apps-ux-plan.md,
// phase 5): no frame at a fixed pace, but the input, the descriptors and the
// deadlines the frame's work asked for. Asked again at every frame:
//   sl_wake_at(ns): a frame by then (the clock's next minute, a card that
//     goes, a tip that shows); a time already past is not a deadline.
//   sl_wake_fd(fd): a frame when it can be read (an app's output, a channel).
//   sl_wake_signal(): from another thread of Starlight's, a frame now (its
//     result is ready).
#define SL_WAKE_FRAME_NS 7000000ull   // "the next frame" for sl_wake_at: about one at 144 fps
void sl_wake_frame_begin(void);
void sl_wake_at_from(uint64_t ns, const char *file, int line);
#define sl_wake_at(ns) sl_wake_at_from((ns), __FILE__, __LINE__)
// --idle-check: what ended the idle waits since the last call, as text
// ("deadline app_host.c:6100 12, fd 3, ..."); the counts start again.
void sl_wake_report(char *out, size_t cap);
void sl_wake_fd(int64_t fd);
void sl_wake_signal(void);
// The idle wait that came before this frame ended because fd could be read.
int sl_wake_fd_ready(int64_t fd);
// The idle wait lasts at most ms (--idle-check=50: the old fixed pace, to
// measure against); 0, the default, is the safety limit only.
void sl_wake_set_idle_max_ms(uint32_t ms);
// Before the frame is composed: the windows that draw their inside again
// put it in the damage. -> 1 if a window waits for its frame rate.
int sl_windows_prepare_render(sl_ctx_t *ctx);
// --check-damage (development builds and make test-starlight-damage): the
// frame composed again, whole, into a second buffer by compose, and compared
// with the one composed only in the damage. Pixels that differ are counted
// and logged ("starlight: damage check: ..."): something drew outside the
// damage, or left the frame stale. -> how many pixels differ.
uint64_t sl_dirty_check(sl_ctx_t *ctx, void (*compose)(sl_ctx_t *ctx));
void sl_dirty_mark_full(void);
void sl_dirty_add(const sl_ctx_t *ctx, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
uint32_t sl_dirty_request_count(void);
// The box around this frame's damage (screen capture): 0 when there is none.
int sl_dirty_bounds(const sl_ctx_t *ctx, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
int sl_dirty_intersects_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h);
typedef void (*sl_dirty_rect_fn)(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                 void *userdata);
void sl_dirty_for_each_intersection(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                    sl_dirty_rect_fn fn, void *userdata);
void sl_windows_mark_app_dirty(const sl_ctx_t *ctx, const void *userdata);
// The app's window minimized, as its "-" does (SLUI SDK 1.0.23, "HOST MINIMIZE"): 1, or 0.
int sl_windows_minimize_app(sl_ctx_t *ctx, const void *userdata);
// Whether the app's window is the active one, and minimized: 0 when it has none.
int sl_windows_app_state(const void *userdata, int *active, int *minimized);
// Only the app's own pixels changed ("HOST PIXELS_DAMAGE"): its windows again in part.
void sl_windows_mark_app_pixels(const sl_ctx_t *ctx, const void *userdata);
// The same for all of the window, title bar and frame (a modal dialog's veil).
void sl_windows_mark_app_dirty_all(const sl_ctx_t *ctx, const void *userdata);
// The app's dialog veil (0 none) on its window: the title bar and the frame too.
void sl_windows_set_app_veil(const void *userdata, uint8_t alpha);
// Close the window of an app that was ended (SYS_PROC_KILL, from Monitor).
void sl_windows_close_task(sl_ctx_t *ctx, const app_instance_t *task);
void sl_windows_tick_animations(sl_ctx_t *ctx);
// The next look at the apps' folders, the end of the wait cursor.
void sl_windows_wake(void);

void sl_app_host_tick(sl_ctx_t *ctx);
int sl_app_host_input_dirty_rect(const sl_window_t *win, const sl_input_frame_t *frame,
                                 const void *userdata,
                                 uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);

char *sl_u32_to_str(uint32_t value, char *out, size_t out_cap);
