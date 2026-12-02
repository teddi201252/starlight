// Starlight's start: the test page's frames (design/avvio/animazioni-avvio.html,
// startFrame) drawn from the pictures of intro_art.h. Each picture has its
// smaller copies (each half the last), and a piece is sampled from the copy
// just larger than the screen's size, four samples a pixel; blocks of 8x8
// that the picture has all empty or all full are filled whole.
#include "intro_draw.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "intro_art.h"

#define TILE 8

static float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
static float lerp(float a, float b, float t) { return a + (b - a) * t; }
static float ease_out(float t) { float u = 1.0f - t; return 1.0f - u * u * u; }
static float ease_in_out(float t)
{
    if (t < 0.5f)
        return 4.0f * t * t * t;
    float u = -2.0f * t + 2.0f;
    return 1.0f - u * u * u / 2.0f;
}
static float phase(float t, float a, float b) { return clamp01((t - a) / (b - a)); }
static inline uint32_t mix(uint32_t a, uint32_t b, float t);
#define INTRO_DAY_MS 400.0f   // by day: from the loading's night to the day's colours

static int unrle(const uint8_t *src, size_t len, uint8_t *dst, size_t n)
{
    size_t i = 0, o = 0;
    while (i < len) {
        unsigned c = src[i++];
        if (c < 0x80u) {
            size_t run = c + 1u;
            if (i + run > len || o + run > n)
                return -1;
            memcpy(dst + o, src + i, run);
            i += run;
            o += run;
        } else {
            size_t run = c - 0x7Eu;
            if (i >= len || o + run > n)
                return -1;
            memset(dst + o, src[i++], run);
            o += run;
        }
    }
    return o == n ? 0 : -1;
}

static int tiles(intro_level_t *l)
{
    l->tw = (l->w + TILE - 1u) / TILE;
    l->th = (l->h + TILE - 1u) / TILE;
    l->tile = malloc((size_t)l->tw * l->th);
    if (!l->tile)
        return -1;
    for (uint32_t ty = 0; ty < l->th; ty++) {
        for (uint32_t tx = 0; tx < l->tw; tx++) {
            int empty = 1, full = 1;
            for (uint32_t y = ty * TILE; y < (ty + 1u) * TILE && y < l->h; y++) {
                const uint8_t *r = l->px + (size_t)y * l->w;
                for (uint32_t x = tx * TILE; x < (tx + 1u) * TILE && x < l->w; x++) {
                    empty &= r[x] == 0u;
                    full &= r[x] == 255u;
                }
            }
            l->tile[(size_t)ty * l->tw + tx] = empty ? 0u : full ? 1u : 2u;
        }
    }
    return 0;
}

static int pic_load(intro_pic_t *p, const uint16_t size[2], const uint8_t *rle, size_t len)
{
    memset(p, 0, sizeof(*p));
    intro_level_t *l = &p->l[0];
    l->w = size[0];
    l->h = size[1];
    l->px = malloc((size_t)l->w * l->h);
    if (!l->px || unrle(rle, len, l->px, (size_t)l->w * l->h) || tiles(l))
        return -1;
    p->n = 1;
    // each copy half the last: a pixel the mean of the four under it (the
    // ones past the edge empty)
    while (p->n < INTRO_LEVELS && (p->l[p->n - 1u].w > 8u || p->l[p->n - 1u].h > 8u)) {
        const intro_level_t *s = &p->l[p->n - 1u];
        intro_level_t *d = &p->l[p->n];
        d->w = (s->w + 1u) / 2u;
        d->h = (s->h + 1u) / 2u;
        d->px = malloc((size_t)d->w * d->h);
        if (!d->px)
            return -1;
        for (uint32_t y = 0; y < d->h; y++) {
            for (uint32_t x = 0; x < d->w; x++) {
                unsigned sum = 0;
                for (uint32_t j = 0; j < 2u; j++)
                    for (uint32_t i = 0; i < 2u; i++) {
                        uint32_t sx = 2u * x + i, sy = 2u * y + j;
                        if (sx < s->w && sy < s->h)
                            sum += s->px[(size_t)sy * s->w + sx];
                    }
                d->px[(size_t)y * d->w + x] = (uint8_t)((sum + 2u) / 4u);
            }
        }
        if (tiles(d))
            return -1;
        p->n++;
    }
    return 0;
}

static void pic_free(intro_pic_t *p)
{
    for (uint32_t i = 0; i < INTRO_LEVELS; i++) {
        free(p->l[i].px);
        free(p->l[i].tile);
    }
    memset(p, 0, sizeof(*p));
}

int intro_pics_load(intro_pics_t *p)
{
    memset(p, 0, sizeof(*p));
    if (pic_load(&p->sun, intro_sun_size, intro_sun, sizeof intro_sun) ||
        pic_load(&p->peos, intro_peos_size, intro_peos, sizeof intro_peos) ||
        pic_load(&p->star, intro_star_size, intro_star, sizeof intro_star)) {
        intro_pics_free(p);
        return -1;
    }
    p->ok = 1;
    return 0;
}

void intro_pics_free(intro_pics_t *p)
{
    pic_free(&p->sun);
    pic_free(&p->peos);
    pic_free(&p->star);
    p->ok = 0;
}

// ------------------------------------------------------------------ a frame

static intro_box_t box_empty(void) { intro_box_t b = { 0, 0, 0, 0 }; return b; }

static intro_box_t box_clip(intro_box_t b, uint32_t w, uint32_t h)
{
    if (b.x0 < 0) b.x0 = 0;
    if (b.y0 < 0) b.y0 = 0;
    if (b.x1 > (int32_t)w) b.x1 = (int32_t)w;
    if (b.y1 > (int32_t)h) b.y1 = (int32_t)h;
    if (b.x1 <= b.x0 || b.y1 <= b.y0)
        return box_empty();
    return b;
}

static intro_box_t box_of(float x0, float y0, float x1, float y1)
{
    intro_box_t b = { (int32_t)floorf(x0) - 2, (int32_t)floorf(y0) - 2, (int32_t)ceilf(x1) + 2, (int32_t)ceilf(y1) + 2 };
    return b;
}

// A piece of picture p, its point (cx_m, cy_m) at the screen's (ecx, ecy),
// `scale` screen px a picture px, turned clockwise by `turn`.
static void piece(intro_piece_t *e, const intro_pic_t *p, float ecx, float ecy, float cx_m, float cy_m, float scale,
                  float turn, float opacity)
{
    float inv = 1.0f / scale, cs = cosf(turn), sn = sinf(turn);
    e->pic = p;
    e->ecx = ecx;
    e->ecy = ecy;
    e->cx_m = cx_m;
    e->cy_m = cy_m;
    e->a = inv * cs;
    e->b = inv * sn;
    e->c = -inv * sn;
    e->d = inv * cs;
    e->opacity = opacity;
    e->level = 0;
    e->super = inv > 1.0f;
    float m = inv;
    while (m >= 2.0f && e->level + 1u < p->n) {
        m *= 0.5f;
        e->level++;
    }
    if (turn == 0.0f) {
        e->box = box_of(ecx - cx_m * scale, ecy - cy_m * scale, ecx + ((float)p->l[0].w - cx_m) * scale,
                        ecy + ((float)p->l[0].h - cy_m) * scale);
    } else {   // the sun: its circle
        float r = (float)p->l[0].w * 0.5f * scale;
        e->box = box_of(ecx - r, ecy - r, ecx + r, ecy + r);
    }
}

void intro_frame_at(intro_frame_t *f, const intro_pics_t *p, uint32_t width, uint32_t height, int night, float t,
                    float turn, int pieces)
{
    memset(f, 0, sizeof(*f));
    f->width = width;
    f->height = height;
    // the loading's ground is the night's: by day the start goes from it to
    // the day's colours first (the plan's question 2)
    f->bg = 0x0B1020u;
    f->ink = 0xFFFFFFu;
    if (!night && pieces) {   // turned off: from the loading's ground straight to the desktop
        float d = ease_in_out(phase(t, 0.0f, INTRO_DAY_MS));
        f->bg = mix(0x0B1020u, 0xE3E6ECu, d) & 0xFFFFFFu;
        f->ink = mix(0xFFFFFFu, 0x0A0E13u, d) & 0xFFFFFFu;
    }
    float pdesk = ease_in_out(phase(t, INTRO_T_DESK_0, INTRO_T_DESK_1));
    f->layer = 1.0f - pdesk;
    f->sun.box = f->peos.box = f->star.box = box_empty();
    if (!pieces || !p || !p->ok)
        return;
    // the test page is 1600 x 1000: its numbers in this screen's proportion
    float W = (float)width, H = (float)height, k = fminf(W / 1600.0f, H / 1000.0f);
    float cx = W * 0.5f, cy = H * 0.5f, tip = (float)INTRO_LONG_TIP;
    float cap = 84.0f * k, sun_h = cap * (float)INTRO_SUN_PER_CAP, s1 = sun_h / (float)INTRO_SUN_HEIGHT;
    float gap = cap * (float)INTRO_GAP_PER_CAP;
    float to_cap = cap / (float)INTRO_CAP_PX;   // screen px a px of PeOS's and Starlight's pictures
    float ww = (float)INTRO_PEOS_WIDTH * to_cap, star_w = (float)INTRO_STAR_ADVANCE * to_cap;
    float base = cy + sun_h * 0.5f;
    float pstar = ease_in_out(phase(t, INTRO_T_STAR_0, INTRO_T_STAR_1));
    float sun_w = 2.0f * tip * s1;
    float pair_x = cx - (sun_w + gap + ww) * 0.5f + sun_w + gap;
    float row_x = cx - (sun_w + gap + ww + gap + star_w) * 0.5f + sun_w + gap;
    float peos_x = lerp(pair_x, row_x, pstar);
    // the big sun: 90% of the width, rising from the bottom edge until 60% of it is out
    float s0 = W * 0.9f / (2.0f * tip);
    float y_rise = lerp(H + tip * s0, H - (2.0f * (float)INTRO_RISE_OUT - 1.0f) * tip * s0,
                        ease_out(phase(t, INTRO_T_RISE_0, INTRO_T_RISE_1)));
    float pshrink = ease_in_out(phase(t, INTRO_T_SHRINK_0, INTRO_T_SHRINK_1));
    float x_end = peos_x - gap - tip * s1, y_end = base - (float)INTRO_CHORD_Y * s1;
    float s = s0 * powf(s1 / s0, pshrink);   // a zoom: the same ratio every frame
    float sx = lerp(cx, x_end, pshrink), sy = lerp(y_rise, y_end, pshrink);
    float half = (float)INTRO_SUN_PX * 0.5f;
    piece(&f->sun, &p->sun, sx, sy, half, half, s / (float)INTRO_SUN_SCALE, turn, 1.0f);
    f->sun_px = s;
    // the horizon: from under the sun's lowest ray, once the sun is in its place
    float ph = phase(t, INTRO_T_HORIZON_0, INTRO_T_HORIZON_1);
    if (ph > 0.0f) {
        f->horizon = 1;
        f->hill_dy = (1.0f - ease_out(ph)) *
                     (tip + (float)INTRO_HILL_R + (float)INTRO_HILL_GAP - (float)INTRO_HILL_Y);
        f->cut_op = 1.0f;
        f->hill_op = clamp01(ph / 0.4f);
        float foot = sy + ((float)INTRO_CHORD_Y + f->hill_dy) * s + 2.0f;
        if (foot > (float)f->sun.box.y1)
            f->sun.box.y1 = (int32_t)ceilf(foot);
    }
    f->sun.box = box_clip(f->sun.box, width, height);
    float ppeos = ease_out(phase(t, INTRO_T_PEOS_0, INTRO_T_PEOS_1));
    if (ppeos > 0.0f) {
        piece(&f->peos, &p->peos, peos_x, base + (1.0f - ppeos) * 12.0f * k, (float)INTRO_PEOS_X,
              (float)INTRO_PEOS_BASE, to_cap, 0.0f, ppeos);
        f->peos.box = box_clip(f->peos.box, width, height);
    }
    if (pstar > 0.0f) {
        piece(&f->star, &p->star, peos_x + ww + gap - (1.0f - pstar) * 24.0f * k, base, (float)INTRO_STAR_X,
              (float)INTRO_STAR_BASE, to_cap, 0.0f, pstar);
        f->star.box = box_clip(f->star.box, width, height);
    }
}

static intro_box_t box_union(intro_box_t a, intro_box_t b)
{
    if (a.x1 <= a.x0) return b;
    if (b.x1 <= b.x0) return a;
    intro_box_t u = { a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1,
                      a.y1 > b.y1 ? a.y1 : b.y1 };
    return u;
}

intro_box_t intro_frame_box(const intro_frame_t *f)
{
    return box_union(box_union(f->sun.box, f->peos.box), f->star.box);
}

// ------------------------------------------------------------------ drawing

static inline float texel(const intro_level_t *l, int x, int y)
{
    if (x < 0 || y < 0 || (uint32_t)x >= l->w || (uint32_t)y >= l->h)
        return 0.0f;
    return (float)l->px[(size_t)y * l->w + (size_t)x];
}

static float bilinear(const intro_level_t *l, float u, float v)
{
    float fu = floorf(u), fv = floorf(v);
    int x = (int)fu, y = (int)fv;
    float fx = u - fu, fy = v - fv;
    if (x >= 0 && y >= 0 && (uint32_t)x + 1u < l->w && (uint32_t)y + 1u < l->h) {
        const uint8_t *r = l->px + (size_t)y * l->w + (size_t)x;
        float top = r[0] + (r[1] - r[0]) * fx;
        float bottom = r[l->w] + (r[l->w + 1u] - r[l->w]) * fx;
        return top + (bottom - top) * fy;
    }
    float top = texel(l, x, y) + (texel(l, x + 1, y) - texel(l, x, y)) * fx;
    float bottom = texel(l, x, y + 1) + (texel(l, x + 1, y + 1) - texel(l, x, y + 1)) * fx;
    return top + (bottom - top) * fy;
}

// The piece's coverage (0..255) at the pixel's centre.
static float piece_at(const intro_piece_t *e, float px, float py)
{
    const intro_level_t *l = &e->pic->l[e->level];
    float k = 1.0f / (float)(1u << e->level);
    float dx = px - e->ecx, dy = py - e->ecy;
    if (!e->super) {
        float mx = e->cx_m + e->a * dx + e->b * dy, my = e->cy_m + e->c * dx + e->d * dy;
        return bilinear(l, mx * k - 0.5f, my * k - 0.5f);
    }
    float sum = 0.0f;
    for (int j = 0; j < 2; j++) {
        for (int i = 0; i < 2; i++) {
            float ox = dx + (i ? 0.25f : -0.25f), oy = dy + (j ? 0.25f : -0.25f);
            float mx = e->cx_m + e->a * ox + e->b * oy, my = e->cy_m + e->c * ox + e->d * oy;
            sum += bilinear(l, mx * k - 0.5f, my * k - 0.5f);
        }
    }
    return sum * 0.25f;
}

// Over the block [x0, x1) x [y0, y1): 0 or 255 when the piece's picture is
// all empty or all full there, -1 when it must be sampled.
static int piece_block(const intro_piece_t *e, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    if (e->box.x1 <= x0 || e->box.x0 >= x1 || e->box.y1 <= y0 || e->box.y0 >= y1)
        return 0;   // the box has a margin: the picture is empty outside it
    const intro_level_t *l = &e->pic->l[e->level];
    float k = 1.0f / (float)(1u << e->level);
    float lo_x = 1e30f, lo_y = 1e30f, hi_x = -1e30f, hi_y = -1e30f;
    for (int c = 0; c < 4; c++) {
        float dx = (float)((c & 1) ? x1 : x0) - e->ecx, dy = (float)((c & 2) ? y1 : y0) - e->ecy;
        float mx = (e->cx_m + e->a * dx + e->b * dy) * k, my = (e->cy_m + e->c * dx + e->d * dy) * k;
        lo_x = fminf(lo_x, mx);
        hi_x = fmaxf(hi_x, mx);
        lo_y = fminf(lo_y, my);
        hi_y = fmaxf(hi_y, my);
    }
    int tx0 = (int)floorf((lo_x - 2.0f) / TILE), tx1 = (int)floorf((hi_x + 2.0f) / TILE);
    int ty0 = (int)floorf((lo_y - 2.0f) / TILE), ty1 = (int)floorf((hi_y + 2.0f) / TILE);
    int seen = -1;
    for (int ty = ty0; ty <= ty1; ty++) {
        for (int tx = tx0; tx <= tx1; tx++) {
            int v = (tx < 0 || ty < 0 || (uint32_t)tx >= l->tw || (uint32_t)ty >= l->th)
                        ? 0
                        : l->tile[(size_t)ty * l->tw + (size_t)tx];
            if (v == 2 || (seen >= 0 && v != seen))
                return -1;
            seen = v;
        }
    }
    return seen == 1 ? 255 : 0;
}

static inline float cov(float v) { return clamp01(v); }

// The horizon over the sun's coverage `sun` at the pixel (px, py).
static float horizon_at(const intro_frame_t *f, float sun, float px, float py)
{
    float ux = (px - f->sun.ecx) / f->sun_px, uy = (py - f->sun.ecy) / f->sun_px, u = f->sun_px;
    float chord = (float)INTRO_CHORD_Y + f->hill_dy, hy = (float)INTRO_HILL_Y + f->hill_dy;
    float dist = sqrtf(ux * ux + (uy - hy) * (uy - hy));
    float cut = fmaxf(cov((uy - chord) * u + 0.5f), cov(((float)INTRO_HILL_R + (float)INTRO_HILL_GAP - dist) * u + 0.5f));
    float hill = fminf(cov(((float)INTRO_HILL_R - dist) * u + 0.5f), cov((chord - uy) * u + 0.5f)) * f->hill_op;
    float v = sun * (1.0f - cut * f->cut_op);
    return v + (255.0f - v) * hill;
}

static inline uint32_t mix(uint32_t a, uint32_t b, float t)   // a to b, t in 0..1
{
    uint32_t w = (uint32_t)(t * 256.0f + 0.5f), iw = 256u - w;
    uint32_t rb = (((a & 0xFF00FFu) * iw + (b & 0xFF00FFu) * w + 0x800080u) >> 8) & 0xFF00FFu;
    uint32_t g = (((a & 0x00FF00u) * iw + (b & 0x00FF00u) * w + 0x008000u) >> 8) & 0x00FF00u;
    return 0xFF000000u | rb | g;
}

static inline void put(const intro_frame_t *f, uint32_t *dst, float v)
{
    uint32_t c = v <= 0.0f ? (f->bg | 0xFF000000u) : v >= 255.0f ? (f->ink | 0xFF000000u) : mix(f->bg, f->ink, v / 255.0f);
    *dst = f->layer >= 1.0f ? c : mix(*dst, c, f->layer);
}

void intro_draw_rect(const intro_frame_t *f, uint32_t *frame, size_t stride, uint32_t x, uint32_t y, uint32_t w,
                     uint32_t h)
{
    if (f->layer <= 0.0f)
        return;
    const intro_piece_t *ps[3] = { &f->sun, &f->peos, &f->star };
    for (uint32_t by = y & ~(uint32_t)(TILE - 1u); by < y + h; by += TILE) {
        int32_t y0 = (int32_t)(by < y ? y : by), y1 = (int32_t)(by + TILE < y + h ? by + TILE : y + h);
        for (uint32_t bx = x & ~(uint32_t)(TILE - 1u); bx < x + w; bx += TILE) {
            int32_t x0 = (int32_t)(bx < x ? x : bx), x1 = (int32_t)(bx + TILE < x + w ? bx + TILE : x + w);
            int u[3], plain = 1;
            float v = 0.0f;
            for (int i = 0; i < 3; i++) {
                const intro_piece_t *e = ps[i];
                u[i] = (e->box.x1 > e->box.x0) ? piece_block(e, x0, y0, x1, y1) : 0;
                if (i == 0 && f->horizon && u[0] >= 0 && !(e->box.x1 <= x0 || e->box.x0 >= x1 ||
                                                           e->box.y1 <= y0 || e->box.y0 >= y1))
                    u[0] = -1;   // the horizon: worked out per pixel
                if (u[i] < 0)
                    plain = 0;
                else if (u[i] > 0)
                    v = v + (255.0f - v) * (float)u[i] * e->opacity / 255.0f;
            }
            if (plain && f->layer >= 1.0f) {   // one colour for the whole block
                uint32_t c = v <= 0.0f ? (f->bg | 0xFF000000u) : v >= 255.0f ? (f->ink | 0xFF000000u)
                                                                          : mix(f->bg, f->ink, v / 255.0f);
                for (int32_t yy = y0; yy < y1; yy++) {
                    uint32_t *row = (uint32_t *)(void *)((uint8_t *)frame + (size_t)yy * stride);
                    for (int32_t xx = x0; xx < x1; xx++)
                        row[xx] = c;
                }
                continue;
            }
            for (int32_t yy = y0; yy < y1; yy++) {
                uint32_t *row = (uint32_t *)(void *)((uint8_t *)frame + (size_t)yy * stride);
                for (int32_t xx = x0; xx < x1; xx++) {
                    if (plain) {
                        put(f, row + xx, v);
                        continue;
                    }
                    float px = (float)xx + 0.5f, py = (float)yy + 0.5f, c = 0.0f;
                    for (int i = 0; i < 3; i++) {
                        const intro_piece_t *e = ps[i];
                        float s = u[i] >= 0 ? (float)u[i] : 0.0f;
                        int inside = xx >= e->box.x0 && xx < e->box.x1 && yy >= e->box.y0 && yy < e->box.y1;
                        if (u[i] < 0 && inside)
                            s = piece_at(e, px, py);
                        if (i == 0 && f->horizon && inside)
                            s = horizon_at(f, s, px, py);
                        c = c + (255.0f - c) * s * e->opacity / 255.0f;
                    }
                    put(f, row + xx, c);
                }
            }
        }
    }
}
