#include "clip_thumb.h"

#include <stdlib.h>

#define CHECK 6            // a square of the checkerboard
#define SAMPLES 8u         // at most 8 x 8 pixels averaged for one

void sl_clip_thumb_fit(uint32_t w, uint32_t h, uint32_t box_w, uint32_t box_h, uint32_t *tw, uint32_t *th) {
    uint32_t a = w, b = h;
    if (w > box_w || h > box_h) {
        if ((uint64_t)w * box_h >= (uint64_t)h * box_w) {   // the width decides
            a = box_w;
            b = (uint32_t)(((uint64_t)h * box_w + w / 2u) / (w ? w : 1u));
        } else {
            b = box_h;
            a = (uint32_t)(((uint64_t)w * box_h + h / 2u) / (h ? h : 1u));
        }
    }
    *tw = a ? a : 1u;
    *th = b ? b : 1u;
}

int sl_clip_thumb_make(const uint32_t *px, uint32_t w, uint32_t h, uint32_t box_w, uint32_t box_h, sl_clip_thumb_t *out) {
    uint32_t tw, th;
    *out = (sl_clip_thumb_t){ 0 };
    if (!px || !w || !h || !box_w || !box_h) return 0;
    sl_clip_thumb_fit(w, h, box_w, box_h, &tw, &th);
    uint32_t *o = malloc((size_t)tw * th * 4u);
    if (!o) return 0;
    for (uint32_t y = 0; y < th; y++) {
        uint32_t y0 = (uint32_t)((uint64_t)y * h / th), y1 = (uint32_t)((uint64_t)(y + 1u) * h / th);
        if (y1 <= y0) y1 = y0 + 1u;
        uint32_t ny = y1 - y0 < SAMPLES ? y1 - y0 : SAMPLES;
        for (uint32_t x = 0; x < tw; x++) {
            uint32_t x0 = (uint32_t)((uint64_t)x * w / tw), x1 = (uint32_t)((uint64_t)(x + 1u) * w / tw);
            if (x1 <= x0) x1 = x0 + 1u;
            uint32_t nx = x1 - x0 < SAMPLES ? x1 - x0 : SAMPLES;
            uint32_t sa = 0, sr = 0, sg = 0, sb = 0, n = nx * ny;
            for (uint32_t j = 0; j < ny; j++) {
                const uint32_t *row = px + (size_t)(y0 + j * (y1 - y0) / ny) * w;
                for (uint32_t i = 0; i < nx; i++) {
                    uint32_t c = row[x0 + i * (x1 - x0) / nx], a = c >> 24;
                    sa += a;
                    sr += ((c >> 16) & 255u) * a;
                    sg += ((c >> 8) & 255u) * a;
                    sb += (c & 255u) * a;
                }
            }
            uint32_t d = 255u * n, a = (sa + n / 2u) / n;
            o[(size_t)y * tw + x] = a << 24 | ((sr + d / 2u) / d) << 16 | ((sg + d / 2u) / d) << 8 | (sb + d / 2u) / d;
            if (a < 255u) out->alpha = 1u;
        }
    }
    out->px = o;
    out->w = tw;
    out->h = th;
    return 1;
}

void sl_clip_thumb_free(sl_clip_thumb_t *t) {
    free(t->px);
    *t = (sl_clip_thumb_t){ 0 };
}

// How much of the pixel px, py is inside a w x h box with corners r: 0..255.
static uint32_t inside(int32_t px, int32_t py, int32_t w, int32_t h, int32_t r) {
    if (px < 0 || py < 0 || px >= w || py >= h) return 0u;
    int32_t dx = px < r ? r - px : px >= w - r ? px - (w - r) + 1 : 0;
    int32_t dy = py < r ? r - py : py >= h - r ? py - (h - r) + 1 : 0;
    if (dx <= 0 || dy <= 0) return 255u;
    uint32_t n = 0;   // 4 x 4 points of the pixel, in eighths
    for (int32_t j = 0; j < 4; j++) {
        for (int32_t i = 0; i < 4; i++) {
            int32_t ex = dx * 8 - 1 - i * 2, ey = dy * 8 - 1 - j * 2;
            if (ex * ex + ey * ey <= r * r * 64) n++;
        }
    }
    return n * 255u / 16u;
}

static void put(const sl_target_t *t, int32_t x, int32_t y, uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
    if (!a || x < t->clip_x0 || y < t->clip_y0 || x >= t->clip_x1 || y >= t->clip_y1) return;
    uint8_t *p = t->px + (size_t)y * t->stride + (size_t)x * t->bpp;
    p[0] = (uint8_t)((b * a + p[0] * (255u - a) + 127u) / 255u);
    p[1] = (uint8_t)((g * a + p[1] * (255u - a) + 127u) / 255u);
    p[2] = (uint8_t)((r * a + p[2] * (255u - a) + 127u) / 255u);
}

void sl_clip_box(const sl_target_t *t, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t r, uint32_t rgb,
                 uint8_t alpha) {
    for (int32_t j = 0; j < (int32_t)h; j++)
        for (int32_t i = 0; i < (int32_t)w; i++)
            put(t, x + i, y + j, (rgb >> 16) & 255u, (rgb >> 8) & 255u, rgb & 255u,
                inside(i, j, (int32_t)w, (int32_t)h, (int32_t)r) * alpha / 255u);
}

void sl_clip_thumb_draw(const sl_target_t *t, const sl_clip_thumb_t *th, int32_t x, int32_t y, uint32_t box_w,
                        uint32_t box_h, uint32_t box_r, uint8_t night) {
    if (!th || !th->px) return;
    int32_t w = (int32_t)th->w, h = (int32_t)th->h;
    int32_t r = box_r > 2u ? (int32_t)box_r - 2 : 0;
    if (r > w / 4) r = w / 4;
    if (r > h / 4) r = h / 4;
    x += ((int32_t)box_w - w) / 2;
    y += ((int32_t)box_h - h) / 2;
    const uint32_t light = night ? 0x2C3654u : 0xF4F6FAu, dark = night ? 0x1B2339u : 0xCDD2DCu;
    const uint32_t edge = night ? 0x8FA3C0u : 0x111626u, edge_a = night ? 97u : 36u;   // 38 %, 14 %
    for (int32_t j = 0; j < h; j++) {
        for (int32_t i = 0; i < w; i++) {
            uint32_t in = inside(i, j, w, h, r);
            if (!in) continue;
            uint32_t c = th->px[(size_t)j * (size_t)w + (size_t)i], left = 255u - (c >> 24);
            uint32_t v[3] = { (c >> 16) & 255u, (c >> 8) & 255u, c & 255u };
            if (left) {
                uint32_t k = ((i / CHECK + j / CHECK) & 1) ? dark : light;
                for (int n = 0; n < 3; n++) v[n] += (((k >> (16 - 8 * n)) & 255u) * left + 127u) / 255u;
            }
            // the hairline: what the box one pixel smaller all around leaves out
            uint32_t line = (255u - inside(i - 1, j - 1, w - 2, h - 2, r > 1 ? r - 1 : 0)) * edge_a / 255u;
            for (int n = 0; n < 3; n++)
                v[n] = (v[n] * (255u - line) + ((edge >> (16 - 8 * n)) & 255u) * line + 127u) / 255u;
            put(t, x + i, y + j, v[0], v[1], v[2], in);
        }
    }
}
