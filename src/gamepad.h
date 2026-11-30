#pragma once
// Game controllers for the apps (docs/gamepad-plan.md, phase 5; SLUI SDK
// 1.0.33). Starlight holds the kernel's gamepad descriptor
// (peos_gamepad_open: the records go to the last one opened) and hands the
// records to the active window, if its app asked ("HOST GAMEPAD 1"), as
// "@SLUI EVENT GAMEPAD ..." lines. A window that stops being active gets a
// STATE with everything released for each controller, and the vibrations it
// started stopped; one that becomes active gets a CONNECT and a STATE for
// each. Nothing else: the desktop does not move with the controllers.
//
// No polling: the descriptor is waited on with the input (sl_frame_pace,
// sl_gamepad_wake for the idle wait); a still controller wakes nothing.

#include <stddef.h>
#include <stdint.h>

void sl_gamepad_init(void);
void sl_gamepad_shutdown(void);
// The descriptor (-1 without one): sl_frame_pace waits on it with the input.
int64_t sl_gamepad_fd(void);
// Once a frame: what came, to the active app that listens.
void sl_gamepad_tick(void);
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

// Implemented by the app host: one line to the app (if it said hello).
void sl_app_host_gamepad_line(void *app, const char *line, size_t len);
