#pragma once

#include "focus.h"
#include "peos/path_scope_abi.h"
#include "window.h"

#include <stddef.h>

app_instance_t *sl_app_host_instance(void);
app_instance_t *sl_app_host_instance_at(size_t index);
app_instance_t *sl_app_host_instance_peek_at(size_t index);
void sl_app_host_reset(void);
void sl_app_host_tick(sl_ctx_t *ctx);
/* What the idle desktop waits for here: the apps' output, a tip to show, the
 * last size of a resize, work a line asked for. */
void sl_app_host_wake(void);
/* Its caret blinks: the terminal's prompt, a text field with the keyboard. */
int sl_app_host_blinks(const void *userdata);
/* It shows its own full surface (a game, SDL): the screen stays on for it. */
int sl_app_host_fullscreen(const void *userdata);
// The window is a terminal (text, no controls and no pixels of an app).
int sl_app_host_is_terminal(const void *userdata);
// Starlight takes the keyboard over a window (the screenshot tool): the
// modifiers held are let go there, or their release never comes.
void sl_app_host_release_modifiers(void *userdata);
void sl_app_host_slots_clear(void);
void sl_app_host_slots_use_default(void);
int sl_app_host_slot_configure(size_t index, const char *title, const char *exec_path, const char *exec_args);
/* The app's bundle folder, where its resources/<language>/ are (after slot_configure). */
int sl_app_host_slot_set_bundle(size_t index, const char *bundle_dir);
/* The language SLUI apps get ("@SLUI HOST LANG"); running ones are told at once. */
void sl_app_host_set_language(const char *code, uint8_t classic);   // classic: the regular shortcuts
// Opens the app of <bundle_path> (or brings it in front) and gives it <file>
// as an OPEN_FILE once it listens: what another app's OPEN_FILE does.
void sl_app_host_open_with(const char *bundle_path, const char *file);
// The same asked by an app (by: its userdata), a widget's click: the file is
// lent to the one opened only if `by` may read it itself.
void sl_app_host_open_for(const char *bundle_path, const char *file, void *by);
// The slot of the app (not a widget) of that bundle, or SIZE_MAX; and a file
// for it, given once it listens.
size_t sl_app_host_slot_of_bundle(const char *bundle_path);
// Another window of the app in slot `from` (docs/release-1.0.0-plan.md, phase
// 22): a program of its own with the same rights and folders. set_main: the
// app's first window closed, this one takes its place (a file opened with the
// app goes to it). many_windows: the app said it can be open more than once
// ("HOST MANY_WINDOWS 1"), or it is a program in the terminal.
int sl_app_host_slot_copy(size_t index, size_t from);
void sl_app_host_slot_set_main(size_t index);
// One that the app itself opened ("HOST NEW_WINDOW", SLUI SDK 1.0.51): one
// word more at the end of its arguments; the app that opened it is told when
// it is open (1), and when it is not or is gone (0).
int sl_app_host_slot_add_arg(size_t index, const char *word);
void sl_app_host_tell_window(void *opener, int64_t opener_pid, int open);
int sl_app_host_many_windows(const void *userdata);
void sl_app_host_give_file(const char *bundle_path, const char *file, const void *by);
// ---- an app's folders (docs/release-1.0.0-plan.md, phase 21, question 16)
// The app may use path with this right (PEOS_PATH_READ or _WRITE): its own
// folders, those the user gave it, the files lent to it. path as the kernel
// sees it: no links in it (peos_real_path).
int sl_app_host_allows(const void *userdata, const char *path, uint32_t right);
// One more for the running app. 1: done, 2: it had it already, 0: no (it is
// not running, the kernel says no, 16 folders already).
int sl_app_host_grant(void *userdata, const peos_path_grant_t *g);
int sl_app_host_room(const void *userdata);      // room for one more
// This one file, to read, while it runs: the user (or another app that may
// read it, by) opens it there. Nothing when it may read it already.
void sl_app_host_lend(void *userdata, const char *file, const void *by);
void sl_app_host_granted(void *userdata, uint32_t rights, const char *path);   // the answer: EVENT GRANTED (0 and "": nothing)
const char *sl_app_host_bundle(const void *userdata);
const char *sl_app_host_title(const void *userdata);
// A program hosted in a window of Starlight's own (pick.c): it said hello; a
// text for it, as OPEN_FILE; what the controller's ring may take of it.
int sl_app_host_listens(const void *userdata);
void sl_app_host_send_open(void *userdata, const char *text);
void sl_app_host_focus_items(const sl_window_t *win, const void *userdata, sl_focus_list_t *l);
// The user just acted on the app (a key, a click in its window, a
// controller's button): for a moment it may read the clipboard.
void sl_app_host_gesture(void *userdata);
// The user said no to an app this one wanted opened: it does not ask again
// until the user acts on it. may_ask: 1 when it can.
void sl_app_host_open_refused(void *userdata);
int sl_app_host_may_ask(const void *userdata);
/* Limits the rights of the app started in this slot (call after slot_configure). */
int sl_app_host_slot_restrict_caps(size_t index, uint64_t caps_mask);
/* Limits the filesystem the app may touch (call after slot_configure). */
int sl_app_host_slot_restrict_paths(size_t index, const peos_path_grant_t *grants, size_t count);
/* Called just before an app's process starts, with its slot: 0 and the app
 * does not start. Starlight reads the app's app.ini again there. */
void sl_app_host_set_prespawn(int (*fn)(size_t index));
// The hook's reason for holding a start back, for the app's window (NULL or
// "": the usual "Cannot start the app.").
void sl_app_host_set_start_why(const char *why);
/* An app's widget on the desktop (widgets.c): a slot like any other, whose
 * window is a widget's (sl_window_t widget). The slot marked as one (after
 * slot_configure); its process ended and the slot free again; how it is;
 * covered or shown again ("EVENT ACTIVE 0 covered"); the options of its
 * CONTEXT_MENU, which go in the widget's menu, and one of them chosen. */
enum { SL_HOST_WIDGET_STARTING = 0, SL_HOST_WIDGET_SHOWN = 1, SL_HOST_WIDGET_GONE = 2 };
void sl_app_host_slot_set_widget(size_t index);
void sl_app_host_slot_stop(size_t index);
int sl_app_host_widget_state(const void *userdata);
void sl_app_host_widget_hidden(void *userdata, int hidden);
const char *sl_app_host_widget_opens(const void *userdata);   /* the file a click opens the app with, or "" */
int sl_app_host_widget_menu(const void *userdata, uint32_t *id, char *out, size_t cap);
void sl_app_host_widget_menu_pick(void *userdata, uint32_t id, uint32_t option);
size_t sl_app_host_next_slot_index(void);
size_t sl_app_host_slot_count_enabled(void);
/* An SLUI app that listens (it can be given files: SLUI_EVENT_DROP_FILE). */
int sl_app_host_takes_files(const void *userdata);
// An app with drag rows (HOST DRAG_ROWS) takes its own drag back: a file
// let go on its own window (a folder of Curiosity's).
int sl_app_host_takes_own_drops(const void *userdata);
/* File i of n dragged onto the app, let go at x,y of its body. */
void sl_app_host_drop_file(void *userdata, uint32_t i, uint32_t n, uint32_t x, uint32_t y, const char *path,
                           const void *source);
// Files dragged over the app's window: in 1 at x, y of its body as they move, 0 when they leave.
void sl_app_host_drag_over(void *userdata, int in, uint32_t x, uint32_t y);
/* What this input changes in the focused app: 1, the rect to add to the
 * damage (the window is drawn again whole); 2, only the hover moved, added
 * to what the window redraws in part (then sl_windows_mark_app_pixels);
 * 0, nothing. */
int sl_app_host_input_dirty_rect(const sl_window_t *win, const sl_input_frame_t *frame,
                                 const void *userdata,
                                 uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
/* The cursor inside the app's body at x,y (sl_cursor_kind_t): the text one
 * over a field or the terminal, the hand over a control, "not allowed" over
 * a disabled one, the arrow elsewhere. */
int sl_app_host_cursor(const sl_window_t *win, const void *userdata, uint32_t x, uint32_t y);
/* The app has shown something (its first SLUI frame, its framebuffer, or
 * the terminal's first line). */
int sl_app_host_ready(const void *userdata);
int sl_app_host_cache_update_rect(const sl_window_t *win, const void *userdata,
                                  uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
/* Something in the app blinks at the caret's pace: the terminal's prompt, a
 * focused text field. */
int sl_app_host_has_caret(const void *userdata);
/* The SLUI text field or area that has the keyboard (its id), 0: none
 * (the keyboard on the screen, osk.c). */
uint32_t sl_app_host_text_focus(const void *userdata);
// The focused text field on the screen (the part that shows): 1, or 0.
int sl_app_host_text_rect(const sl_window_t *win, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
/* Text into the field with the keyboard of win's app, at its caret, as a
 * paste without the clipboard (the dictation's): 0 when it has none. */
int sl_app_host_insert_text(sl_window_t *win, const char *text);
/* That field's line with the caret (asterisks for a password), and its label:
 * the app's text drawn just above it, at its left edge ("" when none).
 * 0 when not known. */
int sl_app_host_text_line(const void *userdata, char *out, uint32_t cap, uint32_t *caret, char *label,
                          uint32_t label_cap);
// The app holds the pointer (a game hid it over its pixels, a press is
// followed): no mouse gestures (gesture.c).
int sl_app_host_holds_pointer(const void *userdata);
// The app asked to hold the pointer over its pixels (SLUI_CURSOR_LOCKED).
int sl_app_host_locks_pointer(const void *userdata);
// The app records gestures (Settings, "HOST GESTURE_RECORD 1"): a gesture
// drawn while its window is in front goes to it (GESTURE event, the shape as
// peos/gesture.h's text), not to its action.
int sl_app_host_gesture_record(const void *userdata);
void sl_app_host_send_gesture(void *userdata, const char *shape);
// "@SLUI EVENT FULLSCREEN on": the app's window went into full screen or out of it.
void sl_app_host_send_fullscreen(void *userdata, int on);
/* The focused SLUI text field (and its shadow) is all that these keys, or
 * the caret's blink (frame NULL), change: added to what the window redraws
 * in part (then sl_windows_mark_app_pixels). 0: the body changes. */
int sl_app_host_mark_field(void *userdata, const sl_input_frame_t *frame);
/* The pointer is the app's own pixels' (held there, or over them): what it
 * does there the app draws, and says where (PIXELS_DAMAGE). */
int sl_app_host_pixels_have_pointer(const sl_ctx_t *ctx, const void *userdata);
/* Where the app's own pixels are on the screen (SLUI PIXELS); 0: none. */
int sl_app_host_pixels_view(const void *userdata, int32_t *x, int32_t *y, uint32_t *w, uint32_t *h);
/* Where the window changed since it was last asked, on the screen and
 * inside where the app draws ("HOST PIXELS_DAMAGE", the commands a frame
 * changed, the field typed in); 0: nowhere. */
int sl_app_host_pixels_rect(const sl_window_t *win, const void *userdata,
                            uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
