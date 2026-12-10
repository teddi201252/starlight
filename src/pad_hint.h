#pragma once
// The controller's keys where Starlight says which one to press (the Game
// Hub, the Guide panel, the keyboard on the screen): always the same
// symbols, for every controller (design/starlight-gamepad/, "I simboli dei
// tasti"; AGENTS.md). One colour, the accent, on the dark key: the diamond
// of the four keys on the right with the one to press full (by position),
// L1 R1 L2 R2 in words, three lines for Menu, two windows for View, PeOS's
// sun for the Guide button. Confirm and Back follow Settings' "swap"
// (gamepad.h): the key under or the one on the right.

#include "starlight_internal.h"

typedef enum {
    SL_PAD_HINT_CONFIRM = 0,   // the key under (or right, swapped)
    SL_PAD_HINT_BACK,          // the key on the right (or under, swapped)
    SL_PAD_HINT_WEST,          // the key on the left
    SL_PAD_HINT_NORTH,         // the key on top
    SL_PAD_HINT_L1,
    SL_PAD_HINT_R1,
    SL_PAD_HINT_L2,
    SL_PAD_HINT_R2,
    SL_PAD_HINT_MENU,
    SL_PAD_HINT_VIEW,
    SL_PAD_HINT_GUIDE,
} sl_pad_hint_t;

#define SL_PAD_HINT_H 30u

// The key's width (30, or 40 for the words).
uint32_t sl_pad_hint_width(sl_pad_hint_t k);
// Drawn from x, its middle on the line cy; its width.
uint32_t sl_pad_hint_draw(sl_ctx_t *ctx, const sl_target_t *t, sl_pad_hint_t k, int32_t x, int32_t cy);
