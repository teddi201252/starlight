// Baking the skin's surfaces: see skin_bake.h. Moved here from tools/slskin
// (docs/skin-colors-plan.md, phase 1); the drawing is the tool's as it was.
#include "render/skin_bake.h"

#include "peos/png.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// nanosvg's declarations only: its code is compiled where the program has it
// (tools/slskin, Starlight's render/svg_icon.c, the host test's own).
#include "nanosvg/nanosvg.h"
#include "nanosvg/nanosvgrast.h"
#include "nanosvg/svg_dashes.h"
#include "stb/ttf_check.h"

#define SKB_PI 3.14159265358979f

// Shadow tails below this alpha (of 255) cannot be seen on any background
// (at most 2 levels a channel), but cost a blend for every pixel of them at
// every frame: they are cleared, and the sprite cropped to what is left.
#define SHADOW_ALPHA_MIN 3u

static int metric_chars(const char *t, int word);

static float absf(float v) { return v < 0 ? -v : v; }
static int roundi(float v) { return v < 0 ? -(int)(-v + 0.5f) : (int)(v + 0.5f); }

void skb_fail(skb_t *s, const char *what, const char *detail) {
    if (!s->error[0]) snprintf(s->error, sizeof(s->error), "%s%s%s", what, detail ? ": " : "", detail ? detail : "");
}

#define fail skb_fail

void skb_init(skb_t *s) {
    memset(s, 0, sizeof(*s));
    s->ground = (skb_rgb_t){ 1.0f, 1.0f, 1.0f };
}

void skb_free(skb_t *s) {
    for (int i = 0; i < s->entry_count; i++) free(s->entries[i].data);
    free(s->entries);
    s->entries = NULL;
    s->entry_count = s->entry_cap = 0;
    for (int i = 0; i < s->icon_count; i++) nsvgDelete(s->icons[i].svg);
    for (int i = 0; i < s->file_icon_count; i++) nsvgDelete(s->file_icons[i].svg);
    s->icon_count = s->file_icon_count = 0;
    for (int i = 0; i < s->image_count; i++) free(s->images[i].rgba);
    s->image_count = 0;
    for (int i = 0; i < SKB_FACE_FILES; i++) free(s->face_files[i].data);
    memset(s->face_files, 0, sizeof(s->face_files));
    s->face_count = 0;
    if (s->rast) nsvgDeleteRasterizer(s->rast);
    s->rast = NULL;
}

// ---------------------------------------------------------------- colours

static int hex_rgb(const char *t, skb_rgb_t *out) {
    unsigned v = 0;
    for (int i = 0; i < 6; i++) {
        char c = t[i];
        unsigned d = c >= '0' && c <= '9' ? (unsigned)(c - '0') : c >= 'a' && c <= 'f' ? (unsigned)(c - 'a' + 10)
                   : c >= 'A' && c <= 'F' ? (unsigned)(c - 'A' + 10) : 16u;
        if (d > 15u) return -1;
        v = v * 16u + d;
    }
    *out = (skb_rgb_t){ ((v >> 16) & 0xFF) / 255.0f, ((v >> 8) & 0xFF) / 255.0f, (v & 0xFF) / 255.0f };
    return 0;
}

static skb_var_t *find_var(skb_t *s, const char *name, size_t len) {
    for (int i = 0; i < s->var_count; i++) {
        if (strlen(s->vars[i].name) == len && !strncmp(s->vars[i].name, name, len)) return &s->vars[i];
    }
    return NULL;
}

int skb_var_set(skb_t *s, const char *name, skb_rgb_t rgb, float alpha, int override) {
    skb_var_t *v = find_var(s, name, strlen(name));
    if (v) {
        if (override || !v->overridden) {
            v->rgb = rgb;
            v->alpha = alpha;
            v->overridden |= override;
        }
        return 0;
    }
    if (s->var_count >= SKB_MAX_VARS || strlen(name) >= SKB_NAME) {
        fail(s, "too many colours, or a name too long", name);
        return -1;
    }
    v = &s->vars[s->var_count++];
    memset(v, 0, sizeof(*v));
    memcpy(v->name, name, strlen(name));
    v->rgb = rgb;
    v->alpha = alpha;
    v->overridden = override;
    return 0;
}

int skb_color(skb_t *s, const char *t, skb_rgb_t *out, float *alpha) {
    if (alpha) *alpha = 1.0f;
    if (t[0] != '$') {
        if (strlen(t) < 6 || hex_rgb(t, out) != 0) {
            fail(s, "bad colour", t);
            return -1;
        }
        return 0;
    }
    const char *name = t + 1, *tilde = strchr(name, '~');
    size_t len = tilde ? (size_t)(tilde - name) : strlen(name);
    skb_var_t *v = find_var(s, name, len);
    if (!v) {
        fail(s, "unknown colour", t);
        return -1;
    }
    *out = v->rgb;
    if (alpha) *alpha = v->alpha;
    if (!tilde) return 0;
    float k = (float)atof(tilde + 1);
    int night = len > 2 && !strncmp(name + len - 2, "-n", 2);
    skb_var_t *g = find_var(s, night ? "ground-n" : "ground", night ? 8u : 6u);
    if (!g) {
        fail(s, "no ground to move from", t);
        return -1;
    }
    float c[3] = { v->rgb.r, v->rgb.g, v->rgb.b }, b[3] = { g->rgb.r, g->rgb.g, g->rgb.b };
    for (int i = 0; i < 3; i++) {
        // in 8-bit steps, as the recipe's hex colours were
        float x = b[i] * 255.0f + k * (c[i] - b[i]) * 255.0f;
        x = x < 0 ? 0 : x > 255 ? 255 : x;
        c[i] = (float)roundi(x) / 255.0f;
    }
    *out = (skb_rgb_t){ c[0], c[1], c[2] };
    return 0;
}

// The largest things a recipe may ask for. A theme comes from outside: a blur
// of 3000 or a tile of 9000 kept the skin's thread for minutes and took the
// memory (tests/fuzz/skin.c). The skins there are stay far below.
#define SKB_BLUR_MAX 200.0f
#define SKB_SIDE_MAX 1024

static int side_ok(int v) { return v >= 0 && v <= SKB_SIDE_MAX; }

// DX,DY,BLUR,COLOUR[,ALPHA%[,SPREAD]]
static int parse_shadow(skb_t *s, const char *t, skb_shadow_t *sh) {
    memset(sh, 0, sizeof(*sh));
    char buf[96];
    snprintf(buf, sizeof(buf), "%s", t);
    char *f[6];
    int n = 0;
    for (char *p = buf; n < 6;) {
        f[n++] = p;
        char *c = strchr(p, ',');
        if (!c) break;
        *c = '\0';
        p = c + 1;
    }
    if (n < 4) {
        fail(s, "bad shadow", t);
        return -1;
    }
    sh->dx = (float)atof(f[0]);
    sh->dy = (float)atof(f[1]);
    sh->blur = (float)atof(f[2]);
    float var_alpha = 1.0f;
    if (skb_color(s, f[3], &sh->color, &var_alpha) != 0) return -1;
    sh->alpha = (n > 4 ? (float)atof(f[4]) / 100.0f : 1.0f) * var_alpha;
    sh->spread = n > 5 ? (float)atof(f[5]) : 0.0f;
    // (written so that a NaN fails it)
    if (!(fabsf(sh->dx) <= SKB_BLUR_MAX && fabsf(sh->dy) <= SKB_BLUR_MAX && sh->blur >= 0.0f &&
          sh->blur <= SKB_BLUR_MAX && fabsf(sh->spread) <= SKB_BLUR_MAX)) {
        fail(s, "too large a shadow", t);
        return -1;
    }
    return 0;
}

const skb_style_t *skb_find_style(const skb_t *s, const char *name) {
    for (int i = 0; i < s->style_count; i++) {
        if (strcmp(s->styles[i].name, name) == 0) return &s->styles[i];
    }
    return NULL;
}

// ---------------------------------------------------------------- canvas

skb_canvas_t skb_canvas_new(int w, int h) {
    skb_canvas_t c = { w, h, calloc((size_t)w * h * 4, sizeof(float)) };
    return c;
}

void skb_canvas_fill(skb_canvas_t *c, skb_rgb_t col) {
    for (int i = 0; i < c->w * c->h; i++) {
        c->px[i * 4 + 0] = col.r;
        c->px[i * 4 + 1] = col.g;
        c->px[i * 4 + 2] = col.b;
        c->px[i * 4 + 3] = 1.0f;
    }
}

// Paint colour (r,g,b) with per-pixel coverage `cov` scaled by `alpha`, over.
void skb_canvas_paint(skb_canvas_t *c, const float *cov, skb_rgb_t col, float alpha) {
    for (int i = 0; i < c->w * c->h; i++) {
        float a = cov[i] * alpha;
        if (a <= 0.0f) continue;
        float *p = &c->px[i * 4];
        p[0] = col.r * a + p[0] * (1.0f - a);
        p[1] = col.g * a + p[1] * (1.0f - a);
        p[2] = col.b * a + p[2] * (1.0f - a);
        p[3] = a + p[3] * (1.0f - a);
    }
}

// Signed distance from a pixel centre to a rounded rectangle.
static float rrect_sd(float px, float py, float x, float y, float w, float h, float r) {
    float cx = x + w * 0.5f, cy = y + h * 0.5f;
    float qx = absf(px - cx) - (w * 0.5f - r);
    float qy = absf(py - cy) - (h * 0.5f - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float inside = qx > qy ? qx : qy;
    if (inside > 0) inside = 0;
    return sqrtf(ox * ox + oy * oy) + inside - r;
}

static void rrect_coverage(float *out, int w, int h, float x, float y, float rw, float rh, float r) {
    if (r > rw * 0.5f) r = rw * 0.5f;
    if (r > rh * 0.5f) r = rh * 0.5f;
    if (r < 0) r = 0;
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            float sd = rrect_sd(i + 0.5f, j + 0.5f, x, y, rw, rh, r);
            float c = 0.5f - sd;
            out[j * w + i] = c < 0 ? 0 : (c > 1 ? 1 : c);
        }
    }
}

// Separable Gaussian, edges clamped (the mask continues as it is at the border).
void skb_blur(float *m, int w, int h, float sigma) {
    if (sigma <= 0.01f) return;
    int rad = (int)ceilf(sigma * 3.0f);
    int n = rad * 2 + 1;
    float *k = calloc((size_t)n, sizeof(float));
    float *tmp = calloc((size_t)w * h, sizeof(float));
    if (!k || !tmp) {
        free(k);
        free(tmp);
        return;
    }
    float sum = 0;
    for (int i = 0; i < n; i++) {
        float x = (float)(i - rad);
        k[i] = expf(-(x * x) / (2 * sigma * sigma));
        sum += k[i];
    }
    for (int i = 0; i < n; i++) k[i] /= sum;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float acc = 0;
            for (int t = -rad; t <= rad; t++) {
                int xx = x + t;
                xx = xx < 0 ? 0 : (xx >= w ? w - 1 : xx);
                acc += m[y * w + xx] * k[t + rad];
            }
            tmp[y * w + x] = acc;
        }
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float acc = 0;
            for (int t = -rad; t <= rad; t++) {
                int yy = y + t;
                yy = yy < 0 ? 0 : (yy >= h ? h - 1 : yy);
                acc += tmp[yy * w + x] * k[t + rad];
            }
            m[y * w + x] = acc;
        }
    }
    free(tmp);
    free(k);
}

static float shadow_reach(const skb_shadow_t *s) {
    return ceilf(s->blur * 0.5f * 3.0f) + s->spread;
}

// Draw a STYLE rounded rectangle at (x,y,w,h) radius r onto the canvas.
void skb_draw_surface(skb_canvas_t *c, const skb_style_t *st, float x, float y, float w, float h, float r) {
    size_t n = (size_t)c->w * c->h;
    float *m = calloc(n, sizeof(float));
    float *shape = calloc(n, sizeof(float));
    if (!m || !shape) {
        free(m);
        free(shape);
        return;
    }
    rrect_coverage(shape, c->w, c->h, x, y, w, h, r);

    // Outer shadows, bottom one first.
    for (int i = st->outer_count - 1; i >= 0; i--) {
        const skb_shadow_t *s = &st->outer[i];
        if (s->alpha <= 0.0f) continue;   // a transparent one (the theme's)
        rrect_coverage(m, c->w, c->h, x + s->dx - s->spread, y + s->dy - s->spread,
                       w + 2 * s->spread, h + 2 * s->spread, r + s->spread);
        skb_blur(m, c->w, c->h, s->blur * 0.5f);
        skb_canvas_paint(c, m, s->color, s->alpha);
    }

    // Background.
    if (!st->gradient) {
        skb_canvas_paint(c, shape, st->fill, st->fill_alpha);
    } else {
        float rad = st->grad_deg * SKB_PI / 180.0f;
        float dx = sinf(rad), dy = -cosf(rad);
        float len = absf(w * dx) + absf(h * dy);
        float cx = x + w * 0.5f, cy = y + h * 0.5f;
        for (int j = 0; j < c->h; j++) {
            for (int i = 0; i < c->w; i++) {
                float a = shape[j * c->w + i];
                if (a <= 0) continue;
                float t = ((i + 0.5f - cx) * dx + (j + 0.5f - cy) * dy) / len + 0.5f;
                t = t / st->grad_stop;
                t = t < 0 ? 0 : (t > 1 ? 1 : t);
                skb_rgb_t col = { st->fill.r + (st->grad_to.r - st->fill.r) * t,
                                  st->fill.g + (st->grad_to.g - st->fill.g) * t,
                                  st->fill.b + (st->grad_to.b - st->fill.b) * t };
                float *p = &c->px[(j * c->w + i) * 4];
                p[0] = col.r * a + p[0] * (1 - a);
                p[1] = col.g * a + p[1] * (1 - a);
                p[2] = col.b * a + p[2] * (1 - a);
                p[3] = a + p[3] * (1 - a);
            }
        }
    }

    // Inset shadows, bottom one first: cast by the outside of the (shrunk,
    // offset) shape, clipped to the shape.
    for (int i = st->inner_count - 1; i >= 0; i--) {
        const skb_shadow_t *s = &st->inner[i];
        if (s->alpha <= 0.0f) continue;
        rrect_coverage(m, c->w, c->h, x + s->dx + s->spread, y + s->dy + s->spread,
                       w - 2 * s->spread, h - 2 * s->spread, r - s->spread);
        for (size_t k = 0; k < n; k++) m[k] = 1.0f - m[k];
        skb_blur(m, c->w, c->h, s->blur * 0.5f);
        for (size_t k = 0; k < n; k++) m[k] *= shape[k];
        skb_canvas_paint(c, m, s->color, s->alpha);
    }

    // The outline: the shape less the shape one pixel smaller.
    if (st->stroke_alpha > 0.0f && w > 2 && h > 2) {
        rrect_coverage(m, c->w, c->h, x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 0);
        for (size_t k = 0; k < n; k++) m[k] = shape[k] > m[k] ? shape[k] - m[k] : 0.0f;
        skb_canvas_paint(c, m, st->stroke, st->stroke_alpha);
    }
    free(m);
    free(shape);
}

// Margins the shadows need around the shape on each side. A transparent
// shadow still keeps its margin: every theme's sprite has the same size,
// so the windows and the dock are laid out the same way.
void skb_style_pads(const skb_style_t *st, int pad[4]) {
    float l = 0, t = 0, r = 0, b = 0;
    for (int i = 0; i < st->outer_count; i++) {
        const skb_shadow_t *s = &st->outer[i];
        float reach = shadow_reach(s);
        if (reach - s->dx > l) l = reach - s->dx;
        if (reach - s->dy > t) t = reach - s->dy;
        if (reach + s->dx > r) r = reach + s->dx;
        if (reach + s->dy > b) b = reach + s->dy;
    }
    pad[0] = (int)ceilf(l);
    pad[1] = (int)ceilf(t);
    pad[2] = (int)ceilf(r);
    pad[3] = (int)ceilf(b);
}

// How far a corner disturbs the edge next to it: beyond this the edge
// profile is the same everywhere, so one pixel of it can be stretched.
static int style_settle(const skb_style_t *st) {
    float k = 1;
    for (int i = 0; i < st->outer_count; i++) {
        const skb_shadow_t *s = &st->outer[i];
        float v = shadow_reach(s) + fmaxf(absf(s->dx), absf(s->dy));
        if (v > k) k = v;
    }
    for (int i = 0; i < st->inner_count; i++) {
        const skb_shadow_t *s = &st->inner[i];
        float v = shadow_reach(s) + fmaxf(absf(s->dx), absf(s->dy)) + s->spread;
        if (v > k) k = v;
    }
    return (int)ceilf(k);
}

static uint8_t to8(float v) {
    v = v * 255.0f + 0.5f;
    return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

// Canvas to BGRA32 (premultiplied, or opaque when the canvas is).
uint8_t *skb_canvas_bgra(const skb_canvas_t *c) {
    uint8_t *out = calloc((size_t)c->w * c->h, 4);
    if (!out) return NULL;
    for (int i = 0; i < c->w * c->h; i++) {
        const float *p = &c->px[i * 4];
        out[i * 4 + 0] = to8(p[2]);
        out[i * 4 + 1] = to8(p[1]);
        out[i * 4 + 2] = to8(p[0]);
        out[i * 4 + 3] = to8(p[3]);
    }
    return out;
}

// ---------------------------------------------------------------- entries

void skb_clear_faint(uint8_t *bgra, size_t pixels) {
    for (size_t i = 0; i < pixels; i++) {
        if (bgra[i * 4 + 3] < SHADOW_ALPHA_MIN) memset(&bgra[i * 4], 0, 4);
    }
}

// Clear a premultiplied sprite's faint tails and crop it to what is left,
// keeping its pads and nine-slice insets in step.
void skb_trim_faint(skb_entry_t *en) {
    slsk_entry_t *e = &en->e;
    int w = e->width, h = e->height;
    skb_clear_faint(en->data, (size_t)w * h);
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (!en->data[((size_t)y * w + x) * 4 + 3]) continue;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    }
    if (x1 < 0) return;
    // Never into the shape itself (or a nine-slice inset).
    if (x0 > e->pad_l) x0 = e->pad_l;
    if (y0 > e->pad_t) y0 = e->pad_t;
    if (x1 < w - 1 - e->pad_r) x1 = w - 1 - e->pad_r;
    if (y1 < h - 1 - e->pad_b) y1 = h - 1 - e->pad_b;
    int nw = x1 - x0 + 1, nh = y1 - y0 + 1;
    if (nw == w && nh == h) return;
    uint8_t *out = calloc((size_t)nw * nh, 4);
    if (!out) return;
    for (int y = 0; y < nh; y++) memcpy(out + (size_t)y * nw * 4, en->data + ((size_t)(y + y0) * w + x0) * 4, (size_t)nw * 4);
    free(en->data);
    en->data = out;
    e->pad_l = (uint16_t)(e->pad_l - x0);
    e->pad_t = (uint16_t)(e->pad_t - y0);
    e->pad_r = (uint16_t)(e->pad_r - (w - 1 - x1));
    e->pad_b = (uint16_t)(e->pad_b - (h - 1 - y1));
    if (e->slice_l || e->slice_r) {
        e->slice_l = (uint16_t)(e->slice_l - x0);
        e->slice_r = (uint16_t)(e->slice_r - (w - 1 - x1));
    }
    if (e->slice_t || e->slice_b) {
        e->slice_t = (uint16_t)(e->slice_t - y0);
        e->slice_b = (uint16_t)(e->slice_b - (h - 1 - y1));
    }
    e->width = (uint16_t)nw;
    e->height = (uint16_t)nh;
    e->size = (uint32_t)nw * nh * 4u;
}

skb_entry_t *skb_add_entry(skb_t *s, const char *name, uint16_t kind) {
    if (strlen(name) >= SLSK_NAME_MAX) {
        fail(s, "name too long", name);
        return NULL;
    }
    for (int i = 0; i < s->entry_count; i++) {
        if (strcmp(s->entries[i].e.name, name) == 0) {
            if (!s->replace) {
                fail(s, "duplicate entry", name);
                return NULL;
            }
            // a theme's skin over the system's: the later one, in its place
            skb_entry_t *en = &s->entries[i];
            free(en->data);
            memset(en, 0, sizeof(*en));
            memcpy(en->e.name, name, strlen(name));
            en->e.kind = kind;
            en->e.flags = s->entry_flags;
            return en;
        }
    }
    if (s->entry_count == s->entry_cap) {
        int cap = s->entry_cap ? s->entry_cap * 2 : 64;
        skb_entry_t *grown = realloc(s->entries, (size_t)cap * sizeof(*grown));
        if (!grown) {
            fail(s, "out of memory", NULL);
            return NULL;
        }
        s->entries = grown;
        s->entry_cap = cap;
    }
    skb_entry_t *en = &s->entries[s->entry_count++];
    memset(en, 0, sizeof(*en));
    memcpy(en->e.name, name, strlen(name));
    en->e.kind = kind;
    en->e.flags = s->entry_flags;
    return en;
}

// A nine-slice surface. height 0 = stretches both ways.
int skb_surface(skb_t *s, const char *name, const skb_style_t *st, int radius, int height, int alpha) {
    if (!side_ok(radius) || !side_ok(height)) {
        fail(s, "too large a surface", name);
        return -1;
    }
    int pad[4];
    skb_style_pads(st, pad);
    int settle = style_settle(st);
    int shape_w = 2 * (radius + settle) + 1;
    int shape_h = height ? height : shape_w;
    int w = pad[0] + shape_w + pad[2];
    int h = pad[1] + shape_h + pad[3];

    // Opaque on the ground, or (alpha) premultiplied on nothing as NAME-a.
    for (int pass = alpha ? 1 : 0; pass < (alpha ? 2 : 1); pass++) {
        skb_canvas_t c = skb_canvas_new(w, h);
        if (!c.px) {
            fail(s, "out of memory", name);
            return -1;
        }
        if (pass == 0) skb_canvas_fill(&c, s->ground);
        skb_draw_surface(&c, st, (float)pad[0], (float)pad[1], (float)shape_w, (float)shape_h, (float)radius);

        char full[SLSK_NAME_MAX + 4];
        snprintf(full, sizeof(full), pass == 0 ? "%s" : "%s-a", name);
        skb_entry_t *en = skb_add_entry(s, full, pass == 0 ? SLSK_KIND_OPAQUE : SLSK_KIND_PREMUL);
        if (!en) {
            free(c.px);
            return -1;
        }
        en->e.width = (uint16_t)w;
        en->e.height = (uint16_t)h;
        en->e.slice_l = (uint16_t)(pad[0] + radius + settle);
        en->e.slice_r = (uint16_t)(w - en->e.slice_l - 1);
        if (!height) {
            en->e.slice_t = (uint16_t)(pad[1] + radius + settle);
            en->e.slice_b = (uint16_t)(h - en->e.slice_t - 1);
        }
        en->e.pad_l = (uint16_t)pad[0];
        en->e.pad_t = (uint16_t)pad[1];
        en->e.pad_r = (uint16_t)pad[2];
        en->e.pad_b = (uint16_t)pad[3];
        en->data = skb_canvas_bgra(&c);
        en->e.size = (uint32_t)w * h * 4u;
        en->style = st;
        en->radius = radius;
        en->height = height;
        free(c.px);
        if (!en->data) {
            fail(s, "out of memory", name);
            return -1;
        }
        if (pass == 1) skb_trim_faint(en);
    }
    return 0;
}

// A tile, shadows included: on the ground, or (alpha) premultiplied on
// nothing, for tiles whose shadow reaches past the pearl they sit on. The
// icon, if any, is drawn by the caller's function over it.
int skb_tile(skb_t *s, const char *name, const skb_style_t *st, int size, int radius, int alpha,
             void (*icon)(skb_canvas_t *c, float x, float y, void *user), void *user) {
    if (!side_ok(size) || !side_ok(radius)) {
        fail(s, "too large a tile", name);
        return -1;
    }
    int pad[4];
    skb_style_pads(st, pad);
    int w = pad[0] + size + pad[2];
    int h = pad[1] + size + pad[3];
    skb_canvas_t c = skb_canvas_new(w, h);
    if (!c.px) {
        fail(s, "out of memory", name);
        return -1;
    }
    if (!alpha) skb_canvas_fill(&c, s->ground);
    skb_draw_surface(&c, st, (float)pad[0], (float)pad[1], (float)size, (float)size, (float)radius);
    if (icon) icon(&c, (float)pad[0], (float)pad[1], user);

    skb_entry_t *en = skb_add_entry(s, name, alpha ? SLSK_KIND_PREMUL : SLSK_KIND_OPAQUE);
    if (!en) {
        free(c.px);
        return -1;
    }
    en->e.width = (uint16_t)w;
    en->e.height = (uint16_t)h;
    en->e.pad_l = (uint16_t)pad[0];
    en->e.pad_t = (uint16_t)pad[1];
    en->e.pad_r = (uint16_t)pad[2];
    en->e.pad_b = (uint16_t)pad[3];
    en->data = skb_canvas_bgra(&c);
    en->e.size = (uint32_t)w * h * 4u;
    free(c.px);
    if (!en->data) {
        fail(s, "out of memory", name);
        return -1;
    }
    if (alpha) skb_trim_faint(en);
    return 0;
}

// A shape from a coverage mask: what a CSS drop-shadow does with an SVG's
// alpha (the app manager's fin), the fill and the outline from the style.
int skb_shape(skb_t *s, const char *name, const skb_style_t *st, const uint8_t *cov, int sw, int sh, int open) {
    int pad[4];
    skb_style_pads(st, pad);
    int w = pad[0] + sw + pad[2], h = pad[1] + sh + pad[3];
    size_t n = (size_t)w * h;
    float *shape = calloc(n, sizeof(float));
    float *m = calloc(n, sizeof(float));
    skb_canvas_t c = skb_canvas_new(w, h);
    if (!shape || !m || !c.px) {
        free(shape);
        free(m);
        free(c.px);
        fail(s, "out of memory", name);
        return -1;
    }
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) shape[(size_t)(y + pad[1]) * w + x + pad[0]] = cov[(size_t)y * sw + x] / 255.0f;
    }
    for (int i = st->outer_count - 1; i >= 0; i--) {
        const skb_shadow_t *sd = &st->outer[i];
        if (sd->alpha <= 0.0f) continue;   // a transparent one (the theme's)
        int dx = roundi(sd->dx), dy = roundi(sd->dy);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int sx = x - dx, sy = y - dy;
                m[(size_t)y * w + x] = (sx >= 0 && sy >= 0 && sx < w && sy < h) ? shape[(size_t)sy * w + sx] : 0.0f;
            }
        }
        skb_blur(m, w, h, sd->blur * 0.5f);
        skb_canvas_paint(&c, m, sd->color, sd->alpha);
    }
    skb_canvas_paint(&c, shape, st->fill, 1.0f);
    if (st->stroke_alpha > 0.0f) {   // the outline: the shape less the shape a pixel thinner
        // On an open side (SKB_OPEN_*) the shape goes on in what it is drawn
        // against (the fin in the dock): no outline along it.
        int x0 = pad[0], y0 = pad[1], x1 = pad[0] + sw - 1, y1 = pad[1] + sh - 1;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                float v = shape[(size_t)y * w + x], in = v;
                if (v <= 0.0f) {
                    m[(size_t)y * w + x] = 0.0f;
                    continue;
                }
                float l = (x == x0 && (open & SKB_OPEN_LEFT)) ? v : x > 0 ? shape[(size_t)y * w + x - 1] : 0.0f;
                float r = (x == x1 && (open & SKB_OPEN_RIGHT)) ? v : x < w - 1 ? shape[(size_t)y * w + x + 1] : 0.0f;
                float t = (y == y0 && (open & SKB_OPEN_TOP)) ? v : y > 0 ? shape[(size_t)(y - 1) * w + x] : 0.0f;
                float b = (y == y1 && (open & SKB_OPEN_BOTTOM)) ? v : y < h - 1 ? shape[(size_t)(y + 1) * w + x] : 0.0f;
                if (l < in) in = l;
                if (r < in) in = r;
                if (t < in) in = t;
                if (b < in) in = b;
                m[(size_t)y * w + x] = v - in;
            }
        }
        skb_canvas_paint(&c, m, st->stroke, st->stroke_alpha);
    }
    free(m);
    free(shape);
    skb_entry_t *en = skb_add_entry(s, name, SLSK_KIND_PREMUL);
    if (!en) {
        free(c.px);
        return -1;
    }
    en->e.width = (uint16_t)w;
    en->e.height = (uint16_t)h;
    en->e.pad_l = (uint16_t)pad[0];
    en->e.pad_t = (uint16_t)pad[1];
    en->e.pad_r = (uint16_t)pad[2];
    en->e.pad_b = (uint16_t)pad[3];
    en->data = skb_canvas_bgra(&c);
    en->e.size = (uint32_t)w * h * 4u;
    free(c.px);
    if (!en->data) {
        fail(s, "out of memory", name);
        return -1;
    }
    return 0;
}

// ------------------------------------------------- SVG icons, masks, cursors
// Moved here from tools/slskin (phase 8): Starlight bakes a theme's skin
// with the code the tool bakes the system's with.

static int svg_ready(skb_t *s) {
    if (!s->rast) s->rast = nsvgCreateRasterizer();
    if (!s->rast) fail(s, "out of memory", NULL);
    return s->rast != NULL;
}

// An SVG the recipe names, parsed ("px", 96 dpi, as nsvgParseFromFile).
static NSVGimage *svg_load(skb_t *s, const char *rel) {
    size_t len = 0;
    uint8_t *text = s->read(s->read_user, rel, &len);
    if (!text) {
        fail(s, "cannot read", rel);
        return NULL;
    }
    NSVGimage *img = nsvgParse((char *)text, "px", 96.0f);   // parses in place
    free(text);
    if (!img || !(img->width > 0.0f) || !(img->height > 0.0f)) {   // its units: the pixels come from the line
        if (img) nsvgDelete(img);
        fail(s, "cannot parse", rel);
        return NULL;
    }
    svg_tame_dashes(img);
    return img;   // no shapes is fine: a blank tile
}

// Draw an SVG icon (non-premultiplied RGBA from nanosvg) over the canvas.
static int svg_draw_icon(skb_t *s, skb_canvas_t *c, NSVGimage *svg, float x, float y, float size) {
    unsigned char *img = calloc((size_t)c->w * c->h * 4, 1);
    if (!img || !svg_ready(s)) {
        free(img);
        fail(s, "out of memory", NULL);
        return -1;
    }
    float scale = size / svg->width;
    nsvgRasterize(s->rast, svg, x, y, scale, img, c->w, c->h, c->w * 4);
    for (int i = 0; i < c->w * c->h; i++) {
        float a = img[i * 4 + 3] / 255.0f;
        if (a <= 0) continue;
        float *p = &c->px[i * 4];
        p[0] = img[i * 4 + 0] / 255.0f * a + p[0] * (1 - a);
        p[1] = img[i * 4 + 1] / 255.0f * a + p[1] * (1 - a);
        p[2] = img[i * 4 + 2] / 255.0f * a + p[2] * (1 - a);
        p[3] = a + p[3] * (1 - a);
    }
    free(img);
    return 0;
}

// "SET-ICON" into an entry name; a name that does not fit is an error
// instead of being cut (and colliding with another).
static int entry_name(skb_t *s, char out[SLSK_NAME_MAX], const char *set, const char *icon) {
    int n = snprintf(out, SLSK_NAME_MAX, "%s-%s", set, icon);
    if (n < 0 || (unsigned)n >= SLSK_NAME_MAX) {
        fail(s, "name too long", icon);
        return -1;
    }
    return 0;
}

typedef struct {
    skb_t *s;
    NSVGimage *svg;
    float off, size;
    int rc;
} tile_icon_t;

static void tile_icon(skb_canvas_t *c, float x, float y, void *user) {
    tile_icon_t *t = user;
    if (t->svg && t->svg->shapes && svg_draw_icon(t->s, c, t->svg, x + t->off, y + t->off, t->size) != 0) t->rc = -1;
}

// An icon composed on its tile, shadows included, on the ground.
// alpha: premultiplied on nothing, for tiles whose shadow reaches past the
// pearl they sit on (the dock is narrower than its tiles' shadows).
static int bake_tile(skb_t *s, const char *name, const skb_style_t *st, int size, int radius, float icon_size,
                     NSVGimage *svg, int alpha) {
    tile_icon_t t = { s, svg, (size - icon_size) * 0.5f, icon_size, 0 };
    if (skb_tile(s, name, st, size, radius, alpha, tile_icon, &t) != 0) return -1;
    return t.rc;
}

// The canvas as a premultiplied entry of its own size.
static skb_entry_t *canvas_entry(skb_t *s, const char *name, skb_canvas_t *c) {
    uint8_t *bgra = skb_canvas_bgra(c);
    if (!bgra) {
        fail(s, "out of memory", name);
        return NULL;
    }
    skb_entry_t *en = skb_add_entry(s, name, SLSK_KIND_PREMUL);
    if (!en) {
        free(bgra);
        return NULL;
    }
    en->e.width = (uint16_t)c->w;
    en->e.height = (uint16_t)c->h;
    en->data = bgra;
    en->e.size = (uint32_t)c->w * (uint32_t)c->h * 4u;
    return en;
}

// An app icon alone at size x size, premultiplied on nothing: Starlight
// draws it over the tile of its state (one icon serves every tile set, day
// and night).
static int bake_app_icon(skb_t *s, const char *name, NSVGimage *svg, int size) {
    skb_canvas_t c = skb_canvas_new(size, size);
    if (!c.px) {
        fail(s, "out of memory", name);
        return -1;
    }
    int rc = svg_draw_icon(s, &c, svg, 0.0f, 0.0f, (float)size);
    if (rc == 0 && !canvas_entry(s, name, &c)) rc = -1;
    free(c.px);
    return rc;
}

// A whole SVG with the outer shadows of STYLE cast by its own alpha (CSS
// drop-shadow), premultiplied, at SCALE: the cursors.
static skb_entry_t *bake_shape_scaled(skb_t *s, const char *name, NSVGimage *svg, const skb_style_t *st,
                                      float scale) {
    if (!svg_ready(s)) return NULL;
    int pad[4];
    skb_style_pads(st, pad);
    int sw = (int)ceilf(svg->width * scale), sh = (int)ceilf(svg->height * scale);
    int w = pad[0] + sw + pad[2], h = pad[1] + sh + pad[3];
    unsigned char *img = calloc((size_t)w * h * 4, 1);
    float *m = calloc((size_t)w * h, sizeof(float));
    skb_canvas_t c = skb_canvas_new(w, h);
    skb_entry_t *en = NULL;
    if (!img || !m || !c.px) {
        fail(s, "out of memory", name);
        goto out;
    }
    nsvgRasterize(s->rast, svg, (float)pad[0], (float)pad[1], scale, img, w, h, w * 4);
    for (int i = st->outer_count - 1; i >= 0; i--) {
        const skb_shadow_t *sd = &st->outer[i];
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int sx = x - (int)lroundf(sd->dx), sy = y - (int)lroundf(sd->dy);
                m[y * w + x] = (sx >= 0 && sy >= 0 && sx < w && sy < h) ? img[(sy * w + sx) * 4 + 3] / 255.0f : 0.0f;
            }
        }
        skb_blur(m, w, h, sd->blur * 0.5f);
        skb_canvas_paint(&c, m, sd->color, sd->alpha);
    }
    for (int i = 0; i < w * h; i++) {
        float a = img[i * 4 + 3] / 255.0f;
        if (a <= 0) continue;
        float *p = &c.px[i * 4];
        p[0] = img[i * 4 + 0] / 255.0f * a + p[0] * (1 - a);
        p[1] = img[i * 4 + 1] / 255.0f * a + p[1] * (1 - a);
        p[2] = img[i * 4 + 2] / 255.0f * a + p[2] * (1 - a);
        p[3] = a + p[3] * (1 - a);
    }
    en = canvas_entry(s, name, &c);
    if (en) {
        en->e.pad_l = (uint16_t)pad[0];
        en->e.pad_t = (uint16_t)pad[1];
        en->e.pad_r = (uint16_t)pad[2];
        en->e.pad_b = (uint16_t)pad[3];
    }
out:
    free(m);
    free(img);
    free(c.px);
    return en;
}

// An SVG rasterized as an 8-bit coverage mask of w x h at scale.
static int bake_coverage(skb_t *s, const char *name, NSVGimage *svg, int w, int h, float scale) {
    if (!svg_ready(s)) return -1;
    unsigned char *img = calloc((size_t)w * h * 4, 1);
    uint8_t *cov = calloc((size_t)w * h, 1);
    if (!img || !cov) {
        free(img);
        free(cov);
        fail(s, "out of memory", name);
        return -1;
    }
    nsvgRasterize(s->rast, svg, 0, 0, scale, img, w, h, w * 4);
    for (int i = 0; i < w * h; i++) cov[i] = img[i * 4 + 3];
    free(img);
    skb_entry_t *en = skb_add_entry(s, name, SLSK_KIND_MASK);
    if (!en) {
        free(cov);
        return -1;
    }
    en->e.width = (uint16_t)w;
    en->e.height = (uint16_t)h;
    en->e.size = (uint32_t)w * (uint32_t)h;
    en->data = cov;
    return 0;
}

// A mouse cursor: the SVG at size x size with STYLE's drop shadow,
// premultiplied, at most 64 x 64 (the hardware cursor's limit). Its pad_l
// and pad_t hold the hot spot (hx, hy in the SVG's units), pad_r and pad_b
// are 0: a cursor is drawn at its own size, its hot spot on the mouse.
static int bake_cursor_max(skb_t *s, const char *name, NSVGimage *svg, int size, float hx, float hy,
                           const skb_style_t *st, int max) {
    float scale = (float)size / svg->width;
    skb_entry_t *en = bake_shape_scaled(s, name, svg, st, scale);
    if (!en) return -1;
    if (en->e.width > max || en->e.height > max) {
        fail(s, max > 64 ? "a cursor at twice its size larger than 128x128" : "a cursor larger than 64x64", name);
        return -1;
    }
    en->e.pad_l = (uint16_t)(en->e.pad_l + (int)lroundf(hx * scale));
    en->e.pad_t = (uint16_t)(en->e.pad_t + (int)lroundf(hy * scale));
    en->e.pad_r = en->e.pad_b = 0;
    if (en->e.pad_l >= en->e.width || en->e.pad_t >= en->e.height) {
        fail(s, "a cursor's hot spot outside it", name);
        return -1;
    }
    return 0;
}

static int bake_cursor(skb_t *s, const char *name, NSVGimage *svg, int size, float hx, float hy,
                       const skb_style_t *st) {
    return bake_cursor_max(s, name, svg, size, hx, hy, st, 64);
}

// The same cursor at twice its size, its shadow too: "NAME-2x" (phase 17),
// for a screen with the interface at 2x, where Starlight draws the cursor on
// the screen itself (starlight_cursor.c), up to 128 x 128.
static int bake_cursor_2x(skb_t *s, const char *name, NSVGimage *svg, int size, float hx, float hy,
                          const skb_style_t *st) {
    char name2[SLSK_NAME_MAX];
    size_t n = strlen(name);
    if (n + 4u > sizeof(name2)) return 0;   // no room for the name: the cursor grows as before
    memcpy(name2, name, n);
    memcpy(name2 + n, "-2x", 4u);
    skb_style_t st2 = *st;
    for (int i = 0; i < st2.outer_count; i++) {
        st2.outer[i].dx *= 2.0f;
        st2.outer[i].dy *= 2.0f;
        st2.outer[i].blur *= 2.0f;
        st2.outer[i].spread *= 2.0f;
    }
    return bake_cursor_max(s, name2, svg, size * 2, hx, hy, &st2, 128);
}

// A cursor from a PNG (phase 13): the picture at its own size, STYLE's outer
// shadows cast by its alpha under it, the hot spot in its pixels.
static int bake_png_cursor(skb_t *s, const char *name, const char *file, int size, float hx, float hy,
                           const skb_style_t *st) {
    size_t len = 0;
    uint8_t *png = s->read(s->read_user, file, &len), *rgba = NULL;
    if (!png) {
        fail(s, "cannot read", file);
        return -1;
    }
    uint32_t pw = 0, ph = 0;
    int r = peos_png_decode(png, len, 64u * 64u, &rgba, &pw, &ph);
    free(png);
    if (r != PEOS_PNG_OK) {
        fail(s, r == PEOS_PNG_ERR_TOO_BIG ? "a cursor larger than 64x64" : "bad png", file);
        return -1;
    }
    if ((int)(pw > ph ? pw : ph) != size) {   // drawn at its own size: say it
        free(rgba);
        fail(s, "a cursor's size is not its picture's", name);
        return -1;
    }
    int pad[4];
    skb_style_pads(st, pad);
    int w = pad[0] + (int)pw + pad[2], h = pad[1] + (int)ph + pad[3];
    size_t n = (size_t)w * h;
    float *shape = calloc(n, sizeof(float)), *m = calloc(n, sizeof(float));
    skb_canvas_t c = skb_canvas_new(w, h);
    if (!shape || !m || !c.px) {
        free(shape);
        free(m);
        free(c.px);
        free(rgba);
        fail(s, "out of memory", name);
        return -1;
    }
    for (uint32_t y = 0; y < ph; y++) {
        for (uint32_t x = 0; x < pw; x++)
            shape[(size_t)(y + (uint32_t)pad[1]) * w + x + (uint32_t)pad[0]] = rgba[((size_t)y * pw + x) * 4u + 3u] / 255.0f;
    }
    for (int i = st->outer_count - 1; i >= 0; i--) {
        const skb_shadow_t *sd = &st->outer[i];
        if (sd->alpha <= 0.0f) continue;
        int dx = roundi(sd->dx), dy = roundi(sd->dy);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int sx = x - dx, sy = y - dy;
                m[(size_t)y * w + x] = (sx >= 0 && sy >= 0 && sx < w && sy < h) ? shape[(size_t)sy * w + sx] : 0.0f;
            }
        }
        skb_blur(m, w, h, sd->blur * 0.5f);
        skb_canvas_paint(&c, m, sd->color, sd->alpha);
    }
    for (uint32_t y = 0; y < ph; y++) {   // the picture over its shadow
        for (uint32_t x = 0; x < pw; x++) {
            const uint8_t *p = rgba + ((size_t)y * pw + x) * 4u;
            float a = p[3] / 255.0f;
            float *d = c.px + ((size_t)(y + (uint32_t)pad[1]) * w + x + (uint32_t)pad[0]) * 4u;
            for (int k = 0; k < 3; k++) d[k] = p[k] / 255.0f * a + d[k] * (1.0f - a);
            d[3] = a + d[3] * (1.0f - a);
        }
    }
    free(m);
    free(shape);
    free(rgba);
    skb_entry_t *en = skb_add_entry(s, name, SLSK_KIND_PREMUL);
    if (!en) {
        free(c.px);
        return -1;
    }
    en->e.width = (uint16_t)w;
    en->e.height = (uint16_t)h;
    en->data = skb_canvas_bgra(&c);
    en->e.size = (uint32_t)n * 4u;
    free(c.px);
    if (!en->data) {
        fail(s, "out of memory", name);
        return -1;
    }
    if (w > 64 || h > 64) {
        fail(s, "a cursor larger than 64x64", name);
        return -1;
    }
    // the hot spot in pad_l, pad_t (as the SVG ones)
    en->e.pad_l = (uint16_t)(pad[0] + (int)lroundf(hx));
    en->e.pad_t = (uint16_t)(pad[1] + (int)lroundf(hy));
    if (en->e.pad_l >= en->e.width || en->e.pad_t >= en->e.height) {
        fail(s, "a cursor's hot spot outside it", name);
        return -1;
    }
    return 0;
}

// The lines that need files: icon, fileicon, tile, filetile, appicon,
// shapemask, cursor, mask, font. 1 done, 0 not one of these, -1 wrong.
static int image_line(skb_t *s, char **tok, int n);

static int svg_font_line(skb_t *s, char **tok, int n) {
    int rc = 0;
    if (!strcmp(tok[0], "image") && n >= 3) return image_line(s, tok, n);
    if ((!strcmp(tok[0], "icon") || !strcmp(tok[0], "fileicon")) && n == 3) {
        int file = tok[0][0] == 'f';
        skb_icon_t *list = file ? s->file_icons : s->icons;
        int *count = file ? &s->file_icon_count : &s->icon_count;
        if (strlen(tok[1]) >= SKB_NAME || (file && strncmp(tok[1], "file-", 5) != 0)) {
            fail(s, "bad icon name", tok[1]);
            return -1;
        }
        int at = *count;
        for (int i = 0; i < *count; i++) {
            if (!strcmp(list[i].name, tok[1])) at = i;   // the same icon again: the later one
        }
        if (at == SKB_MAX_ICONS) {
            fail(s, "too many icons", tok[1]);
            return -1;
        }
        NSVGimage *svg = svg_load(s, tok[2]);
        if (!svg) return -1;
        if (at < *count) nsvgDelete(list[at].svg);
        else (*count)++;
        snprintf(list[at].name, sizeof(list[at].name), "%s", tok[1]);
        list[at].svg = svg;
        return 1;
    }
    if ((!strcmp(tok[0], "tile") || !strcmp(tok[0], "filetile")) &&
        (n == 6 || (n == 7 && !strcmp(tok[6], "alpha")))) {
        int file = tok[0][0] == 'f';
        skb_icon_t *list = file ? s->file_icons : s->icons;
        int count = file ? s->file_icon_count : s->icon_count;
        const skb_style_t *st = skb_find_style(s, tok[2]);
        if (!st) {
            fail(s, "unknown style", tok[2]);
            return -1;
        }
        for (int i = 0; i < count; i++) {
            char name[SLSK_NAME_MAX];
            // File icons are already named file-*: the set replaces "file".
            const char *icon_name = file ? list[i].name + 5 : list[i].name;
            if (entry_name(s, name, tok[1], icon_name) != 0) return -1;
            if (bake_tile(s, name, st, atoi(tok[3]), atoi(tok[4]), (float)atof(tok[5]), list[i].svg, n == 7) != 0)
                return -1;
        }
        return 1;
    }
    if (!strcmp(tok[0], "appicon") && n == 3) {
        int size = atoi(tok[2]);
        if (size <= 0 || size > 512) {
            fail(s, "bad icon size", tok[2]);
            return -1;
        }
        for (int i = 0; i < s->icon_count; i++) {
            if (!s->icons[i].svg->shapes) continue;   // the blank one
            char name[SLSK_NAME_MAX];
            if (entry_name(s, name, tok[1], s->icons[i].name) != 0) return -1;
            if (bake_app_icon(s, name, s->icons[i].svg, size) != 0) return -1;
        }
        return 1;
    }
    if (!strcmp(tok[0], "shapemask") && n == 3) {
        // An SVG at its own size as a coverage mask: the outline of a
        // "shape" (the fin), which Starlight bakes again with the theme's
        // colours.
        NSVGimage *svg = svg_load(s, tok[2]);
        if (!svg) return -1;
        if (svg->width > 1024.0f || svg->height > 1024.0f) {   // drawn at its own size: pixels
            nsvgDelete(svg);
            fail(s, "a shape mask larger than 1024 px", tok[2]);
            return -1;
        }
        rc = bake_coverage(s, tok[1], svg, (int)ceilf(svg->width), (int)ceilf(svg->height), 1.0f);
        nsvgDelete(svg);
        return rc == 0 ? 1 : -1;
    }
    if (!strcmp(tok[0], "mask") && n == 4) {
        // An SVG drawn as an 8-bit coverage mask, tinted when Starlight draws it.
        int size = atoi(tok[3]);
        if (size <= 0 || size > 512) {
            fail(s, "bad mask size", tok[3]);
            return -1;
        }
        NSVGimage *svg = svg_load(s, tok[2]);
        if (!svg) return -1;
        rc = bake_coverage(s, tok[1], svg, size, size, (float)size / svg->width);
        nsvgDelete(svg);
        return rc == 0 ? 1 : -1;
    }
    if (!strcmp(tok[0], "cursor") && n == 7) {
        char name[SLSK_NAME_MAX];
        const skb_style_t *st = skb_find_style(s, tok[6]);
        int size = atoi(tok[3]);
        if (!st) {
            fail(s, "unknown style", tok[6]);
            return -1;
        }
        if (size <= 0 || size > 64 || entry_name(s, name, "cursor", tok[1]) != 0) {
            fail(s, "bad cursor", tok[1]);
            return -1;
        }
        size_t fl = strlen(tok[2]);
        if (fl > 4u && !strcmp(tok[2] + fl - 4u, ".png"))   // a picture (phase 13)
            return bake_png_cursor(s, name, tok[2], size, (float)atof(tok[4]), (float)atof(tok[5]), st) == 0 ? 1 : -1;
        NSVGimage *svg = svg_load(s, tok[2]);
        if (!svg) return -1;
        rc = bake_cursor(s, name, svg, size, (float)atof(tok[4]), (float)atof(tok[5]), st);
        if (rc == 0) rc = bake_cursor_2x(s, name, svg, size, (float)atof(tok[4]), (float)atof(tok[5]), st);
        nsvgDelete(svg);
        return rc == 0 ? 1 : -1;
    }
    if (!strcmp(tok[0], "font") && (n == 4 || n == 5)) {
        int digits = 0;
        if (n == 5) {
            if (!strcmp(tok[4], "digits")) digits = 1;
            else if (!strcmp(tok[4], "numbers")) digits = 2;
            else {
                fail(s, "unknown font field", tok[4]);
                return -1;
            }
        }
        // a role of a "face" line, or a file (the recipes before phase 12)
        const char *file = skb_face_file(s, tok[2]);
        if (!file && !strchr(tok[2], '.')) {
            fail(s, "unknown face", tok[2]);
            return -1;
        }
        if (!file) file = tok[2];
        const skb_face_file_t *ff = NULL;
        for (int i = 0; i < SKB_FACE_FILES; i++) {
            if (s->face_files[i].data && !strcmp(s->face_files[i].file, file)) ff = &s->face_files[i];
        }
        if (!ff) {   // read once, kept for the other sizes (the oldest one out)
            size_t len = 0;
            uint8_t *ttf = strlen(file) < SKB_PATH ? s->read(s->read_user, file, &len) : NULL;
            if (!ttf) {
                fail(s, "cannot read", file);
                return -1;
            }
            // a theme's own font is anybody's: looked at before stb_truetype,
            // with the zeros it may read into (PeOS's own are not)
            if (strncmp(file, "system:", 7) != 0) {
                uint8_t *padded = realloc(ttf, len + TTF_PAD);
                if (padded) memset(padded + len, 0, TTF_PAD);
                if (!padded || !ttf_check(padded, len)) {
                    free(padded ? padded : ttf);
                    fail(s, "bad font", file);
                    return -1;
                }
                ttf = padded;
            }
            skb_face_file_t *slot = &s->face_files[s->face_file_next];
            s->face_file_next = (s->face_file_next + 1) % SKB_FACE_FILES;
            free(slot->data);
            memset(slot, 0, sizeof(*slot));
            memcpy(slot->file, file, strlen(file));
            slot->data = ttf;
            slot->len = len;
            ff = slot;
        }
        rc = skb_font(s, tok[1], ff->data, ff->len, atoi(tok[3]), digits);
        return rc == 0 ? 1 : -1;
    }
    return 0;
}

const char *skb_face_file(const skb_t *s, const char *role) {
    for (int i = 0; i < s->face_count; i++) {
        if (!strcmp(s->faces[i].role, role)) return s->faces[i].file;
    }
    return NULL;
}

// ---------------------------------------------------------------- images

// "L,T,R,B": four numbers of 0..4096.
static int four(const char *t, int out[4]) {
    for (int i = 0; i < 4; i++) {
        if (*t < '0' || *t > '9') return 0;
        int v = 0;
        while (*t >= '0' && *t <= '9') {
            v = v * 10 + (*t++ - '0');
            if (v > 4096) return 0;
        }
        out[i] = v;
        if (i < 3 && *t++ != ',') return 0;
    }
    return *t == '\0';
}

// image NAME FILE.png [slice=L,T,R,B] [pad=L,T,R,B] [edges=stretch|tile] [tint=COLOUR]
//       [paint=MASK.png@COLOUR]
// paint: the mask's alpha (a picture of the same size) painted in a colour of
// the theme over the picture: a line in the accent the user picked (Acciaio's
// title bar), baked again when it changes (phase 18, 2026-12-21).
static int image_line(skb_t *s, char **tok, int n) {
    if (strlen(tok[1]) >= SKB_NAME) {
        fail(s, "bad image name", tok[1]);
        return -1;
    }
    skb_image_t im;
    memset(&im, 0, sizeof(im));
    memcpy(im.name, tok[1], strlen(tok[1]));
    int tinted = 0;
    skb_rgb_t tint = { 1, 1, 1 };
    const char *paint_file = NULL;
    char paint_name[256];
    skb_rgb_t paint = { 1, 1, 1 };
    for (int i = 3; i < n; i++) {
        const char *t = tok[i];
        int ok = 1;
        if (!strncmp(t, "slice=", 6)) ok = four(t + 6, im.slice);
        else if (!strncmp(t, "pad=", 4)) ok = four(t + 4, im.pad);
        else if (!strcmp(t, "edges=stretch")) im.tile = 0;
        else if (!strcmp(t, "edges=tile")) im.tile = 1;
        else if (!strncmp(t, "tint=", 5)) {
            if (skb_color(s, t + 5, &tint, NULL) != 0) return -1;
            tinted = 1;
        } else if (!strncmp(t, "paint=", 6)) {
            const char *at = strchr(t + 6, '@');
            size_t fl = at ? (size_t)(at - (t + 6)) : 0u;
            if (!at || fl == 0u || fl >= sizeof(paint_name)) {
                fail(s, "bad image field", t);
                return -1;
            }
            memcpy(paint_name, t + 6, fl);
            paint_name[fl] = '\0';
            if (skb_color(s, at + 1, &paint, NULL) != 0) return -1;
            paint_file = paint_name;
        } else {
            fail(s, "unknown image field", t);
            return -1;
        }
        if (!ok) {
            fail(s, "bad image field", t);
            return -1;
        }
    }
    size_t len = 0;
    uint8_t *png = s->read(s->read_user, tok[2], &len);
    if (!png) {
        fail(s, "cannot read", tok[2]);
        return -1;
    }
    uint32_t w = 0, h = 0;
    int r = peos_png_decode(png, len, SKB_IMAGE_MAX_PIXELS, &im.rgba, &w, &h);
    free(png);
    if (r != PEOS_PNG_OK) {
        fail(s, r == PEOS_PNG_ERR_TOO_BIG ? "image too big" : "bad png", tok[2]);
        return -1;
    }
    im.w = (int)w;
    im.h = (int)h;
    // the nine slices and the margins inside the picture
    if (((im.slice[0] || im.slice[2]) && im.slice[0] + im.slice[2] >= im.w) ||
        ((im.slice[1] || im.slice[3]) && im.slice[1] + im.slice[3] >= im.h) || im.pad[0] + im.pad[2] >= im.w ||
        im.pad[1] + im.pad[3] >= im.h || w > 65535u || h > 65535u) {
        free(im.rgba);
        fail(s, "slices or pads leave nothing", tok[1]);
        return -1;
    }
    if (tinted) {   // the theme's colour times the picture's
        uint8_t m[3] = { (uint8_t)roundi(tint.r * 255.0f), (uint8_t)roundi(tint.g * 255.0f), (uint8_t)roundi(tint.b * 255.0f) };
        for (size_t i = 0; i < (size_t)w * h; i++) {
            for (int c = 0; c < 3; c++) im.rgba[i * 4u + c] = (uint8_t)((im.rgba[i * 4u + c] * m[c] + 127u) / 255u);
        }
    }
    if (paint_file) {   // the mask's alpha in the colour, over the picture
        size_t ml = 0;
        uint8_t *mpng = s->read(s->read_user, paint_file, &ml);
        uint8_t *mask = NULL;
        uint32_t mw = 0, mh = 0;
        int mr = mpng ? peos_png_decode(mpng, ml, SKB_IMAGE_MAX_PIXELS, &mask, &mw, &mh) : PEOS_PNG_ERR_SIGNATURE;
        free(mpng);
        if (mr != PEOS_PNG_OK || mw != w || mh != h) {
            free(mask);
            free(im.rgba);
            fail(s, mr != PEOS_PNG_OK ? "cannot read the paint mask" : "the paint mask's size is not the picture's", paint_file);
            return -1;
        }
        uint8_t m[3] = { (uint8_t)roundi(paint.r * 255.0f), (uint8_t)roundi(paint.g * 255.0f), (uint8_t)roundi(paint.b * 255.0f) };
        for (size_t i = 0; i < (size_t)w * h; i++) {
            uint32_t a = mask[i * 4u + 3u];
            if (!a) continue;
            uint8_t *px = im.rgba + i * 4u;
            for (int c = 0; c < 3; c++) px[c] = (uint8_t)((px[c] * (255u - a) + m[c] * a + 127u) / 255u);
            if (px[3] < a) px[3] = (uint8_t)a;
        }
        free(mask);
    }
    int at = s->image_count;
    for (int i = 0; i < s->image_count; i++) {
        if (!strcmp(s->images[i].name, im.name)) at = i;   // the same name again: the later one
    }
    if (at == SKB_MAX_IMAGES) {
        free(im.rgba);
        fail(s, "too many images", tok[1]);
        return -1;
    }
    if (at < s->image_count) free(s->images[at].rgba);
    else s->image_count++;
    s->images[at] = im;
    return 1;
}

// surface NAME image=IMAGE: the picture premultiplied, as a nine-slice sprite.
static int image_surface(skb_t *s, const char *name, const char *image) {
    const skb_image_t *im = NULL;
    for (int i = 0; i < s->image_count; i++) {
        if (!strcmp(s->images[i].name, image)) im = &s->images[i];
    }
    if (!im) {
        fail(s, "unknown image", image);
        return -1;
    }
    size_t px = (size_t)im->w * im->h;
    int opaque = 1;
    for (size_t i = 0; i < px && opaque; i++) opaque = im->rgba[i * 4u + 3u] == 255u;
    skb_entry_t *en = skb_add_entry(s, name, opaque ? SLSK_KIND_OPAQUE : SLSK_KIND_PREMUL);
    if (!en) return -1;
    en->data = malloc(px * 4u);
    if (!en->data) {
        fail(s, "out of memory", name);
        return -1;
    }
    for (size_t i = 0; i < px; i++) {
        const uint8_t *p = im->rgba + i * 4u;
        uint32_t a = p[3];
        en->data[i * 4u + 0u] = (uint8_t)((p[2] * a + 127u) / 255u);
        en->data[i * 4u + 1u] = (uint8_t)((p[1] * a + 127u) / 255u);
        en->data[i * 4u + 2u] = (uint8_t)((p[0] * a + 127u) / 255u);
        en->data[i * 4u + 3u] = (uint8_t)a;
    }
    en->e.width = (uint16_t)im->w;
    en->e.height = (uint16_t)im->h;
    en->e.slice_l = (uint16_t)im->slice[0], en->e.slice_t = (uint16_t)im->slice[1];
    en->e.slice_r = (uint16_t)im->slice[2], en->e.slice_b = (uint16_t)im->slice[3];
    en->e.pad_l = (uint16_t)im->pad[0], en->e.pad_t = (uint16_t)im->pad[1];
    en->e.pad_r = (uint16_t)im->pad[2], en->e.pad_b = (uint16_t)im->pad[3];
    if (!im->tile) en->e.flags |= SLSK_FLAG_STRETCH;
    en->e.size = (uint32_t)(px * 4u);
    return 0;
}

// ---------------------------------------------------------------- the recipe

int skb_recipe_line(skb_t *s, char **tok, int n) {
    if (!strcmp(tok[0], "color") && (n == 3 || n == 4)) {
        skb_rgb_t c;
        unsigned a = 255u;
        if (strlen(tok[2]) < 6 || hex_rgb(tok[2], &c) != 0 ||
            (n == 4 && (strlen(tok[3]) != 2 || sscanf(tok[3], "%2x", &a) != 1))) {
            fail(s, "bad colour", tok[n == 4 ? 3 : 2]);
            return -1;
        }
        return skb_var_set(s, tok[1], c, (float)a / 255.0f, 0) == 0 ? 1 : -1;
    }
    if (!strcmp(tok[0], "ground") && n == 2) {
        return skb_color(s, tok[1], &s->ground, NULL) == 0 ? 1 : -1;
    }
    if (!strcmp(tok[0], "style") && n >= 3) {
        // a style of that name again (a theme's skin over the system's): in its place
        skb_style_t *st = (skb_style_t *)skb_find_style(s, tok[1]);
        if (!st && s->style_count >= SKB_MAX_STYLES) {
            fail(s, "too many styles", tok[1]);
            return -1;
        }
        if (!st) st = &s->styles[s->style_count++];
        memset(st, 0, sizeof(*st));
        snprintf(st->name, sizeof(st->name), "%s", tok[1]);
        st->fill_alpha = 1.0f;
        for (int i = 2; i < n; i++) {
            const char *t = tok[i];
            if (!strncmp(t, "fill=", 5)) {
                if (skb_color(s, t + 5, &st->fill, &st->fill_alpha) != 0) return -1;
            } else if (!strncmp(t, "grad=", 5)) {
                char a[24], b[24];
                float deg = 0, stop = 0;
                if (sscanf(t + 5, "%23[^,],%23[^,],%f,%f", a, b, &deg, &stop) != 4 ||
                    skb_color(s, a, &st->fill, NULL) != 0 || skb_color(s, b, &st->grad_to, NULL) != 0) {
                    fail(s, "bad gradient", t);
                    return -1;
                }
                st->gradient = 1;
                st->grad_deg = deg;
                st->grad_stop = stop / 100.0f;
            } else if (!strncmp(t, "stroke=", 7)) {
                if (skb_color(s, t + 7, &st->stroke, &st->stroke_alpha) != 0) return -1;
            } else if (!strncmp(t, "shadow=", 7) || !strncmp(t, "inset=", 6)) {
                int outer = t[0] == 's';
                skb_shadow_t *list = outer ? st->outer : st->inner;
                int *count = outer ? &st->outer_count : &st->inner_count;
                if (*count >= SKB_MAX_SHADOWS) {
                    fail(s, "too many shadows", st->name);
                    return -1;
                }
                if (parse_shadow(s, t + (outer ? 7 : 6), &list[(*count)++]) != 0) return -1;
            } else {
                fail(s, "unknown style field", t);
                return -1;
            }
        }
        return 1;
    }
    if (!strcmp(tok[0], "face") && n == 3) {
        // face ROLE FILE.ttf | system:NAME: a role named again takes the later file
        if (strlen(tok[1]) >= SKB_NAME || !metric_chars(tok[1], 1) || strlen(tok[2]) >= SKB_PATH) {
            fail(s, "bad face", tok[1]);
            return -1;
        }
        int at = s->face_count;
        for (int i = 0; i < s->face_count; i++) {
            if (!strcmp(s->faces[i].role, tok[1])) at = i;
        }
        if (at == SKB_MAX_FACES) {
            fail(s, "too many faces", tok[1]);
            return -1;
        }
        if (at == s->face_count) s->face_count++;
        memset(&s->faces[at], 0, sizeof(s->faces[at]));
        memcpy(s->faces[at].role, tok[1], strlen(tok[1]));
        memcpy(s->faces[at].file, tok[2], strlen(tok[2]));
        return 1;
    }
    if (!strcmp(tok[0], "surface") && n == 3 && !strncmp(tok[2], "image=", 6))
        return image_surface(s, tok[1], tok[2] + 6) == 0 ? 1 : -1;
    if (!strcmp(tok[0], "surface") && n >= 4) {
        const skb_style_t *st = skb_find_style(s, tok[2]);
        if (!st) {
            fail(s, "unknown style", tok[2]);
            return -1;
        }
        int height = 0, alpha = 0;
        for (int i = 4; i < n; i++) {
            if (!strcmp(tok[i], "alpha")) alpha = 1;
            else height = atoi(tok[i]);
        }
        return skb_surface(s, tok[1], st, atoi(tok[3]), height, alpha) == 0 ? 1 : -1;
    }
    if (!strcmp(tok[0], "shape") && (n == 4 || n == 5) && s->mask) {   // shape NAME MASK STYLE [open=SIDES]
        int open = 0;
        if (n == 5) {
            if (strncmp(tok[4], "open=", 5) != 0) {
                fail(s, "unknown shape field", tok[4]);
                return -1;
            }
            for (const char *p = tok[4] + 5; *p; p++) {
                if (!strncmp(p, "left", 4)) open |= SKB_OPEN_LEFT, p += 3;
                else if (!strncmp(p, "right", 5)) open |= SKB_OPEN_RIGHT, p += 4;
                else if (!strncmp(p, "top", 3)) open |= SKB_OPEN_TOP, p += 2;
                else if (!strncmp(p, "bottom", 6)) open |= SKB_OPEN_BOTTOM, p += 5;
                else if (*p != ',') {
                    fail(s, "unknown side", tok[4]);
                    return -1;
                }
            }
        }
        const skb_style_t *st = skb_find_style(s, tok[3]);
        int mw = 0, mh = 0;
        const uint8_t *cov = s->mask(s->mask_user, tok[2], &mw, &mh);
        if (!st || !cov) {
            fail(s, st ? "unknown mask" : "unknown style", st ? tok[2] : tok[3]);
            return -1;
        }
        return skb_shape(s, tok[1], st, cov, mw, mh, open) == 0 ? 1 : -1;
    }
    if (!strcmp(tok[0], "tilebase") && (n == 5 || (n == 6 && !strcmp(tok[5], "alpha")))) {
        // The tile alone, as "SET-blank": the icon comes on top at run time.
        const skb_style_t *st = skb_find_style(s, tok[2]);
        if (!st) {
            fail(s, "unknown style", tok[2]);
            return -1;
        }
        char name[SLSK_NAME_MAX + 8];
        snprintf(name, sizeof(name), "%s-blank", tok[1]);
        return skb_tile(s, name, st, atoi(tok[3]), atoi(tok[4]), n == 6, NULL, NULL) == 0 ? 1 : -1;
    }
    if (!strcmp(tok[0], "metrics") && n >= 3) {
        for (int i = 2; i < n; i++) {
            const char *eq = strchr(tok[i], '=');
            char key[SLSK_METRIC_KEY_MAX + 1];
            size_t kl = eq ? (size_t)(eq - tok[i]) : 0u;
            if (!eq || kl == 0 || kl >= SLSK_METRIC_KEY_MAX) {
                fail(s, "bad metric", tok[i]);
                return -1;
            }
            memcpy(key, tok[i], kl);
            key[kl] = '\0';
            if (skb_metric(s, tok[1], key, eq + 1) != 0) return -1;
        }
        return 1;
    }
    if (!strcmp(tok[0], "control") && n >= 3) return skb_control(s, tok[1], tok + 2, n - 2) == 0 ? 1 : -1;
    if (s->read) return svg_font_line(s, tok, n);
    return 0;
}

// ---------------------------------------------------------------- controls

// theme.cfg's keys, in the order of SLSK_TOK_*
static const char *const k_tokens[SLSK_TOK_COUNT] = {
    "bg_canvas", "bg_panel", "bg_control", "bg_control_hover", "bg_control_active", "border", "border_focus",
    "text_primary", "text_secondary", "text_disabled", "accent", "accent_hover", "accent_active", "danger",
    "success", "warning", "shadow_dark", "shadow_light", "neon", "outline",
};

// RRGGBB or a theme colour's name, into *kind, *token, rgb. len: its bytes.
static int ccolor_one(const char *t, size_t len, uint8_t *kind, uint8_t *token, uint8_t *r, uint8_t *g, uint8_t *b) {
    if (len == 6u) {
        uint32_t v = 0;
        size_t i = 0;
        for (; i < 6u; i++) {
            char c = t[i];
            int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
            if (d < 0) break;
            v = v * 16u + (uint32_t)d;
        }
        if (i == 6u) {
            *kind = SLSK_CC_RGB;
            *r = (uint8_t)(v >> 16), *g = (uint8_t)(v >> 8), *b = (uint8_t)v;
            return 1;
        }
    }
    for (uint8_t k = 0; k < SLSK_TOK_COUNT; k++) {
        if (strlen(k_tokens[k]) == len && !strncmp(k_tokens[k], t, len)) {
            *kind = SLSK_CC_TOKEN;
            *token = k;
            return 1;
        }
    }
    return 0;
}

// COLOR, or COLOR>COLOR:PCT (moved PCT% toward the second).
static int ccolor(const char *t, size_t len, slsk_ccolor_t *c) {
    memset(c, 0, sizeof(*c));
    const char *gt = memchr(t, '>', len);
    if (!gt) return ccolor_one(t, len, &c->kind, &c->token, &c->r, &c->g, &c->b);
    const char *colon = memchr(gt, ':', len - (size_t)(gt - t));
    if (!colon || !ccolor_one(t, (size_t)(gt - t), &c->kind, &c->token, &c->r, &c->g, &c->b) ||
        !ccolor_one(gt + 1, (size_t)(colon - gt - 1), &c->to_kind, &c->to_token, &c->to_r, &c->to_g, &c->to_b))
        return 0;
    int pct = 0;
    const char *p = colon + 1, *end = t + len;
    if (p == end) return 0;
    for (; p < end; p++) {
        if (*p < '0' || *p > '9' || (pct = pct * 10 + (*p - '0')) > 100) return 0;
    }
    c->pct = (uint8_t)pct;
    return 1;
}

// Comma-separated integers of [lo, hi] from *p, up to n of them; the rest of
// the item (a colour, maybe an alpha) left at *p.
static int cints(const char **p, int *out, int n, int lo, int hi) {
    for (int i = 0; i < n; i++) {
        const char *q = *p;
        int neg = *q == '-';
        if (neg) q++;
        if (*q < '0' || *q > '9') return 0;
        int v = 0;
        while (*q >= '0' && *q <= '9') {
            v = v * 10 + (*q++ - '0');
            if (v > 1000) return 0;
        }
        if (neg) v = -v;
        if (v < lo || v > hi || *q != ',') return 0;
        out[i] = v;
        *p = q + 1;
    }
    return 1;
}

// COLOR[,ALPHA] at the end of an item.
static int ccolor_alpha(const char *p, slsk_ccolor_t *c, uint8_t *alpha) {
    const char *comma = strrchr(p, ',');
    size_t len = comma ? (size_t)(comma - p) : strlen(p);
    *alpha = 255u;
    if (comma) {
        const char *q = comma + 1;
        int v = 0;
        if (!*q) return 0;
        for (; *q; q++) {
            if (*q < '0' || *q > '9' || (v = v * 10 + (*q - '0')) > 255) return 0;
        }
        *alpha = (uint8_t)v;
    }
    return ccolor(p, len, c);
}

int skb_control(skb_t *s, const char *kind, char **items, int n) {
    char name[SLSK_NAME_MAX];
    size_t pl = strlen(SLSK_CONTROL_PREFIX), kl = strlen(kind);
    if (kl == 0 || pl + kl >= SLSK_NAME_MAX || !metric_chars(kind, 1)) {
        fail(s, "bad control", kind);
        return -1;
    }
    slsk_control_t c;
    memset(&c, 0, sizeof(c));
    for (int i = 0; i < n; i++) {
        const char *it = items[i];
        const char *eq = strchr(it, '=');
        if (!eq) {
            fail(s, "bad control item", it);
            return -1;
        }
        size_t key = (size_t)(eq - it);
        const char *v = eq + 1;
        if (key == 4u && !strncmp(it, "fill", 4)) {
            if (!ccolor(v, strlen(v), &c.fill)) {
                fail(s, "bad control colour", it);
                return -1;
            }
            continue;
        }
        if (c.count >= SLSK_CONTROL_SHADOWS) {
            fail(s, "too many control shadows", it);
            return -1;
        }
        slsk_cshadow_t *sh = &c.shadows[c.count];
        int ok = 0;
        if ((key == 6u && !strncmp(it, "shadow", 6)) || (key == 5u && !strncmp(it, "inset", 5))) {
            int d[3];
            sh->type = key == 5u ? SLSK_CS_INSET : SLSK_CS_SHADOW;
            ok = cints(&v, d, 3, -127, 127) && d[2] >= 0 && ccolor_alpha(v, &sh->color, &sh->alpha);
            if (ok) sh->dx = (int8_t)d[0], sh->dy = (int8_t)d[1], sh->blur = (uint8_t)d[2];
        } else if (key == 7u && !strncmp(it, "outline", 7) && !strcmp(v, "auto")) {
            sh->type = SLSK_CS_OUTLINE_AUTO;
            sh->alpha = 255u;
            ok = 1;
        } else if ((key == 7u && !strncmp(it, "outline", 7)) || (key == 10u && !strncmp(it, "outline-in", 10))) {
            sh->type = key == 7u ? SLSK_CS_OUTLINE : SLSK_CS_OUTLINE_IN;
            ok = ccolor_alpha(v, &sh->color, &sh->alpha);
        } else if (key == 5u && !strncmp(it, "clear", 5)) {
            int a = 0;
            sh->type = SLSK_CS_CLEAR;
            ok = *v != '\0';
            for (const char *q = v; ok && *q; q++) ok = *q >= '0' && *q <= '9' && (a = a * 10 + (*q - '0')) <= 255;
            sh->alpha = (uint8_t)a;
        } else {
            fail(s, "bad control item", it);
            return -1;
        }
        if (!ok) {
            fail(s, "bad control value", it);
            return -1;
        }
        c.count++;
    }
    if (!c.fill.kind) {
        fail(s, "control without fill", kind);
        return -1;
    }
    memcpy(name, SLSK_CONTROL_PREFIX, pl);
    memcpy(name + pl, kind, kl + 1u);
    skb_entry_t *en = skb_add_entry(s, name, SLSK_KIND_CONTROL);
    if (!en) return -1;
    en->data = malloc(sizeof(c));
    if (!en->data) {
        fail(s, "out of memory", kind);
        return -1;
    }
    memcpy(en->data, &c, sizeof(c));
    en->e.size = (uint32_t)sizeof(c);
    return 0;
}

// ---------------------------------------------------------------- metrics

static int metric_chars(const char *t, int word) {
    for (; *t; t++) {
        char c = *t;
        int ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
                 (word && (c == ',' || c == '.' || c == '-' || c == ':'));
        if (!ok) return 0;
    }
    return 1;
}

// A number: an optional minus, digits, within int32.
static int metric_number(const char *t, int32_t *out) {
    const char *p = t;
    int neg = *p == '-';
    if (neg) p++;
    if (!*p) return 0;
    int64_t v = 0;
    for (; *p; p++) {
        if (*p < '0' || *p > '9') return 0;
        v = v * 10 + (*p - '0');
        if (v > 2147483647LL) return 0;
    }
    *out = (int32_t)(neg ? -v : v);
    return 1;
}

int skb_metric(skb_t *s, const char *group, const char *key, const char *value) {
    char name[SLSK_NAME_MAX];
    size_t pl = strlen(SLSK_METRICS_PREFIX), gl = strlen(group);
    if (gl == 0 || pl + gl >= SLSK_NAME_MAX || !metric_chars(group, 0)) {
        fail(s, "bad metrics group", group);
        return -1;
    }
    if (!key[0] || strlen(key) >= SLSK_METRIC_KEY_MAX || !metric_chars(key, 0)) {
        fail(s, "bad metric key", key);
        return -1;
    }
    slsk_metric_t m;
    memset(&m, 0, sizeof(m));
    memcpy(m.key, key, strlen(key));
    if (!metric_number(value, &m.value)) {
        // a word starts with a letter (or ':', a window layout with nothing
        // on the left): digits that are no number are wrong
        if (!((value[0] >= 'a' && value[0] <= 'z') || value[0] == ':') || strlen(value) >= SLSK_METRIC_WORD_MAX || !metric_chars(value, 1)) {
            fail(s, "bad metric value", value);
            return -1;
        }
        memcpy(m.word, value, strlen(value));
    }
    memcpy(name, SLSK_METRICS_PREFIX, pl);
    memcpy(name + pl, group, gl + 1u);
    skb_entry_t *en = NULL;
    for (int i = 0; i < s->entry_count; i++) {
        if (s->entries[i].e.kind == SLSK_KIND_METRICS && !strcmp(s->entries[i].e.name, name)) en = &s->entries[i];
    }
    if (en) {   // a key again: the later wins
        slsk_metric_t *have = (slsk_metric_t *)(void *)en->data;
        for (uint32_t k = 0; k < en->e.size / sizeof(slsk_metric_t); k++) {
            if (!strcmp(have[k].key, key)) {
                have[k] = m;
                return 0;
            }
        }
    } else {
        en = skb_add_entry(s, name, SLSK_KIND_METRICS);
        if (!en) return -1;
    }
    if (en->e.size / sizeof(slsk_metric_t) >= SKB_MAX_METRICS) {
        fail(s, "too many metrics", group);
        return -1;
    }
    uint8_t *grown = realloc(en->data, en->e.size + sizeof(slsk_metric_t));
    if (!grown) {
        fail(s, "out of memory", group);
        return -1;
    }
    memcpy(grown + en->e.size, &m, sizeof(m));
    en->data = grown;
    en->e.size += (uint32_t)sizeof(slsk_metric_t);
    return 0;
}

uint32_t skb_version(const skb_t *s) {
    uint32_t v = SLSK_VERSION_MIN;   // as before: the same bytes
    for (int i = 0; i < s->entry_count; i++) {
        if (s->entries[i].e.kind == SLSK_KIND_CONTROL) return 3u;
        if (s->entries[i].e.kind == SLSK_KIND_METRICS) v = 2u;
    }
    return v;
}

// ---------------------------------------------------------------- the file

size_t skb_write(const skb_t *s, uint8_t **out) {
    *out = NULL;
    uint32_t off = sizeof(slsk_header_t) + (uint32_t)s->entry_count * sizeof(slsk_entry_t);
    uint32_t *at = calloc((size_t)(s->entry_count ? s->entry_count : 1), sizeof(uint32_t));
    if (!at) return 0;
    for (int i = 0; i < s->entry_count; i++) {
        off = (off + 15u) & ~15u;   // rows start 16-byte aligned in memory
        at[i] = off;
        off += s->entries[i].e.size;
    }
    uint8_t *buf = calloc(off ? off : 1u, 1);
    if (!buf) {
        free(at);
        return 0;
    }
    slsk_header_t h = { SLSK_MAGIC, skb_version(s), (uint32_t)s->entry_count, off };
    memcpy(buf, &h, sizeof(h));
    for (int i = 0; i < s->entry_count; i++) {
        slsk_entry_t e = s->entries[i].e;
        e.offset = at[i];
        memcpy(buf + sizeof(h) + (size_t)i * sizeof(e), &e, sizeof(e));
        memcpy(buf + at[i], s->entries[i].data, e.size);
    }
    free(at);
    *out = buf;
    return off;
}
