// A theme's miniature: see theme_preview.h.
#include "render/theme_preview.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "render/blit.h"
#include "render/skin_theme.h"
#include "render/win_bar.h"

#define SCALE 6u        // drawn at full size, then shrunk this much
#define CORNER 12u      // the miniature's corners, in its pixels

// The masks of "shape" lines: the system skin's.
static const uint8_t *base_mask(void *user, const char *name, int *w, int *h) {
    const sl_skin_t *base = user;
    const slsk_entry_t *e = base ? sl_skin_find(base, name) : NULL;
    if (!e || e->kind != SLSK_KIND_MASK) return NULL;
    *w = e->width;
    *h = e->height;
    return sl_skin_data(base, e);
}

static const slsk_entry_t *piece(const sl_skin_t *base, const char *day, const char *night, int is_night) {
    const slsk_entry_t *e = is_night ? sl_skin_find(base, night) : NULL;
    return e ? e : sl_skin_find(base, day);
}

static void sprite(const sl_target_t *t, const sl_skin_t *base, const slsk_entry_t *e, int32_t x, int32_t y,
                   uint32_t w, uint32_t h) {
    if (!e || (e->kind != SLSK_KIND_OPAQUE && e->kind != SLSK_KIND_PREMUL)) return;
    // the box with the shadow's margins, as Starlight draws its pieces
    sl_blit_sprite(t, e, sl_skin_data(base, e), x - e->pad_l, y - e->pad_t, w + e->pad_l + e->pad_r,
                   h + e->pad_t + e->pad_b);
}

static void glyph(const sl_target_t *t, const sl_skin_t *base, const char *name, int32_t cx, int32_t cy,
                  const uint8_t ink[3]) {
    const slsk_entry_t *e = sl_skin_find(base, name);
    if (!e || e->kind != SLSK_KIND_MASK) return;
    sl_blit_mask(t, sl_skin_data(base, e), e->width, e->height, e->width, cx - (int32_t)e->width / 2,
                 cy - (int32_t)e->height / 2, ink[0], ink[1], ink[2], 255u);
}

static void bar(const sl_target_t *t, int32_t x, int32_t y, uint32_t w, uint32_t h, const uint8_t c[3], uint8_t a) {
    uint8_t *m = malloc((size_t)w * h);
    if (!m) return;
    memset(m, 255, (size_t)w * h);
    sl_blit_mask(t, m, w, h, w, x, y, c[0], c[1], c[2], a);
    free(m);
}

// The desktop at full size: the dock, a window with the skin's frame.
static void draw(const sl_skin_t *base, int night, uint8_t *bgra, uint32_t W, uint32_t H, const uint8_t ground[3],
                 const uint8_t ink[3], const uint8_t muted[3]) {
    for (size_t i = 0; i < (size_t)W * H; i++) {
        bgra[i * 4u] = ground[2], bgra[i * 4u + 1u] = ground[1], bgra[i * 4u + 2u] = ground[0], bgra[i * 4u + 3u] = 255;
    }
    sl_target_t t = { bgra, (size_t)W * 4u, 4u, 0, 0, (int32_t)W, (int32_t)H };
    // the dock and its tiles (as big as their sprites, phase 14)
    const slsk_entry_t *tile = piece(base, "dock-blank", "dock-n-blank", night);
    uint32_t ts = tile ? (uint32_t)(tile->width - tile->pad_l - tile->pad_r) : 60u;
    int32_t dx = 28, dw = (int32_t)ts + 32, dy = 48, dh = (int32_t)H - 96;
    sprite(&t, base, piece(base, "dock-a", "dock-n-a", night), dx, dy, (uint32_t)dw, (uint32_t)dh);
    for (int i = 0; i < 6; i++) {
        int32_t ty = dy + 22 + i * ((int32_t)ts + 18);
        if (ty + (int32_t)ts > dy + dh - 22) break;
        sprite(&t, base, tile, dx + 16, ty, ts, ts);
    }
    // the window: its frame, the bar, the buttons by the skin's metrics
    int32_t wx = dx + dw + 60, wy = 52, ww = (int32_t)W - wx - 44, wh = (int32_t)H - 104;
    sprite(&t, base, piece(base, "window-a", "window-n-a", night), wx, wy, (uint32_t)ww, (uint32_t)wh);
    int32_t padx = sl_skin_metric_int(base, "window", "pad_x", 22), padt = sl_skin_metric_int(base, "window", "pad_top", 18);
    int32_t barh = sl_skin_metric_int(base, "window", "bar", 40), barx = sl_skin_metric_int(base, "window", "bar_x", 0);
    int32_t btn = sl_skin_metric_int(base, "window", "btn", 28), gap = sl_skin_metric_int(base, "window", "btn_gap", 10);
    const char *side = sl_skin_metric_word(base, "window", "buttons", "left");
    const slsk_entry_t *tb = piece(base, "titlebar-a", "titlebar-n-a", night);
    if (tb) sprite(&t, base, tb, wx + barx, wy + padt, (uint32_t)(ww - 2 * barx), (uint32_t)barh);
    const slsk_entry_t *b = piece(base, "win-btn-a", "win-btn-n-a", night);
    const slsk_entry_t *bc = piece(base, "win-btn-close-a", "win-btn-close-n-a", night);
    static const char *const glyphs[3] = { "win-close", "win-min", "win-max" };
    int right = !strcmp(side, "right");
    // a box may be lower than it is wide (btn_h, phase 16)
    int32_t btnh = strcmp(sl_skin_metric_word(base, "window", "btn_shape", "circle"), "box")
                       ? btn
                       : sl_skin_metric_int(base, "window", "btn_h", btn);
    if (btnh < 8 || btnh > barh) btnh = btn;
    int32_t bxin = sl_skin_metric_int(base, "window", "btn_x", padx);
    // where window.c puts them (render/win_bar.c): layout=, or the older keys
    sl_bar_layout_t lay;
    const char *lw = sl_skin_metric_word(base, "window", "layout", NULL);
    if (!lw || !sl_bar_layout_parse(lw, &lay, NULL)) {
        int8_t order[3];
        uint8_t nb = 0u;
        for (const char *p = sl_skin_metric_word(base, "window", "order", "close,min,max"); *p && nb < 3u;) {
            int g = !strncmp(p, "close", 5) ? SL_BAR_CLOSE : !strncmp(p, "min", 3) ? SL_BAR_MIN
                    : !strncmp(p, "max", 3) ? SL_BAR_MAX : -1;
            int dup = 0;
            for (uint8_t k = 0u; k < nb; k++) dup |= order[k] == g;
            if (g >= 0 && !dup) order[nb++] = (int8_t)g;
            const char *c = strchr(p, ',');
            if (!c) break;
            p = c + 1;
        }
        sl_bar_layout_keys(&lay, right, !strcmp(sl_skin_metric_word(base, "window", "title", "center"), "left"),
                           strcmp(sl_skin_metric_word(base, "window", "accent_dot", "yes"), "no") != 0, order, nb);
    }
    sl_bar_sizes_t z = { (uint32_t)padx, (uint32_t)btn, (uint32_t)gap, (uint32_t)bxin,
                         (uint32_t)sl_skin_metric_int(base, "window", "title_x", padx) };
    sl_bar_place_t pl;
    sl_bar_place(&lay, &z, (uint32_t)ww, &pl);
    int32_t by = wy + padt + (barh - btnh) / 2;
    for (int g = SL_BAR_CLOSE; g <= SL_BAR_MAX; g++) {
        if (!pl.on[g]) continue;
        int32_t bx = wx + pl.x[g];
        sprite(&t, base, g == SL_BAR_CLOSE && bc ? bc : b, bx, by, (uint32_t)btn, (uint32_t)btnh);
        glyph(&t, base, glyphs[g], bx + btn / 2, by + btnh / 2, ink);
    }
    // a few lines of text, faint: what a window holds
    int32_t lx = wx + padx + 8, ly = wy + padt + barh + 34;
    static const uint32_t lens[4] = { 60u, 42u, 50u, 30u };
    for (int i = 0; i < 4; i++) {
        uint32_t len = (uint32_t)(ww - 2 * padx - 16) * lens[i] / 100u;
        if (ly + 14 > wy + wh - 30) break;
        bar(&t, lx, ly, len, 14u, i == 0 ? ink : muted, i == 0 ? 150 : 110);
        ly += 34;
    }
}

uint8_t *sl_theme_bake(const sl_preview_job_t *job, size_t *len, int *from_theme, char *err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    if (from_theme) *from_theme = 0;
    *len = 0;
    if (!job || !job->base_recipe) return NULL;
    // the theme's skin over the system's, as Starlight bakes it
    static const char *const day_names[SL_PREVIEW_COLOURS] = { "ground", "shadow", "light", "outline", "accent", "neon" };
    static const char *const night_names[SL_PREVIEW_COLOURS] = { "ground-n", "shadow-n", "light-n", "outline-n", "accent", "neon" };
    skt_job_t j;
    memset(&j, 0, sizeof(j));
    j.base = job->base_recipe;
    j.theme = job->theme_recipe;
    j.night = job->night;
    j.ncolours = SL_PREVIEW_COLOURS;
    for (int i = 0; i < SL_PREVIEW_COLOURS; i++) {
        j.colour_names[i] = job->night ? night_names[i] : day_names[i];
        j.colours[i] = job->colours[i];
        j.alphas[i] = job->alphas[i];
    }
    if (job->base) {
        j.base_mask = base_mask;
        j.base_mask_user = (void *)job->base;
    }
    j.read = job->read;
    j.read_user = job->read_user;
    skt_result_t res;
    size_t n = 0;
    uint8_t *file = skt_bake(&j, &n, &res);
    if (!file) {
        if (res.error[0] && err) snprintf(err, err_cap, "line %d%s: %s", res.line, res.theme_line ? " (theme)" : "", res.error);
        return NULL;
    }
    uint8_t *aligned = malloc(n);   // 16-byte aligned, as the skin wants
    if (aligned) memcpy(aligned, file, n);
    free(file);
    if (aligned) {
        *len = n;
        if (from_theme) *from_theme = res.from_theme;
    }
    return aligned;
}

int sl_theme_preview(const sl_preview_job_t *job, uint8_t *rgba, uint32_t w, uint32_t h, char *err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    if (!job || !job->base || !rgba || !w || !h) return -1;
    sl_skin_t over;
    memset(&over, 0, sizeof(over));
    int has_over = 0;
    if (job->base_recipe) {
        size_t len = 0;
        uint8_t *aligned = sl_theme_bake(job, &len, NULL, err, err_cap);
        if (!aligned && err && err[0]) return -1;
        has_over = aligned && sl_skin_parse(&over, aligned, len);
        if (!has_over) free(aligned);
    }
    const sl_skin_t *was = g_sl_skin_overlay;
    if (has_over) sl_skin_set_overlay(&over, NULL);   // sl_skin_find looks there first
    uint32_t W = w * SCALE, H = h * SCALE;
    uint8_t *big = malloc((size_t)W * H * 4u);
    int rc = -1;
    if (big) {
        uint8_t ground[3] = { (uint8_t)(job->colours[0].r * 255.0f + 0.5f), (uint8_t)(job->colours[0].g * 255.0f + 0.5f),
                              (uint8_t)(job->colours[0].b * 255.0f + 0.5f) };
        draw(job->base, job->night, big, W, H, ground, job->ink, job->muted);
        // shrunk by a box of SCALE x SCALE, the corners round
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                uint32_t s[3] = { 0, 0, 0 };
                for (uint32_t yy = 0; yy < SCALE; yy++) {
                    const uint8_t *p = big + (((size_t)(y * SCALE + yy) * W) + x * SCALE) * 4u;
                    for (uint32_t xx = 0; xx < SCALE; xx++, p += 4) s[0] += p[2], s[1] += p[1], s[2] += p[0];
                }
                uint8_t *o = rgba + ((size_t)y * w + x) * 4u;
                for (int c = 0; c < 3; c++) o[c] = (uint8_t)(s[c] / (SCALE * SCALE));
                // the corner: coverage of a circle of radius CORNER, by 4 x 4 samples
                float cx = x < CORNER ? (float)CORNER : x >= w - CORNER ? (float)(w - CORNER) : -1.0f;
                float cy = y < CORNER ? (float)CORNER : y >= h - CORNER ? (float)(h - CORNER) : -1.0f;
                uint32_t in = 16u;
                if (cx >= 0.0f && cy >= 0.0f) {
                    in = 0;
                    for (int sy = 0; sy < 4; sy++) {
                        for (int sx = 0; sx < 4; sx++) {
                            float px = (float)x + (sx + 0.5f) / 4.0f - cx, py = (float)y + (sy + 0.5f) / 4.0f - cy;
                            if (px * px + py * py <= (float)(CORNER * CORNER)) in++;
                        }
                    }
                }
                o[3] = (uint8_t)(in * 255u / 16u);
            }
        }
        free(big);
        rc = 0;
    }
    sl_skin_set_overlay(was, NULL);
    if (has_over) sl_skin_free(&over);
    return rc;
}
