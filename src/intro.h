// Starlight's start (docs/boot-animation-plan.md, phase 3): intro.c.
#pragma once
#include "starlight.h"

// Before the first frame: the setting, the pictures, the cursor hidden.
void sl_intro_init(sl_ctx_t *ctx);
// The first frame drawn whole (before the first present: no flash of the desktop).
void sl_intro_paint_first(sl_ctx_t *ctx);
// Whether it is still on the screen (the cursor stays hidden meanwhile).
int sl_intro_active(void);
// Each frame: where it changes, into the damage; done at its end.
void sl_intro_tick(sl_ctx_t *ctx);
void sl_intro_wake(void);
// The layer on top of the others: it draws in the damage.
void sl_intro_render(sl_ctx_t *ctx);
// --intro-at=MS (tests): the start stays on that frame; -2 (--no-intro): no start at all.
void sl_intro_hold(int32_t ms);
