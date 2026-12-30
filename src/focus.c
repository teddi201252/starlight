// The ring of the controller's cross: see focus.h.
#include "focus.h"

#include "starlight_internal.h"
#include "guide.h"
#include "osk.h"
#include "artemis.h"
#include "ask_open.h"
#include "pick.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SL_RING_CORE 3.0f    // the ring's line, px
#define SL_RING_GLOW 9.0f    // the glow past it, px
#define SL_RING_MARGIN 12u   // around the ring: what its drawing touches

static uint8_t g_shown;
static sl_focus_item_t g_cur;            // the piece with the ring
// What the ring covers, saved before it is drawn and put back at the next
// frame's start (as the software pointer's: focus.h).
static int32_t g_rx, g_ry;
static uint32_t g_rw, g_rh;
static uint8_t g_drawn;
static uint32_t *g_saved;
static size_t g_saved_cap;

static const char *const k_src_names[] = {
    "?", "dock", "fin", "app manager", "category", "menu", "bar", "system menu", "dialog", "desktop", "window",
    "guide", "keyboard", "app search", "hub", "notification", "widget",
};

static int sl_focus_collect(sl_ctx_t *ctx, sl_focus_list_t *l) {
    l->n = 0u;
    if (sl_ask_open_focus_items(ctx, l)) return 1;  // "Open it?", alone
    if (sl_pick_focus_items(ctx, l)) return 1;      // "Choose a folder", alone
    if (sl_guide_focus_items(ctx, l)) return 1;     // the Guide panel, alone
    l->n = 0u;
    if (sl_osk_focus_items(ctx, l)) return 1;       // the keyboard on the screen, alone
    l->n = 0u;
    if (sl_sysmenu_focus_items(ctx, l)) return 1;   // its dialog or its menu, alone
    l->n = 0u;
    if (sl_hub_focus_items(ctx, l)) return 1;       // Artemis, alone
    l->n = 0u;
    if (sl_widgets_focus_items(ctx, l)) return 1;    // the desktop being changed, or a widget's menu, alone
    l->n = 0u;
    if (sl_launcher_focus_items(ctx, l)) return 1;   // a menu or the app manager, alone
    if (sl_notify_focus_items(ctx, l)) return 1;     // the centre open
    (void)sl_sysmenu_focus_items(ctx, l);            // the logo
    sl_windows_focus_items(ctx, l);
    sl_desk_focus_items(ctx, l);
    return 0;
}

int sl_focus_modal(sl_ctx_t *ctx) {
    static sl_focus_list_t l;
    return sl_focus_collect(ctx, &l);
}

static int32_t cx_of(const sl_focus_item_t *it) { return it->x + (int32_t)(it->w / 2u); }
static int32_t cy_of(const sl_focus_item_t *it) { return it->y + (int32_t)(it->h / 2u); }

static int sl_focus_nearest(const sl_focus_list_t *l, int32_t x, int32_t y) {
    int best = -1;
    int64_t bd = 0;
    for (uint32_t i = 0u; i < l->n; i++) {
        int64_t dx = cx_of(&l->item[i]) - x, dy = cy_of(&l->item[i]) - y;
        int64_t d = dx * dx + dy * dy;
        if (best < 0 || d < bd) {
            best = (int)i;
            bd = d;
        }
    }
    return best;
}

// The next piece from `from` in direction dir (0 up, 1 down, 2 left, 3
// right): its centre past `from`'s in that direction. First the pieces in
// line with it (they overlap across: the same row going right, a wide row
// and the small tiles under it going down); else those within 45 degrees of
// the direction; else, going up or down, the nearest in that half (the
// app manager's header from its first tile); left and right nothing (the
// ring stays: right at a row's end does not drop to the next one). Among them the nearest along it, where across the
// gap between the edges counts twice; the centres across break ties.
static int64_t sl_focus_gap(int32_t a0, uint32_t aw, int32_t b0, uint32_t bw) {
    int64_t a1 = (int64_t)a0 + aw, b1 = (int64_t)b0 + bw;
    if (b0 >= a1) return b0 - a1;
    if (a0 >= b1) return a0 - b1;
    return 0;
}

static int sl_focus_step(const sl_focus_list_t *l, const sl_focus_item_t *from, uint8_t dir) {
    int32_t fx = cx_of(from), fy = cy_of(from);
    int best = -1, best_line = 0, best_far = -1;
    int64_t bs = 0, bf = 0;
    for (uint32_t i = 0u; i < l->n; i++) {
        const sl_focus_item_t *c = &l->item[i];
        if (c->id == from->id) continue;
        int64_t dx = cx_of(c) - fx, dy = cy_of(c) - fy;
        int64_t along, gap, side;
        if (dir <= 1u) {
            along = dir == 0u ? -dy : dy;
            gap = sl_focus_gap(from->x, from->w, c->x, c->w);
            side = dx;
        } else {
            along = dir == 2u ? -dx : dx;
            gap = sl_focus_gap(from->y, from->h, c->y, c->h);
            side = dy;
        }
        if (along <= 0) continue;
        if (side < 0) side = -side;
        int line = gap == 0;
        int64_t sc = (along + 2 * gap) * 64 + side;
        if (!line && side > along) {   // outside the cone: only up and down may go there, if nothing else
            if (dir <= 1u && (best_far < 0 || sc < bf)) {
                best_far = (int)i;
                bf = sc;
            }
            continue;
        }
        if (best >= 0 && best_line && !line) continue;
        if (best < 0 || (line && !best_line) || sc < bs) {
            best = (int)i;
            best_line = line;
            bs = sc;
        }
    }
    return best >= 0 ? best : best_far;
}

static void sl_focus_ring_rect(const sl_focus_item_t *it, int32_t *x, int32_t *y, uint32_t *w, uint32_t *h) {
    int32_t m = (int32_t)(it->pad + SL_RING_MARGIN);
    *x = it->x - m;
    *y = it->y - m;
    *w = it->w + 2u * (uint32_t)m;
    *h = it->h + 2u * (uint32_t)m;
}

// The rectangle cut to the screen; 0 when nothing of it is on it.
static int sl_focus_clip(const sl_ctx_t *ctx, int32_t *x, int32_t *y, uint32_t *w, uint32_t *h) {
    int32_t x0 = *x < 0 ? 0 : *x, y0 = *y < 0 ? 0 : *y;
    int32_t x1 = *x + (int32_t)*w, y1 = *y + (int32_t)*h;
    if (x1 > (int32_t)ctx->fb.width) x1 = (int32_t)ctx->fb.width;
    if (y1 > (int32_t)ctx->fb.height) y1 = (int32_t)ctx->fb.height;
    if (x1 <= x0 || y1 <= y0) return 0;
    *x = x0;
    *y = y0;
    *w = (uint32_t)(x1 - x0);
    *h = (uint32_t)(y1 - y0);
    return 1;
}

void sl_focus_frame_begin(sl_ctx_t *ctx) {
    if (!g_drawn || !ctx || !ctx->frame) return;
    g_drawn = 0u;
    for (uint32_t j = 0u; j < g_rh; j++) {
        uint32_t *row = (uint32_t *)(void *)(ctx->frame + (size_t)(g_ry + (int32_t)j) * ctx->row_stride) + g_rx;
        memcpy(row, g_saved + (size_t)j * g_rw, (size_t)g_rw * 4u);
    }
    sl_dirty_add(ctx, (uint32_t)g_rx, (uint32_t)g_ry, g_rw, g_rh);
}

void sl_focus_off(sl_ctx_t *ctx) {
    (void)ctx;
    g_shown = 0u;   // the next frame's start puts back what it covered
}

static uint32_t g_prefer;   // the piece the ring goes back to, when it is there
// The ring slides from one piece to the next (the only animation of the
// cross: design/starlight-gamepad/), 140 ms, slowing down at the end.
#define SL_RING_SLIDE_NS 140000000ull
static sl_focus_item_t g_drawn_it;   // where it was last drawn
static sl_focus_item_t g_from;       // where the slide started
static uint64_t g_slide_t0;

static uint8_t g_hold;

void sl_focus_hold(void) {
    g_hold = 1u;
}

void sl_focus_prefer(uint32_t id) {
    g_prefer = id;
}

uint32_t sl_focus_current(void) {
    return g_shown ? g_cur.id : 0u;
}

int sl_focus_shown(void) {
    return g_shown;
}

int sl_focus_input(sl_ctx_t *ctx, const uint8_t *dirs, uint32_t ndirs, int32_t *x, int32_t *y) {
    static sl_focus_list_t l;
    if (!ctx) return 0;
    if (g_slide_t0 && g_drawn) sl_dirty_add(ctx, (uint32_t)g_rx, (uint32_t)g_ry, g_rw, g_rh);   // sliding: a frame more
    g_hold = 0u;
    (void)sl_focus_collect(ctx, &l);
    if (l.n == 0u) {
        if (g_hold && g_shown) return 0;   // the app manager widening: the ring waits, then slides on
        sl_focus_off(ctx);
        return 0;
    }
    int at = -1;
    if (g_prefer) {
        for (uint32_t i = 0u; i < l.n && at < 0; i++)
            if (l.item[i].id == g_prefer) at = (int)i;
        g_prefer = 0u;
    }
    if (at >= 0) {
    } else if (g_shown) {
        for (uint32_t i = 0u; i < l.n && at < 0; i++) {
            if (l.item[i].id == g_cur.id) at = (int)i;
        }
        if (at < 0) at = sl_focus_nearest(&l, cx_of(&g_cur), cy_of(&g_cur));   // gone (a menu closed)
    } else {
        at = sl_focus_nearest(&l, (int32_t)ctx->cursor_x, (int32_t)ctx->cursor_y);
    }
    for (uint32_t k = 0u; k < ndirs && at >= 0; k++) {
        // on a slider (the panel's volume) left and right change it
        if (dirs[k] >= 2u && sl_guide_adjust(ctx, l.item[at].id, dirs[k] == 3u ? 5 : -5)) continue;
        int next = sl_focus_step(&l, &l.item[at], dirs[k]);
        if (next >= 0) at = next;
    }
    if (at < 0) return 0;
    const sl_focus_item_t *it = &l.item[at];
    if (!g_shown || it->id != g_cur.id) {
        uint32_t src = it->id >> 16;
        printf("starlight: pad: ring on %s %u\n", src < sizeof(k_src_names) / sizeof(k_src_names[0]) ? k_src_names[src] : "?",
               (unsigned)(it->id & 0xFFFFu));
    }
    if (g_shown && it->id != g_cur.id) {   // a slide from where it is drawn now
        g_from = g_drawn_it;
        g_slide_t0 = peos_time_ns();
    }
    g_cur = *it;
    g_shown = 1u;
    *x = cx_of(it);
    *y = cy_of(it);
    return (uint32_t)*x != ctx->cursor_x || (uint32_t)*y != ctx->cursor_y;
}

// --- drawing -------------------------------------------------------------------

static float sl_focus_abs(float v) { return v < 0.0f ? -v : v; }

static float sl_focus_sqrt(float v) {
    if (v <= 0.0f) return 0.0f;
    float r = v > 1.0f ? v : 1.0f;
    for (int i = 0; i < 12; i++) r = 0.5f * (r + v / r);
    return r;
}

// The distance from (px, py) to the edge of the rounded rectangle centred
// at (cx, cy), half sizes hx, hy, radius r: < 0 inside.
static float sl_focus_sdf(float px, float py, float cx, float cy, float hx, float hy, float r) {
    float qx = sl_focus_abs(px - cx) - (hx - r), qy = sl_focus_abs(py - cy) - (hy - r);
    float ox = qx > 0.0f ? qx : 0.0f, oy = qy > 0.0f ? qy : 0.0f;
    float in = qx > qy ? qx : qy;
    return sl_focus_sqrt(ox * ox + oy * oy) + (in < 0.0f ? in : 0.0f) - r;
}

static int32_t sl_focus_lerp(int32_t a, int32_t b, float t) {
    return a + (int32_t)((float)(b - a) * t + (b >= a ? 0.5f : -0.5f));
}

void sl_focus_render(sl_ctx_t *ctx) {
    if (!g_shown || !ctx || !ctx->frame || ctx->bytespp != 4u) return;
    sl_focus_item_t slide = g_cur;
    if (g_slide_t0) {
        uint64_t now = peos_time_ns();
        if (now - g_slide_t0 >= SL_RING_SLIDE_NS) {
            g_slide_t0 = 0u;
        } else {
            float t = (float)(now - g_slide_t0) / (float)SL_RING_SLIDE_NS;
            t = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);   // ease out
            slide.x = sl_focus_lerp(g_from.x, g_cur.x, t);
            slide.y = sl_focus_lerp(g_from.y, g_cur.y, t);
            slide.w = (uint32_t)sl_focus_lerp((int32_t)g_from.w, (int32_t)g_cur.w, t);
            slide.h = (uint32_t)sl_focus_lerp((int32_t)g_from.h, (int32_t)g_cur.h, t);
            slide.r = (uint32_t)sl_focus_lerp((int32_t)g_from.r, (int32_t)g_cur.r, t);
            slide.pad = (uint32_t)sl_focus_lerp((int32_t)g_from.pad, (int32_t)g_cur.pad, t);
            sl_wake_at(now + 16000000ull);   // the next step
        }
    }
    g_drawn_it = slide;
    const sl_focus_item_t *it = &slide;
    int32_t rx, ry;
    uint32_t rw, rh;
    sl_focus_ring_rect(it, &rx, &ry, &rw, &rh);
    int32_t sx = rx, sy = ry;
    uint32_t sw = rw, sh = rh;
    if (!sl_focus_clip(ctx, &sx, &sy, &sw, &sh)) return;
    size_t need = (size_t)sw * sh;
    if (need > g_saved_cap) {
        uint32_t *n = (uint32_t *)realloc(g_saved, need * 4u);
        if (!n) return;
        g_saved = n;
        g_saved_cap = need;
    }
    for (uint32_t j = 0u; j < sh; j++) {
        const uint32_t *row = (const uint32_t *)(const void *)(ctx->frame + (size_t)(sy + (int32_t)j) * ctx->row_stride) + sx;
        memcpy(g_saved + (size_t)j * sw, row, (size_t)sw * 4u);
    }
    // The ring's line runs at `pad` from the piece: its rounded rectangle.
    float hx = (float)it->w / 2.0f + (float)it->pad, hy = (float)it->h / 2.0f + (float)it->pad;
    float rad = (float)(it->r + it->pad);
    if (rad > hx) rad = hx;
    if (rad > hy) rad = hy;
    float cx = (float)it->x + (float)it->w / 2.0f, cy = (float)it->y + (float)it->h / 2.0f;
    int32_t x0 = rx < 0 ? 0 : rx, y0 = ry < 0 ? 0 : ry;
    int32_t x1 = rx + (int32_t)rw, y1 = ry + (int32_t)rh;
    if (x1 > (int32_t)ctx->fb.width) x1 = (int32_t)ctx->fb.width;
    if (y1 > (int32_t)ctx->fb.height) y1 = (int32_t)ctx->fb.height;
    // The accent: the theme's neon (59D0FF), its glow fainter
    const uint32_t cr = 0x59u, cg = 0xD0u, cb = 0xFFu;
    const float half = SL_RING_CORE / 2.0f;
    for (int32_t y = y0; y < y1; y++) {
        uint32_t *row = (uint32_t *)(void *)(ctx->frame + (size_t)y * ctx->row_stride);
        for (int32_t x = x0; x < x1; x++) {
            float d = sl_focus_sdf((float)x + 0.5f, (float)y + 0.5f, cx, cy, hx, hy, rad);
            float ad = sl_focus_abs(d);
            float a;
            if (ad <= half + 0.5f) {
                a = ad <= half - 0.5f ? 1.0f : half + 0.5f - ad;   // the line, its edges smoothed
            } else if (d > 0.0f && d < half + SL_RING_GLOW) {
                float t = 1.0f - (d - half) / SL_RING_GLOW;          // the glow outside, fading
                a = 0.32f * t * t;
            } else {
                continue;
            }
            uint32_t ia = (uint32_t)(a * 256.0f);
            if (ia > 256u) ia = 256u;
            uint32_t p = row[x];
            uint32_t pb = p & 0xFFu, pg = (p >> 8) & 0xFFu, pr = (p >> 16) & 0xFFu;
            pb = (pb * (256u - ia) + cb * ia) >> 8;
            pg = (pg * (256u - ia) + cg * ia) >> 8;
            pr = (pr * (256u - ia) + cr * ia) >> 8;
            row[x] = (p & 0xFF000000u) | (pr << 16) | (pg << 8) | pb;
        }
    }
    g_rx = sx;
    g_ry = sy;
    g_rw = sw;
    g_rh = sh;
    g_drawn = 1u;
    sl_dirty_add(ctx, (uint32_t)sx, (uint32_t)sy, sw, sh);   // presented with the frame
}
