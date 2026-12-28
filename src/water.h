#pragma once

// The water of the volume widget (docs/release-1.0.0-plan.md, phase 20): a
// surface that moves as water does, in a vessel seen from the side. Points
// along it, each pulled by its neighbours (a wave runs, comes back from the
// walls), and a level that goes where the volume is. Left alone it calms down
// and stops, flat, at the level: then nothing is computed nor drawn. Pure C,
// checked on the host (tests/host/test_water.c).

#include <stdint.h>

#define SL_WATER_W 84                       // as wide as the capsule
#define SL_WATER_DX 2
#define SL_WATER_N (SL_WATER_W / SL_WATER_DX + 1)

typedef struct {
    float h[SL_WATER_N], v[SL_WATER_N];     // the surface over the level (px, up) and its speed (px/s)
    float level, level_v, target;           // the level from the bottom (px)
    float left;                             // time not yet computed (s)
    uint8_t ready, moving;
} sl_water_t;

// The level at once, no wave (the first time, or no animations).
void sl_water_still(sl_water_t *w, float level);
// The level to go to; the hand that took it there is at x (0..SL_WATER_W).
void sl_water_to(sl_water_t *w, float level, float x);
// Pushed sideways by px (> 0: to the right): it piles up on that side.
void sl_water_side(sl_water_t *w, float px);
// The vessel moved down by px (up: < 0): the middle goes up, the sides down.
void sl_water_bob(sl_water_t *w, float px);
// dt seconds later: 1 while it moves.
int sl_water_step(sl_water_t *w, float dt);
// The surface at x, from the bottom (px).
float sl_water_at(const sl_water_t *w, float x);
