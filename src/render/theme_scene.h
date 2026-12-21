#pragma once

// A theme seen at its real size (docs/skin-colors-plan.md, phase 19;
// design/theme-editor, "Anteprima"): its skin baked over the system's, then
// a desktop drawn with it as Starlight draws one: the wallpaper, the top bar,
// the dock with its tiles (one under the mouse), a window with its bar and
// the controls of an app (a button, the primary one, one switched off, a
// field, a switch, segments, a bar) and a menu. The same pieces, controls
// and fonts as Starlight (render/control.c, render/surface.c, render/blit.c,
// render/win_bar.c): Theme Editor's Preview. Plain C.

#include <stddef.h>
#include <stdint.h>

#include "render/control.h"
#include "render/theme_preview.h"

// The words of the scene, in the user's language.
typedef struct {
    const char *app;            // the top bar: the app in front
    const char *clock;
    const char *title;          // the window's
    const char *cancel, *save, *off;
    const char *field;          // the field's hint
    const char *toggle;         // the switch's label
    const char *seg[3];
    const char *menu[3];
} sl_scene_words_t;

typedef struct {
    const sl_preview_job_t *job;    // the skin: the system's, the theme's recipe over it
    const sl_ctl_color_t *theme;    // the mode's colours, SLSK_TOK_COUNT of them
    const uint8_t *bg;              // the wallpaper, RGBA (straight), or NULL: a wash of the theme's colours
    uint32_t bg_w, bg_h;
    sl_scene_words_t words;
} sl_scene_job_t;

// The scene into rgba (w x h, straight alpha: the corners round by radius).
// 0, or -1 (the theme's skin does not bake: err says why).
int sl_theme_scene(const sl_scene_job_t *s, uint8_t *rgba, uint32_t w, uint32_t h, uint32_t radius, char *err,
                   size_t err_cap);

// One piece of the skin as Starlight draws it, in the middle of rgba (W x H):
// on the theme's ground (bg_canvas, where its soft shadows show), or clear 1:
// see-through (drawn on black and on white, the alpha from the difference).
// The entry (its night name when j->job->night: "window-n-a") in a box w x h
// (0 x 0: a piece that does not stretch, a shape or a cursor, at its own
// size), or the apps' control of control_kind ("raised": its night line too)
// at w x h with corners r. at (or NULL): where the box starts, a cursor's
// hot spot. Theme Editor's drawn pieces and pointers. 0, or -1 (err: the
// skin does not bake, or has no such piece).
int sl_theme_piece(const sl_scene_job_t *j, const char *entry, const char *control_kind, uint32_t w, uint32_t h,
                   uint32_t r, uint8_t *rgba, uint32_t W, uint32_t H, int clear, int32_t at[2], char *err,
                   size_t err_cap);
// A line of text in a font of the theme's skin baked over the system's
// ("ui-17", "clock-136"), ink on ground, from the left, its line in the
// middle of H: Theme Editor's samples of its fonts. *used: its width.
int sl_theme_text(const sl_scene_job_t *j, const char *font, const char *text, const uint8_t ink[3],
                  const uint8_t ground[3], uint8_t *rgba, uint32_t W, uint32_t H, uint32_t *used, char *err,
                  size_t err_cap);
// The top of a window on the wallpaper (design/impostazioni, "La barra
// delle finestre"): the window from side px in on each side and top px
// down, running past the bottom, with its bar as Starlight draws it
// (j->words.title its title). Settings' window bar. 0, or -1 (err).
int sl_theme_window_top(const sl_scene_job_t *j, uint8_t *rgba, uint32_t w, uint32_t h, uint32_t radius,
                        uint32_t side, uint32_t top, char *err, size_t err_cap);
