#pragma once
// Game controllers for the apps (docs/gamepad-plan.md, phase 5; SLUI SDK
// 1.0.33). Starlight holds the kernel's gamepad descriptor
// (peos_gamepad_open: the records go to the last one opened) and hands the
// records to the active window, if its app asked ("HOST GAMEPAD 1"), as
// "@SLUI EVENT GAMEPAD ..." lines. A window that stops being active gets a
// STATE with everything released for each controller, and the vibrations it
// started stopped; one that becomes active gets a CONNECT and a STATE for
// each. When no app in front listens, the controllers are the desktop's: a
// pointer and some keys (docs/gamepad-desktop-plan.md, phase 1; the .c).
//
// No polling: the descriptor is waited on with the input (sl_frame_pace,
// sl_gamepad_wake for the idle wait); a still controller wakes nothing.

#include <stddef.h>
#include <stdint.h>

#include "peos/peos.h"
#include "starlight_internal.h"

void sl_gamepad_init(void);
void sl_gamepad_shutdown(void);
// The descriptor (-1 without one): sl_frame_pace waits on it with the input.
int64_t sl_gamepad_fd(void);
// Once a frame: what came, to the active app that listens. Whoever takes it,
// it counts as an input for the screen's light (energy.h).
void sl_gamepad_tick(sl_ctx_t *ctx);
// The controllers connected since the last call: a notification each.
void sl_gamepad_notify(sl_ctx_t *ctx);
// The idle wait ends when a record can be read.
void sl_gamepad_wake(void);

// From the app host (app is the app's userdata, it lives as long as Starlight):
// its window became active or stopped being (the "EVENT ACTIVE" it is told),
void sl_gamepad_app_active(void *app, int active);
// "HOST GAMEPAD on",
void sl_gamepad_app_listen(void *app, int on);
// "HOST GAMEPAD_RUMBLE slot low high lt rt ms",
void sl_gamepad_app_rumble(void *app, uint32_t slot, uint32_t low, uint32_t high, uint32_t lt, uint32_t rt,
                           uint32_t ms);
// its process ended or was stopped: its vibrations stopped, it listens no more.
void sl_gamepad_app_gone(void *app);

// The desktop's part, once a frame from the input: the keys the controllers
// pressed (appended to keys[*n..cap)), the pointer's motion and the wheel
// (added), the mouse buttons they hold (or-ed in); *log_pos when the left
// stick just stopped (the caller logs the pointer's position).
void sl_gamepad_desk_take(peos_input_event_t *keys, uint32_t cap, uint32_t *n, int32_t *dx, int32_t *dy,
                          int32_t *wheel_y, uint8_t *buttons, uint8_t *log_pos);
// Once a frame, before sl_gamepad_desk_take: whether the cross moves the
// ring on Starlight (focus.h) or goes to the app in front. has_window: a
// window is in front; modal: a menu or the app manager open; focus_changed:
// the window in front changed since the last frame. Out: the cross's
// presses for the ring (dirs, up to 16), and Y pressed (the app manager).
void sl_gamepad_desk_ring(int has_window, int modal, int focus_changed, uint8_t *dirs, uint32_t *ndirs,
                          uint8_t *want_manager);
// The last command came from a controller (1), or from the mouse or the
// keys (0): the keyboard on the screen opens only after a controller's.
int sl_gamepad_last_used(void);
void sl_gamepad_keyboard_used(void);
// The keyboard on the screen open (osk.c): B, X and Menu become Backspace,
// Space and Enter, the ring goes on its keys; LT (capitals) and Y (hide)
// taken once a frame.
void sl_gamepad_set_osk(int open);
// Artemis shown (artemis.c): no pointer from the sticks, the left one
// moves the choice as the cross; LB and RB (-1, +1) taken once a frame; the
// keyboard's arrows move the same choice (sl_gamepad_nav: 0 up .. 3 right).
// Settings, Controller, "swap": the key on the right confirms on Starlight's
// pieces, the one under goes back (settings.cfg pad_swap_ab).
void sl_gamepad_set_swap(int swap);
int sl_gamepad_swapped(void);
void sl_gamepad_set_hub(int shown);
// The first controller there: its slot and battery (-1: not known); 0: none.
int sl_gamepad_first(uint32_t *slot, int *battery);
int sl_gamepad_take_lbrb(void);
// Menu pressed with the cross on the app in front: its dock menu opens.
int sl_gamepad_take_app_menu(void);
// R2 on the keyboard on the screen: 1 pressed (dictate), 2 let go (stop), 0.
int sl_gamepad_take_osk_talk(void);
void sl_gamepad_nav(uint8_t dir);
void sl_gamepad_take_osk(uint8_t *shift, uint8_t *hide);
// The Guide button (Starlight's, never an app's): 1 once per press.
int sl_gamepad_take_guide(void);
// The Guide panel open: no app gets the controllers (the one in front gets
// everything released, its vibration stopped; CONNECT and STATE again after).
void sl_gamepad_set_panel(int open);
// The first controller there, in words ("Controller 1 · Bluetooth · 94%"):
// 0 when none. fmt_battery has one %u.
int sl_gamepad_describe(char *out, size_t cap, const char *fmt_battery, const char *name, const char *bt,
                        const char *usb);
// The ring is shown: the cross is on Starlight's pieces.
int sl_gamepad_ring(void);
// The cross was used last: the pointer hidden until a stick or the mouse moves.
int sl_gamepad_pointer_hidden(void);
// The mouse moved or clicked: the pointer shows again.
void sl_gamepad_mouse_used(void);

// Implemented by the app host: one line to the app (if it said hello).
void sl_app_host_gamepad_line(void *app, const char *line, size_t len);
