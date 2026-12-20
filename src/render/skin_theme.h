#pragma once

// The skin over the system's (docs/skin-colors-plan.md, phase 8): what a
// theme changes, baked into a small skin that Starlight lays over the main
// one (sl_skin_set_overlay). Plain C, no system calls: the host test runs
// it, Starlight runs it on its bake thread.
//
// Two recipes: the system's (soft, /starlight/skin/skin.cfg) and, if the
// theme has one, the theme's (skin/skin.cfg of its .petheme). Baked:
//   - the system's surfaces, tiles and shapes whose style or ground come
//     out other with the theme's colours or the theme's own color/style
//     lines (with the system's colours and no theme skin: nothing);
//   - every line of the theme's recipe (its entries carry
//     SLSK_FLAG_THEME); its files are read through `read`.
// Only the mode in use: by day no "-n" piece, at night no piece that has a
// "-n" one beside it (a piece given in one version only serves both).

#include <stddef.h>
#include <stdint.h>

#include "render/skin_bake.h"

#define SKT_COLOURS_MAX 8

typedef struct {
    const char *base;              // the system's recipe (text)
    const char *theme;             // the theme's recipe, or NULL
    int night;
    // The theme's colours over the recipes' variables (ground, shadow...).
    int ncolours;
    const char *colour_names[SKT_COLOURS_MAX];
    skb_rgb_t colours[SKT_COLOURS_MAX];
    float alphas[SKT_COLOURS_MAX];
    skb_mask_fn base_mask;         // the main skin's masks (the fin's)
    void *base_mask_user;
    skb_read_fn read;              // the theme's files, by plain name
    void *read_user;
} skt_job_t;

typedef struct {
    int entries;                   // in the file
    int from_system;               // of them, baked again from the system's recipe
    int from_theme;                // of them, the theme's
    int line;                      // where it went wrong (0 if not a line's fault)
    int theme_line;                // 1: the line is the theme's recipe's
    char error[160];
} skt_result_t;

// The skin file (malloc'd) and its size, or NULL: nothing to lay over (no
// error) or an error (res->error). The recipes are only read.
uint8_t *skt_bake(const skt_job_t *job, size_t *len, skt_result_t *res);
