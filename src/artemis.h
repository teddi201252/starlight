#pragma once
// Artemis (docs/gamepad-desktop-plan.md, phase 5; design/starlight-
// gamepad/): another way of drawing Starlight's desktop, for the sofa. Full
// screen, a few big things, all within reach of the cross, A and B: the apps
// used lately with their covers, all the apps, quick settings, back to the
// desktop. The apps are the usual ones, all the same: none is "a game". Any
// app opened from it goes to full screen; closed, or sent down from the
// Guide panel ("Back to Artemis"), Artemis shows again.
//
// There is no pointer in it: the ring (focus.h) is the choice, the cross and
// the left stick move it, A opens, B goes back, X or Menu shows an app's
// page, LB and RB change the category of all the apps, Y searches (the
// keyboard on the screen). The keyboard and the mouse work too. Still, it
// does no work: it is drawn only when something changed.

#include "starlight_internal.h"
#include "starlight_input.h"
#include "focus.h"

// On (from the Guide panel) or off (back to the desktop).
void sl_hub_set(sl_ctx_t *ctx, int on);
int sl_hub_on(void);
// On and drawn: no app in full screen in front of it.
int sl_hub_shown(sl_ctx_t *ctx);
// Once a frame, after the input is read: 1 when Artemis took it all (it is
// shown), the rest of Starlight gets nothing.
int sl_hub_input(sl_ctx_t *ctx, sl_input_frame_t *in);
// A window just opened: from Artemis, it goes to full screen; every app
// opened counts as used lately.
void sl_hub_window_opened(sl_ctx_t *ctx, const char *bundle);
// The search of all the apps takes the keyboard on the screen (osk.c).
int sl_hub_typing(void);
// Its search on the screen, while it is typed in.
int sl_hub_search_rect(sl_ctx_t *ctx, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
// Dictated words into the search (the keyboard on the screen).
void sl_hub_search_insert(sl_ctx_t *ctx, const char *text);
// Y: the search of all the apps.
void sl_hub_search(sl_ctx_t *ctx);
// Its pieces for the ring (modal while shown).
int sl_hub_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l);
int sl_hub_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y);
// A layer, under the app in full screen.
void sl_hub_render(sl_ctx_t *ctx);
