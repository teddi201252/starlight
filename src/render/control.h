#pragma once

// The surface of an app's control from the skin (docs/skin-colors-plan.md,
// phase 10): a "control KIND ..." entry (slsk.h) with the theme's colours of
// the moment, as the style render/surface.c renders and keeps in its cache.
// Plain C, no allocation: shared by Starlight and the host tests.

#include <stdint.h>

#include "render/slsk.h"
#include "render/surface.h"

// A theme colour: the layout of Starlight's sl_ui_color_t.
typedef struct {
    uint8_t r, g, b, a;
} sl_ctl_color_t;

// The theme's outline as strong as its shadows are faint (both opaque: none;
// both transparent: all of it), times its own alpha.
uint8_t sl_ctl_outline_alpha(const sl_ctl_color_t *outline, const sl_ctl_color_t *dark, const sl_ctl_color_t *light);

// A control colour with the theme's colours (SLSK_TOK_COUNT of them).
sl_ctl_color_t sl_ctl_color(const slsk_ccolor_t *c, const sl_ctl_color_t *theme);

// The style of control c with the theme's colours.
void sl_ctl_style(const slsk_control_t *c, const sl_ctl_color_t *theme, sl_surf_style_t *out);
