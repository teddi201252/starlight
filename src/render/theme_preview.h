#pragma once

// A theme's miniature (docs/skin-colors-plan.md, phase 15; design/impostazioni,
// "Tema: i temi installati"): its skin baked over the system's, a small
// desktop drawn with it at full size (the dock with its tiles, a window with
// its bar and buttons) and shrunk to w x h with round corners. Settings
// shows one per installed theme. Plain C: the skin's code of Starlight.

#include <stddef.h>
#include <stdint.h>

#include "render/skin.h"
#include "render/skin_bake.h"

#define SL_PREVIEW_COLOURS 6   // ground, shadow, light, outline, accent, neon

typedef struct {
    const char *base_recipe;        // the system's skin.cfg
    const sl_skin_t *base;          // the system's skin: its pieces where the theme has none, its masks
    const char *theme_recipe;       // the theme's skin.cfg, or NULL (only its colours)
    skb_read_fn read;               // the theme's files
    void *read_user;
    int night;
    skb_rgb_t colours[SL_PREVIEW_COLOURS];
    float alphas[SL_PREVIEW_COLOURS];
    uint8_t ink[3];                 // the theme's text_primary: the buttons' glyphs
    uint8_t muted[3];               // text_secondary: the lines of text in the window
} sl_preview_job_t;

// The miniature into rgba (w x h, straight alpha). 0, or -1 (the theme's
// skin does not bake: err says why, as Starlight would log it).
// Only the theme's skin baked over the system's recipe, as Starlight bakes
// it: the file (malloc'd, 16-byte aligned) and its size, or NULL (nothing to
// lay over, or err says what failed). *from_theme: its entries the theme's.
// job->base may be NULL (the fin's masks are then the recipe's own).
uint8_t *sl_theme_bake(const sl_preview_job_t *job, size_t *len, int *from_theme, char *err, size_t err_cap);
int sl_theme_preview(const sl_preview_job_t *job, uint8_t *rgba, uint32_t w, uint32_t h, char *err, size_t err_cap);
