#pragma once

// The measures of Starlight's parts from the skin (docs/skin-colors-plan.md,
// phase 14): each module keeps its own in a struct with soft's values, and
// fills it from "metrics GROUP KEY=VALUE" lines when the skin changes
// (sl_skin_metrics_all, from skin_changed). Nothing is looked up while
// drawing.

#include <stddef.h>
#include <stdint.h>

#include "render/skin.h"

typedef struct {
    const char *key;
    void *var;          // uint32_t, or int32_t with is_signed
    int32_t def;        // soft's
    uint8_t is_signed;
} sl_mbind_t;

static inline void sl_metrics_bind(const sl_skin_t *skin, const char *group, const sl_mbind_t *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int32_t v = skin ? sl_skin_metric_int(skin, group, b[i].key, b[i].def) : b[i].def;
        if (b[i].is_signed) {
            *(int32_t *)b[i].var = v;
        } else {
            *(uint32_t *)b[i].var = v < 0 ? (uint32_t)b[i].def : (uint32_t)v;   // a size is not negative
        }
    }
}

// The size of a baked sprite's shape (its width or height less its shadow's
// margins): what a tile or a fin really is, whatever the metrics say. The
// tiles of a theme's skin baked at another size move the layout with them.
static inline uint32_t sl_skin_shape_size(const sl_skin_t *skin, const char *name, int height, uint32_t def) {
    const slsk_entry_t *e = skin ? sl_skin_find(skin, name) : NULL;
    if (!e || !e->width || !e->height) return def;
    uint32_t v = height ? (uint32_t)e->height - e->pad_t - e->pad_b : (uint32_t)e->width - e->pad_l - e->pad_r;
    return v ? v : def;
}

void sl_skin_metrics_bar(const sl_skin_t *skin);
void sl_skin_metrics_dock(const sl_skin_t *skin);
void sl_skin_metrics_fin(const sl_skin_t *skin);
void sl_skin_metrics_manager(const sl_skin_t *skin);
void sl_skin_metrics_desk(const sl_skin_t *skin);
void sl_skin_metrics_menu(const sl_skin_t *skin);
void sl_skin_metrics_notify(const sl_skin_t *skin);
void sl_skin_metrics_music(const sl_skin_t *skin);
void sl_skin_metrics_clipboard(const sl_skin_t *skin);
void sl_skin_metrics_osk(const sl_skin_t *skin);
void sl_skin_metrics_artemis(const sl_skin_t *skin);
void sl_skin_metrics_guide(const sl_skin_t *skin);
void sl_skin_metrics_sysmenu(const sl_skin_t *skin);

static inline void sl_skin_metrics_all(const sl_skin_t *skin) {
    sl_skin_metrics_bar(skin);
    sl_skin_metrics_dock(skin);
    sl_skin_metrics_fin(skin);
    sl_skin_metrics_manager(skin);
    sl_skin_metrics_desk(skin);
    sl_skin_metrics_menu(skin);
    sl_skin_metrics_notify(skin);
    sl_skin_metrics_music(skin);
    sl_skin_metrics_clipboard(skin);
    sl_skin_metrics_osk(skin);
    sl_skin_metrics_artemis(skin);
    sl_skin_metrics_guide(skin);
    sl_skin_metrics_sysmenu(skin);
}
