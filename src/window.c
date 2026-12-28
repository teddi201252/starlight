#include "window.h"

#include "starlight_internal.h"
#include "app_host.h"
#include "ui_sdk.h"
#include "perf_stats.h"
#include "capture.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SL_FPS_BOOST_FOCUSED 60u
#define SL_FPS_BOOST_UNFOCUSED 24u
#define SL_ACTIVITY_BOOST_NS 300000000ull
#define SL_ACTIVITY_IDLE_NS 2500000000ull

// Colours of the frame: the runtime theme (day or night).
#define SL_WIN_RGB(tok) sl_ui_runtime_color(tok)->r, sl_ui_runtime_color(tok)->g, sl_ui_runtime_color(tok)->b
#define SL_WIN_INK SL_WIN_RGB(SL_UI_COLOR_TEXT_PRIMARY)
#define SL_WIN_MUTED SL_WIN_RGB(SL_UI_COLOR_TEXT_SECONDARY)
#define SL_WIN_DOT_OFF SL_WIN_RGB(SL_UI_COLOR_BORDER)

// The frame's measures: the Soft UI ones until the skin's are read.
sl_win_metrics_t g_sl_win = {
    .radius = 32u, .bar = 40u, .pad_x = 22u, .pad_top = 18u, .pad_bottom = 22u, .body_gap = 18u,
    .btn = 28u, .btn_gap = 10u, .btn_h = 28u, .btn_x = 22u, .title_x = 22u, .resize_in = 8u, .resize_out = 6u, .resize_corner = 26u, .bar_x = 0u, .buttons_right = 0u, .title_left = 0u,
    .inactive = SL_WIN_INACTIVE_DOT, .accent_dot = 1u, .btn_round = 1u, .nbtn = 3u,
    .order = { SL_WIN_BTN_CLOSE, SL_WIN_BTN_MIN, SL_WIN_BTN_MAX }, .inset = 10u, .see_through = 0u,
    .lay = { .nside = { 3u, 1u }, .side = { { SL_WIN_BTN_CLOSE, SL_WIN_BTN_MIN, SL_WIN_BTN_MAX }, { SL_WIN_ITEM_DOT } },
             .title_mid = 1u, .nbtn = 3u, .btn = { SL_WIN_BTN_CLOSE, SL_WIN_BTN_MIN, SL_WIN_BTN_MAX } },
};

// Skin entries the frame uses, looked up once.
static struct {
    uint8_t ready;
    const slsk_entry_t *body_active, *body_inactive;
    const slsk_entry_t *btn, *btn_down;
    const slsk_entry_t *close, *close_down;          // "win-btn-close", if the skin has one
    const slsk_entry_t *over_active, *over_inactive; // "window-over": drawn over the app, its corners only
    uint8_t ink[3][3];                               // the glyphs' colours (control win-glyph...)
    const slsk_entry_t *bar_active, *bar_inactive;   // "titlebar", if the skin has one
    uint32_t theme_version;          // the sprites below are this theme's
    const slsk_entry_t *glyph[3], *dot;
    const slsk_font_t *title_active, *title_inactive;
} g_frame;

// A number of the skin's "metrics window", kept in [lo, hi].
static uint32_t win_metric(const sl_skin_t *s, const char *key, uint32_t def, uint32_t lo, uint32_t hi) {
    int32_t v = sl_skin_metric_int(s, "window", key, (int32_t)def);
    if (v < (int32_t)lo) v = (int32_t)lo;
    if (v > (int32_t)hi) v = (int32_t)hi;
    return (uint32_t)v;
}

static uint8_t win_word(const sl_skin_t *s, const char *key, const char *yes, const char *no, uint8_t def) {
    const char *w = sl_skin_metric_word(s, "window", key, NULL);
    if (!w) return def;
    if (!strcmp(w, yes)) return 1u;
    if (!strcmp(w, no)) return 0u;
    return def;
}

// The alpha of the body sprite at a point of a window of w x h (its nine
// slices stretched, its shadow margins around).
static uint8_t body_alpha(const sl_skin_t *s, const slsk_entry_t *e, uint32_t w, uint32_t h, int64_t x, int64_t y) {
    int64_t tw = (int64_t)w + e->pad_l + e->pad_r, th = (int64_t)h + e->pad_t + e->pad_b;
    int64_t dx = x + e->pad_l, dy = y + e->pad_t;
    if (dx < 0 || dy < 0 || dx >= tw || dy >= th) return 0u;
    int64_t sx = dx, sy = dy;
    if (e->slice_l || e->slice_r) {
        if (dx >= e->slice_l && dx < tw - e->slice_r) sx = e->slice_l + (e->width - e->slice_l - e->slice_r) / 2;
        else if (dx >= tw - e->slice_r) sx = e->width - (tw - dx);
    }
    if (e->slice_t || e->slice_b) {
        if (dy >= e->slice_t && dy < th - e->slice_b) sy = e->slice_t + (e->height - e->slice_t - e->slice_b) / 2;
        else if (dy >= th - e->slice_b) sy = e->height - (th - dy);
    }
    if (sx < 0 || sy < 0 || sx >= e->width || sy >= e->height) return 0u;
    if (e->kind == SLSK_KIND_OPAQUE) return 255u;
    return sl_skin_data(s, e)[((size_t)sy * e->width + (size_t)sx) * 4u + 3u];
}

// The measures of the skin's "metrics window", and from the body sprite the
// inset inside which the window is opaque (or that it is see-through).
static void sl_window_metrics_read(const sl_skin_t *s) {
    sl_win_metrics_t m = g_sl_win;
    m.radius = win_metric(s, "radius", 32u, 0u, 128u);
    m.bar = win_metric(s, "bar", 40u, 16u, 160u);
    m.pad_x = win_metric(s, "pad_x", 22u, 0u, 96u);
    m.pad_top = win_metric(s, "pad_top", 18u, 0u, 96u);
    m.pad_bottom = win_metric(s, "pad_bottom", 22u, 0u, 96u);
    m.body_gap = win_metric(s, "body_gap", 18u, 0u, 96u);
    m.btn = win_metric(s, "btn", 28u, 8u, 96u);
    if (m.btn > m.bar) m.btn = m.bar;
    m.btn_gap = win_metric(s, "btn_gap", 10u, 0u, 64u);
    m.bar_x = win_metric(s, "bar_x", 0u, 0u, 96u);
    m.buttons_right = win_word(s, "buttons", "right", "left", 0u);
    m.title_left = win_word(s, "title", "left", "center", 0u);
    m.accent_dot = win_word(s, "accent_dot", "yes", "no", 1u);
    m.btn_round = win_word(s, "btn_shape", "circle", "box", 1u);
    // a box may be lower than it is wide (btn_h); a circle is as tall as wide
    m.btn_h = m.btn_round ? m.btn : win_metric(s, "btn_h", m.btn, 8u, 96u);
    if (m.btn_h > m.bar) m.btn_h = m.bar;
    // the buttons and a title beside the edge further in than the body (room
    // for the frame's own drawing, Acciaio's screws)
    m.btn_x = win_metric(s, "btn_x", m.pad_x, 0u, 96u);
    m.title_x = win_metric(s, "title_x", m.pad_x, 0u, 96u);
    m.title_caps = win_word(s, "title_caps", "yes", "no", 0u);
    m.title_track = win_metric(s, "title_track", 0u, 0u, 8u);
    // the band that resizes (phase 17): resize= inside the frame, resize_out=
    // outside it, resize_corner= along a side from a corner
    m.resize_in = win_metric(s, "resize", 8u, 1u, 32u);
    m.resize_out = win_metric(s, "resize_out", 6u, 0u, 32u);
    m.resize_corner = win_metric(s, "resize_corner", 26u, 4u, 96u);
    const char *in = sl_skin_metric_word(s, "window", "inactive", "dot");
    m.inactive = !strcmp(in, "buttons") ? SL_WIN_INACTIVE_BUTTONS
                 : !strcmp(in, "none")  ? SL_WIN_INACTIVE_NONE
                                        : SL_WIN_INACTIVE_DOT;
    // the buttons: close,min,max in the skin's order, the ones it names
    const char *order = sl_skin_metric_word(s, "window", "order", "close,min,max");
    m.nbtn = 0u;
    for (const char *p = order; *p && m.nbtn < 3u;) {
        int b = !strncmp(p, "close", 5) ? SL_WIN_BTN_CLOSE
                : !strncmp(p, "min", 3) ? SL_WIN_BTN_MIN
                : !strncmp(p, "max", 3) ? SL_WIN_BTN_MAX
                                        : SL_WIN_BTN_NONE;
        int dup = 0;
        for (uint8_t i = 0u; i < m.nbtn; i++) dup |= m.order[i] == b;
        if (b != SL_WIN_BTN_NONE && !dup) m.order[m.nbtn++] = (int8_t)b;
        const char *c = strchr(p, ',');
        if (!c) break;
        p = c + 1;
    }
    // the bar from left to right: the skin's layout=, else from the keys above
    const char *lw = sl_skin_metric_word(s, "window", "layout", NULL);
    const char *why = NULL;
    if (!lw || !sl_bar_layout_parse(lw, &m.lay, &why)) {
        if (lw) printf("starlight: window layout=%s: %s; the bar as the other keys say\n", lw, why);
        sl_bar_layout_keys(&m.lay, m.buttons_right, m.title_left, m.accent_dot, m.order, m.nbtn);
    }
    // the buttons there are, for the loops that draw and hit them
    m.nbtn = m.lay.nbtn;
    for (uint8_t i = 0u; i < m.nbtn; i++) m.order[i] = m.lay.btn[i];
    // Where the body is opaque: on a window of a good size, from the middle
    // of each side inwards until the alpha is full, then the same inset
    // grown until its corners are full too (the rounded corners). None at
    // all: see-through.
    m.see_through = 0u;
    m.inset = 10u;
    const slsk_entry_t *e = g_frame.body_active;
    if (e) {
        const uint32_t W = 600u, H = 400u;
        uint32_t inset = 0u;
        uint8_t mid = body_alpha(s, e, W, H, W / 2u, H / 2u);
        if (mid < 255u) {
            m.see_through = 1u;
            // the inside: where the shape is, for the title bar and the app
            while (inset < 48u && body_alpha(s, e, W, H, W / 2u, inset) == 0u) inset++;
        } else {
            for (uint32_t side = 0u; side < 4u; side++) {
                uint32_t i = 0u;
                while (i < 96u) {
                    int64_t x = side == 0u ? (int64_t)i : side == 1u ? (int64_t)W - 1 - i : W / 2u;
                    int64_t y = side == 2u ? (int64_t)i : side == 3u ? (int64_t)H - 1 - i : H / 2u;
                    if (body_alpha(s, e, W, H, x, y) == 255u) break;
                    i++;
                }
                if (i > inset) inset = i;
            }
            while (inset < 96u && (body_alpha(s, e, W, H, inset, inset) < 255u ||
                                   body_alpha(s, e, W, H, W - 1u - inset, inset) < 255u ||
                                   body_alpha(s, e, W, H, inset, H - 1u - inset) < 255u ||
                                   body_alpha(s, e, W, H, W - 1u - inset, H - 1u - inset) < 255u))
                inset++;
        }
        // never past the body, which is drawn inside it, nor below the title
        // bar. Past the bar's top it may go: the body sprite then carries
        // the top of the bar (a frame whose bar starts at its edge, with
        // corners cut further in than that, as Acciaio's).
        uint32_t room = m.pad_x < m.pad_bottom ? m.pad_x : m.pad_bottom;
        if (m.pad_top + m.bar < room) room = m.pad_top + m.bar;
        m.inset = inset < room ? inset : room;
    }
    g_sl_win = m;
}

static int sl_window_frame_ready(sl_ctx_t *ctx) {
    if (g_frame.ready && g_frame.theme_version == sl_ui_runtime_version()) return g_frame.ready == 1u;
    g_frame.ready = 2u;
    g_frame.theme_version = sl_ui_runtime_version();
    if (!ctx->skin_loaded) return 0;
    const sl_skin_t *s = &ctx->skin;
    uint8_t night = sl_ui_runtime_night();
    // the title's fonts: the skin's own for titles (win-title, win-title-flat),
    // else the interface's
    const slsk_entry_t *ta = sl_skin_find(s, "win-title");
    const slsk_entry_t *ti = sl_skin_find(s, "win-title-flat");
    if (!ta) ta = sl_skin_find(s, "ui-16-mid");
    if (!ti) ti = ta != sl_skin_find(s, "ui-16-mid") ? ta : sl_skin_find(s, "ui-16");
    g_frame.body_active = sl_skin_find(s, night ? "window-n-a" : "window-a");
    g_frame.body_inactive = sl_skin_find(s, night ? "window-flat-n-a" : "window-flat-a");
    g_frame.btn = sl_skin_find(s, night ? "win-btn-n-a" : "win-btn-a");
    g_frame.btn_down = sl_skin_find(s, night ? "win-btn-down-n-a" : "win-btn-down-a");
    g_frame.bar_active = sl_skin_find(s, night ? "titlebar-n-a" : "titlebar-a");
    g_frame.bar_inactive = sl_skin_find(s, night ? "titlebar-flat-n-a" : "titlebar-flat-a");
    if (!g_frame.bar_inactive) g_frame.bar_inactive = g_frame.bar_active;
    // what the frame draws over the app, in its corners (phase 17: Acciaio's
    // screws at the bottom, its cut corners' edge where the body meets them)
    g_frame.over_active = sl_skin_find(s, night ? "window-over-n-a" : "window-over-a");
    if (!g_frame.over_active && night) g_frame.over_active = sl_skin_find(s, "window-over-a");
    g_frame.over_inactive = sl_skin_find(s, night ? "window-over-flat-n-a" : "window-over-flat-a");
    if (!g_frame.over_inactive && night) g_frame.over_inactive = sl_skin_find(s, "window-over-flat-a");
    if (!g_frame.over_inactive) g_frame.over_inactive = g_frame.over_active;
    g_frame.close = sl_skin_find(s, night ? "win-btn-close-n-a" : "win-btn-close-a");
    g_frame.close_down = sl_skin_find(s, night ? "win-btn-close-down-n-a" : "win-btn-close-down-a");
    if (!g_frame.close_down) g_frame.close_down = g_frame.close;
    // The glyphs' colours: the theme's ink, or the skin's (control win-glyph,
    // win-glyph-close: a white cross on a red button).
    static const char *const ink_names[3] = { "win-glyph-close", "win-glyph-min", "win-glyph-max" };
    sl_surf_style_t ink = { 0 };
    const sl_ui_color_t *tp = sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY);
    ink.fill_r = tp->r, ink.fill_g = tp->g, ink.fill_b = tp->b;
    sl_skin_style("win-glyph", &ink);
    for (int b = 0; b < 3; b++) {
        sl_surf_style_t one = ink;
        sl_skin_style(ink_names[b], &one);
        g_frame.ink[b][0] = one.fill_r, g_frame.ink[b][1] = one.fill_g, g_frame.ink[b][2] = one.fill_b;
    }
    g_frame.glyph[SL_WIN_BTN_CLOSE] = sl_skin_find(s, "win-close");
    g_frame.glyph[SL_WIN_BTN_MIN] = sl_skin_find(s, "win-min");
    g_frame.glyph[SL_WIN_BTN_MAX] = sl_skin_find(s, "win-max");
    g_frame.dot = sl_skin_find(s, "dot-12");
    if (!ta || !ti || !g_frame.body_active || !g_frame.body_inactive || !g_frame.btn || !g_frame.btn_down ||
        !g_frame.glyph[0] || !g_frame.glyph[1] || !g_frame.glyph[2] || !g_frame.dot) {
        peos_puts("starlight: skin lacks the window frame, plain frames\n");
        return 0;
    }
    g_frame.title_active = sl_skin_font(s, ta);
    g_frame.title_inactive = sl_skin_font(s, ti);
    sl_window_metrics_read(s);
    g_frame.ready = 1u;
    return 1;
}

void sl_window_metrics_load(sl_ctx_t *ctx) {
    if (ctx) (void)sl_window_frame_ready(ctx);
}

// ------------------------------------------------------------------ geometry

// The body and the pearl around it, up to the title bar: the clip of an app,
// its controls' shadows included. It stays inside the opaque window.
void sl_window_paint_rect(const sl_window_t *win, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    uint32_t top = SL_WIN_PAD_TOP + SL_WIN_BAR_H;
    *x = *y = *w = *h = 0u;
    if (win && (win->fullscreen || win->widget)) {   // all of it is the app's
        *x = win->x;
        *y = win->y;
        *w = win->width;
        *h = win->height;
        return;
    }
    if (!win || win->width <= 2u * SL_WIN_OPAQUE_INSET || win->height <= top + SL_WIN_OPAQUE_INSET) return;
    *x = win->x + SL_WIN_OPAQUE_INSET;
    *y = win->y + top;
    *w = win->width - 2u * SL_WIN_OPAQUE_INSET;
    *h = win->height - top - SL_WIN_OPAQUE_INSET;
}

void sl_window_body_rect(const sl_window_t *win, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    uint32_t bx = 0u, by = 0u, bw = 0u, bh = 0u;
    if (win && win->fullscreen) {   // the whole window, which is the whole screen
        bx = win->x;
        by = win->y;
        bw = win->width;
        bh = win->height;
    } else if (win && win->widget) {   // its card, less the margin
        uint32_t m = win->widget;
        if (win->width > 2u * m && win->height > 2u * m) {
            bx = win->x + m;
            by = win->y + m;
            bw = win->width - 2u * m;
            bh = win->height - 2u * m;
        }
    } else if (win && win->width > 2u * SL_WIN_PAD_X && win->height > SL_WIN_BODY_TOP + SL_WIN_PAD_BOTTOM) {
        bx = win->x + SL_WIN_PAD_X;
        by = win->y + SL_WIN_BODY_TOP;
        bw = win->width - 2u * SL_WIN_PAD_X;
        bh = win->height - SL_WIN_BODY_TOP - SL_WIN_PAD_BOTTOM;
    }
    if (x) *x = bx;
    if (y) *y = by;
    if (w) *w = bw;
    if (h) *h = bh;
}

// The opaque inside, cached between redraws.
static sl_win_rect_t sl_window_inner_rect(const sl_window_t *win) {
    if (win->fullscreen) return (sl_win_rect_t){ (int32_t)win->x, (int32_t)win->y, win->width, win->height };
    sl_win_rect_t r = { (int32_t)(win->x + SL_WIN_OPAQUE_INSET), (int32_t)(win->y + SL_WIN_OPAQUE_INSET), 0u, 0u };
    if (win->width > 2u * SL_WIN_OPAQUE_INSET) r.w = win->width - 2u * SL_WIN_OPAQUE_INSET;
    if (win->height > 2u * SL_WIN_OPAQUE_INSET) r.h = win->height - 2u * SL_WIN_OPAQUE_INSET;
    return r;
}

sl_win_rect_t sl_window_inside(const sl_window_t *win) { return sl_window_inner_rect(win); }

static const slsk_entry_t *sl_window_body_sprite(const sl_window_t *win) {
    if (g_frame.ready != 1u) return NULL;
    return win->focused ? g_frame.body_active : g_frame.body_inactive;
}

sl_win_rect_t sl_window_outer_rect(const sl_window_t *win) {
    sl_win_rect_t r = { 0, 0, 0u, 0u };
    if (!win || win->width == 0u || win->height == 0u) return r;
    if (win->fullscreen) return (sl_win_rect_t){ (int32_t)win->x, (int32_t)win->y, win->width, win->height };   // no shadow
    // The larger of the two shadows, so that a focus change is covered too.
    uint32_t pl = 0u, pt = 0u, pr = 0u, pb = 0u;
    for (int i = 0; i < 2 && g_frame.ready == 1u; i++) {
        const slsk_entry_t *e = i ? g_frame.body_inactive : g_frame.body_active;
        if (e->pad_l > pl) pl = e->pad_l;
        if (e->pad_t > pt) pt = e->pad_t;
        if (e->pad_r > pr) pr = e->pad_r;
        if (e->pad_b > pb) pb = e->pad_b;
    }
    r.x = (int32_t)win->x - (int32_t)pl;
    r.y = (int32_t)win->y - (int32_t)pt;
    r.w = win->width + pl + pr;
    r.h = win->height + pt + pb;
    return r;
}

static void sl_dirty_add_signed(const sl_ctx_t *ctx, int64_t x, int64_t y, int64_t w, int64_t h) {
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (w <= 0 || h <= 0) return;
    sl_dirty_add(ctx, (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h);
}

void sl_window_dirty_all(const sl_ctx_t *ctx, const sl_window_t *win) {
    if (!ctx || !win) return;
    sl_win_rect_t r = sl_window_outer_rect(win);
    sl_dirty_add_signed(ctx, r.x, r.y, r.w, r.h);
}

void sl_window_dirty_inside(const sl_ctx_t *ctx, const sl_window_t *win) {
    if (!ctx || !win) return;
    sl_win_rect_t r = sl_window_inner_rect(win);
    sl_dirty_add_signed(ctx, r.x, r.y, r.w, r.h);
}

void sl_window_dirty_body(const sl_ctx_t *ctx, sl_window_t *win) {
    if (win) win->content_pending = 1u;   // the body changed: drawn again
    uint32_t x, y, w, h;
    sl_window_body_rect(win, &x, &y, &w, &h);
    if (w && h) sl_dirty_add(ctx, x, y, w, h);
}

// Where the bar's items are (render/win_bar.c), on a window this wide.
typedef sl_bar_place_t sl_win_bar_t;
static void sl_window_bar(uint32_t W, sl_win_bar_t *b) {
    sl_bar_sizes_t z = { SL_WIN_PAD_X, SL_WIN_BTN, SL_WIN_BTN_GAP, g_sl_win.btn_x, g_sl_win.title_x };
    sl_bar_place(&g_sl_win.lay, &z, W, b);
}

void sl_window_button_rect(const sl_window_t *win, int button, uint32_t *x, uint32_t *y) {
    sl_win_bar_t b;
    sl_window_bar(win->width, &b);
    // a button the skin does not have is never drawn nor hit (sl_window_button_at)
    int32_t bx = (button >= 0 && button <= SL_WIN_BTN_MAX && b.on[button]) ? b.x[button] : 0;
    *x = (uint32_t)((int32_t)win->x + bx);
    *y = win->y + SL_WIN_PAD_TOP + (SL_WIN_BAR_H - SL_WIN_BTN_H) / 2u;
}

// Maximize is off on a window of a fixed size (drawn faded, not pressed).
static int sl_window_button_off(const sl_window_t *win, int b) {
    return b == SL_WIN_BTN_MAX && !win->resizable && !win->maximized;
}

int sl_window_button_at(const sl_window_t *win, uint32_t x, uint32_t y) {
    if (!win || win->fullscreen) return SL_WIN_BTN_NONE;
    // a window not in front shows dots or nothing; with the skin's
    // "inactive=buttons" its buttons are there and work
    if (!win->focused && g_sl_win.inactive != SL_WIN_INACTIVE_BUTTONS) return SL_WIN_BTN_NONE;
    for (uint8_t i = 0u; i < g_sl_win.nbtn; i++) {
        int b = g_sl_win.order[i];
        if (sl_window_button_off(win, b)) continue;
        uint32_t bx, by;
        sl_window_button_rect(win, b, &bx, &by);
        if (!g_sl_win.btn_round) {   // a box
            if (x >= bx && y >= by && x < bx + SL_WIN_BTN && y < by + SL_WIN_BTN_H) return b;
            continue;
        }
        // A circle: the corners of its box are not the button.
        int64_t dx = (int64_t)x * 2 + 1 - ((int64_t)bx * 2 + SL_WIN_BTN);
        int64_t dy = (int64_t)y * 2 + 1 - ((int64_t)by * 2 + SL_WIN_BTN);
        if (dx * dx + dy * dy <= (int64_t)SL_WIN_BTN * SL_WIN_BTN) return b;
    }
    return SL_WIN_BTN_NONE;
}

// -------------------------------------------------------------------- cache

static int sl_window_ensure_surface(sl_window_t *win, uint32_t w, uint32_t h) {
    if (!win || !win->ctx || w == 0u || h == 0u) return 0;
    uint32_t stride = w * win->ctx->bytespp;
    if (win->client_surface && win->client_width == w && win->client_height == h && win->client_stride == stride) {
        return 1;
    }
    size_t need = (size_t)stride * h;
    if (!win->client_surface || need > win->client_cap) {   // while resizing, grown once and reused
        // Not realloc: the old pixels would be copied, and the cache of a
        // window that changed size is drawn again anyway.
        free(win->client_surface);
        win->client_cap = 0u;
        uint8_t *buf = (uint8_t *)malloc(need + need / 4u);
        win->client_surface = buf;
        if (!buf) return 0;
        win->client_surface = buf;
        win->client_cap = need + need / 4u;
    }
    win->client_width = w;
    win->client_height = h;
    win->client_stride = stride;
    return 1;
}

// Copy between the frame and the cache over (rect ∩ inner ∩ screen).
// to_cache: frame -> cache, else cache -> frame.
static int sl_window_cache_copy(sl_window_t *win, int64_t rx, int64_t ry, int64_t rw, int64_t rh, int to_cache) {
    sl_ctx_t *ctx = win->ctx;
    if (!ctx || !ctx->frame) return 0;
    sl_win_rect_t in = sl_window_inner_rect(win);
    if (to_cache && !sl_window_ensure_surface(win, in.w, in.h)) return 0;
    if (!win->client_surface || win->client_width != in.w || win->client_height != in.h) return 0;

    int64_t x0 = rx > in.x ? rx : in.x;
    int64_t y0 = ry > in.y ? ry : in.y;
    int64_t x1 = rx + rw < (int64_t)in.x + in.w ? rx + rw : (int64_t)in.x + in.w;
    int64_t y1 = ry + rh < (int64_t)in.y + in.h ? ry + rh : (int64_t)in.y + in.h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int64_t)ctx->fb.width) x1 = ctx->fb.width;
    if (y1 > (int64_t)ctx->fb.height) y1 = ctx->fb.height;
    if (x1 <= x0 || y1 <= y0) return 1;

    size_t bytes = (size_t)(x1 - x0) * ctx->bytespp;
    for (int64_t yy = y0; yy < y1; yy++) {
        uint8_t *f = ctx->frame + (size_t)yy * ctx->row_stride + (size_t)x0 * ctx->bytespp;
        uint8_t *c = win->client_surface + (size_t)(yy - in.y) * win->client_stride +
                     (size_t)(x0 - in.x) * ctx->bytespp;
        if (to_cache) memcpy(c, f, bytes);
        else memcpy(f, c, bytes);
    }
    // What the cache holds anew: a capture of this window copies it (capture.c).
    if (to_cache) sl_capture_window_drawn(win, (uint32_t)(x0 - in.x), (uint32_t)(y0 - in.y), (uint32_t)(x1 - x0), (uint32_t)(y1 - y0));
    return 1;
}

static void sl_window_draw_inside(sl_window_t *win);

// --check-damage: a window drawn in part must have in its cache what it
// would have drawn whole. The frame's own check cannot tell (it composes
// from the same cache), so the inside is drawn whole once more, on a copy
// of the frame, and compared with the cache.
static void sl_window_check_part(sl_window_t *win) {
    static uint8_t *copy;
    static size_t copy_bytes;
    static uint64_t parts, bad_parts, last_log_ns;
    sl_ctx_t *ctx = win->ctx;
    size_t bytes = ctx->row_stride * ctx->fb.height;
    if (!copy || copy_bytes != bytes) {
        free(copy);
        copy = (uint8_t *)malloc(bytes);
        copy_bytes = copy ? bytes : 0u;
        if (!copy) return;
    }
    memcpy(copy, ctx->frame, bytes);
    uint8_t *frame = ctx->frame;
    ctx->frame = copy;
    sl_window_draw_inside(win);
    ctx->frame = frame;

    sl_win_rect_t in = sl_window_inner_rect(win);
    int64_t x0 = in.x < 0 ? 0 : in.x, y0 = in.y < 0 ? 0 : in.y;
    int64_t x1 = (int64_t)in.x + in.w, y1 = (int64_t)in.y + in.h;
    if (x1 > (int64_t)ctx->fb.width) x1 = ctx->fb.width;
    if (y1 > (int64_t)ctx->fb.height) y1 = ctx->fb.height;
    // The app's own pixels are its to say (PIXELS_DAMAGE) and change under
    // it: drawn now they may be newer than the part. Not compared.
    int32_t vx = 0, vy = 0;
    uint32_t vw = 0u, vh = 0u;
    if (!win->task || !sl_app_host_pixels_view(win->task->userdata, &vx, &vy, &vw, &vh)) vw = vh = 0u;
    uint64_t differ = 0u;
    int64_t dx0 = INT64_MAX, dy0 = INT64_MAX, dx1 = 0, dy1 = 0;
    for (int64_t y = y0; y < y1; y++) {
        for (int64_t x = x0; x < x1; x++) {
            if (x >= vx && y >= vy && x < (int64_t)vx + vw && y < (int64_t)vy + vh) continue;
            const uint8_t *a = copy + (size_t)y * ctx->row_stride + (size_t)x * ctx->bytespp;
            const uint8_t *b = win->client_surface + (size_t)(y - in.y) * win->client_stride +
                               (size_t)(x - in.x) * ctx->bytespp;
            if (a[0] == b[0] && a[1] == b[1] && a[2] == b[2]) continue;
            differ++;
            if (x < dx0) dx0 = x;
            if (y < dy0) dy0 = y;
            if (x + 1 > dx1) dx1 = x + 1;
            if (y + 1 > dy1) dy1 = y + 1;
        }
    }
    parts++;
    if (differ) bad_parts++;
    uint64_t now = peos_time_ns();
    if (differ && now - last_log_ns > 500000000ull) {
        last_log_ns = now;
        printf("starlight: part check: %u px differ in %d,%d %dx%d, drawn %u,%u %ux%u (%u of %u parts)\n",
               (unsigned)differ, (int)dx0, (int)dy0, (int)(dx1 - dx0), (int)(dy1 - dy0),
               (unsigned)win->part_x, (unsigned)win->part_y, (unsigned)win->part_w, (unsigned)win->part_h,
               (unsigned)bad_parts, (unsigned)parts);
    } else if (!differ && (parts % 50u) == 0u) {
        printf("starlight: part check: %u of %u parts differ\n", (unsigned)bad_parts, (unsigned)parts);
    }
}

static void sl_window_blit_cache_rect(uint32_t dx, uint32_t dy, uint32_t dw, uint32_t dh, void *userdata) {
    (void)sl_window_cache_copy((sl_window_t *)userdata, dx, dy, dw, dh, 0);
}

// One row of the veil's coverage: the body's alpha along the row, times alpha.
static void veil_row(const sl_skin_t *s, const slsk_entry_t *e, const sl_window_t *win, int64_t y, uint8_t alpha,
                     uint8_t *cov) {
    for (uint32_t x = 0u; x < win->width; x++)
        cov[x] = (uint8_t)((body_alpha(s, e, win->width, win->height, x, y) * (uint32_t)alpha + 127u) / 255u);
}

// The veil of a modal dialog: night at alpha over the window's shape, title
// bar and frame included (SLUI VEIL), within the ctx clip. The shape is the
// body's own alpha (docs/skin-colors-plan.md, phase 9): a skin's window of
// any form, not a circle of radius 32. The rows between the corners are all
// alike: worked out once.
void sl_window_draw_veil(sl_ctx_t *ctx, const sl_window_t *win, uint8_t alpha) {
    if (!ctx || !win || alpha == 0u || win->width == 0u || win->height == 0u) return;
    uint8_t veil[3];
    sl_ui_veil_rgb(veil);
    const sl_ui_color_t vc = { veil[0], veil[1], veil[2], 255u }, *night = &vc;
    const slsk_entry_t *e = g_frame.ready == 1u ? (win->focused ? g_frame.body_active : g_frame.body_inactive) : NULL;
    if (!e || win->fullscreen) {   // no shape: the whole rectangle
        sl_fill_rect_a(ctx, win->x, win->y, win->width, win->height, night->r, night->g, night->b, alpha);
        return;
    }
    static uint8_t *cov, *mid;
    static uint32_t cap;
    if (win->width > cap) {
        uint8_t *a = realloc(cov, win->width), *b = realloc(mid, win->width);
        if (a) cov = a;
        if (b) mid = b;
        if (!a || !b) return;
        cap = win->width;
    }
    // the rows the clip lets through
    int64_t y0 = 0, y1 = win->height;
    if (ctx->clip_enabled) {
        if ((int64_t)ctx->clip_y > (int64_t)win->y) y0 = (int64_t)ctx->clip_y - win->y;
        if ((int64_t)ctx->clip_y + ctx->clip_h < (int64_t)win->y + win->height)
            y1 = (int64_t)ctx->clip_y + ctx->clip_h - win->y;
    }
    // the stretched rows: where the corners' slices end (the sprite's own rows above and below)
    int64_t top = (int64_t)e->slice_t - e->pad_t, bottom = (int64_t)win->height - ((int64_t)e->slice_b - e->pad_b);
    int mid_done = 0;
    const sl_skin_t *s = &ctx->skin;
    for (int64_t y = y0; y < y1; y++) {
        const uint8_t *row = cov;
        if (y >= top && y < bottom && (e->slice_t || e->slice_b)) {
            if (!mid_done) {
                veil_row(s, e, win, y, alpha, mid);
                mid_done = 1;
            }
            row = mid;
        } else {
            veil_row(s, e, win, y, alpha, cov);
        }
        sl_blend_coverage_row(ctx, (int32_t)win->x, (int32_t)(win->y + y), row, win->width, night->r, night->g, night->b);
    }
}

// ---------------------------------------------------------------- the frame

// Shadow and corners: the sprite outside the opaque inside, only where the
// frame is dirty (it blends over what the background restore put there).
static void sl_window_ring_rect(uint32_t dx, uint32_t dy, uint32_t dw, uint32_t dh, void *userdata) {
    sl_window_t *win = (sl_window_t *)userdata;
    if (win->fullscreen) return;   // no frame around it
    sl_ctx_t *ctx = win->ctx;
    const slsk_entry_t *e = sl_window_body_sprite(win);
    if (!e) return;
    sl_win_rect_t in = sl_window_inner_rect(win);
    int64_t x0 = dx, y0 = dy, x1 = (int64_t)dx + dw, y1 = (int64_t)dy + dh;
    int64_t ix0 = in.x, iy0 = in.y, ix1 = (int64_t)in.x + in.w, iy1 = (int64_t)in.y + in.h;
    // A see-through body: all of it, the inside included (the inside is
    // drawn over it, without its own pearl).
    if (g_sl_win.see_through) ix0 = ix1 = iy0 = iy1 = INT64_MIN / 2;
    // Up to four strips of the dirty rect around the inside.
    int64_t strips[4][4] = {
        { x0, y0, x1, y1 < iy0 ? y1 : iy0 },                              // above
        { x0, y0 > iy1 ? y0 : iy1, x1, y1 },                              // below
        { x0, y0 > iy0 ? y0 : iy0, x1 < ix0 ? x1 : ix0, y1 < iy1 ? y1 : iy1 },   // left
        { x0 > ix1 ? x0 : ix1, y0 > iy0 ? y0 : iy0, x1, y1 < iy1 ? y1 : iy1 },   // right
    };
    sl_target_t t = sl_target_from_ctx(ctx);
    sl_target_t base = t;
    for (int k = 0; k < 4; k++) {
        t = base;
        if (strips[k][0] > t.clip_x0) t.clip_x0 = (int32_t)strips[k][0];
        if (strips[k][1] > t.clip_y0) t.clip_y0 = (int32_t)strips[k][1];
        if (strips[k][2] < t.clip_x1) t.clip_x1 = (int32_t)strips[k][2];
        if (strips[k][3] < t.clip_y1) t.clip_y1 = (int32_t)strips[k][3];
        if (t.clip_x1 <= t.clip_x0 || t.clip_y1 <= t.clip_y0) continue;
        sl_blit_sprite(&t, e, sl_skin_data(&ctx->skin, e), (int32_t)win->x - e->pad_l, (int32_t)win->y - e->pad_t,
                       win->width + e->pad_l + e->pad_r, win->height + e->pad_t + e->pad_b);
        if (win->veil_alpha) {   // a modal dialog's veil reaches the edge (the inside has its own)
            uint8_t saved_clip = ctx->clip_enabled;
            uint32_t scx = ctx->clip_x, scy = ctx->clip_y, scw = ctx->clip_w, sch = ctx->clip_h;
            sl_clip_set(ctx, (uint32_t)t.clip_x0, (uint32_t)t.clip_y0, (uint32_t)(t.clip_x1 - t.clip_x0),
                        (uint32_t)(t.clip_y1 - t.clip_y0));
            sl_window_draw_veil(ctx, win, win->veil_alpha);
            if (saved_clip) sl_clip_set(ctx, scx, scy, scw, sch);
            else sl_clip_clear(ctx);
        }
    }
}

// The inside: pearl, title bar, then the app.
static void sl_window_draw_inside(sl_window_t *win) {
    sl_ctx_t *ctx = win->ctx;
    sl_win_rect_t in = sl_window_inner_rect(win);
    if (win->fullscreen) sl_fill_rect(ctx, (uint32_t)in.x, (uint32_t)in.y, in.w, in.h, 0u, 0u, 0u);   // black, no title bar
    else if (!g_sl_win.see_through)   // a see-through body is under it already (sl_window_ring_rect)
        sl_fill_rect(ctx, (uint32_t)in.x, (uint32_t)in.y, in.w, in.h, SL_WIN_RGB(SL_UI_COLOR_BG_CANVAS));
    const char *title = win->title[0] ? win->title : "App";

    if (win->fullscreen) {
        // only the app
    } else if (g_frame.ready == 1u) {
        uint8_t saved_clip = ctx->clip_enabled;
        uint32_t scx = ctx->clip_x, scy = ctx->clip_y, scw = ctx->clip_w, sch = ctx->clip_h;
        sl_clip_set(ctx, (uint32_t)in.x, (uint32_t)in.y, in.w, in.h);
        sl_target_t t = sl_target_from_ctx(ctx);
        // The skin's title bar, if it has one: across the window, under the buttons.
        const slsk_entry_t *bar = win->focused ? g_frame.bar_active : g_frame.bar_inactive;
        if (bar && win->width > 2u * g_sl_win.bar_x) {
            sl_blit_sprite(&t, bar, sl_skin_data(&ctx->skin, bar), (int32_t)(win->x + g_sl_win.bar_x) - bar->pad_l,
                           (int32_t)(win->y + SL_WIN_PAD_TOP) - bar->pad_t,
                           win->width - 2u * g_sl_win.bar_x + bar->pad_l + bar->pad_r, SL_WIN_BAR_H + bar->pad_t + bar->pad_b);
        }
        // The buttons, in the skin's order from their side; a window not in
        // front shows dots, the buttons, or nothing (the skin's "inactive").
        uint8_t show_btns = win->focused || g_sl_win.inactive == SL_WIN_INACTIVE_BUTTONS;
        for (uint8_t i = 0u; i < g_sl_win.nbtn && (show_btns || g_sl_win.inactive == SL_WIN_INACTIVE_DOT); i++) {
            int b = g_sl_win.order[i];
            uint32_t bx, by;
            sl_window_button_rect(win, b, &bx, &by);
            const slsk_entry_t *g = g_frame.glyph[b];
            int32_t gx = (int32_t)bx + ((int32_t)SL_WIN_BTN - (int32_t)g->width) / 2;
            int32_t gy = (int32_t)by + ((int32_t)SL_WIN_BTN_H - (int32_t)g->height) / 2;
            if (show_btns) {
                uint8_t down = win->pressed_btn == b;
                const slsk_entry_t *bs = down ? g_frame.btn_down : g_frame.btn;
                if (b == SL_WIN_BTN_CLOSE && g_frame.close) bs = down ? g_frame.close_down : g_frame.close;
                sl_draw_skin(ctx, bs, (int32_t)bx, (int32_t)by, SL_WIN_BTN, SL_WIN_BTN_H);
                uint8_t a = sl_window_button_off(win, b) ? 80u : (win->focused ? 255u : 150u);
                sl_blit_mask(&t, sl_skin_data(&ctx->skin, g), g->width, g->height, g->width, gx, gy, g_frame.ink[b][0],
                             g_frame.ink[b][1], g_frame.ink[b][2], a);
            } else {
                const slsk_entry_t *d = g_frame.dot;
                sl_blit_mask(&t, sl_skin_data(&ctx->skin, d), d->width, d->height, d->width,
                             (int32_t)bx + ((int32_t)SL_WIN_BTN - (int32_t)d->width) / 2,
                             (int32_t)by + ((int32_t)SL_WIN_BTN_H - (int32_t)d->height) / 2, SL_WIN_DOT_OFF, 255u);
            }
        }
        // The title in its room (the bar's layout): centred on the window if
        // it fits there, else centred in the room; or at the room's left or
        // right edge. Cut if even that is too narrow.
        sl_win_bar_t bar_l;
        sl_window_bar(win->width, &bar_l);
        const slsk_font_t *f = win->focused ? g_frame.title_active : g_frame.title_inactive;
        uint32_t tw = sl_text_width_ex(f, title, g_sl_win.title_caps, (int32_t)g_sl_win.title_track);
        uint32_t left = bar_l.tl > 0 ? (uint32_t)bar_l.tl : 0u;
        uint32_t right = bar_l.tr > 0 && (uint32_t)bar_l.tr < win->width ? win->width - (uint32_t)bar_l.tr : 0u;
        if (bar_l.title && win->width > left + right) {
            uint32_t room = win->width - left - right;
            uint32_t off;
            if (bar_l.title == 1u) {
                off = left;
            } else if (bar_l.title == 3u) {
                off = room > tw ? win->width - right - tw : left;
            } else {
                off = (win->width > tw) ? (win->width - tw) / 2u : 0u;
                if (off < left || off + tw > win->width - right) off = left + (room > tw ? (room - tw) / 2u : 0u);
            }
            int32_t base = (int32_t)(win->y + SL_WIN_PAD_TOP + SL_WIN_BAR_H / 2u) + (f->ascent - f->descent) / 2;
            sl_target_t tt = t;
            if ((int64_t)win->x + left > tt.clip_x0) tt.clip_x0 = (int32_t)(win->x + left);
            if ((int64_t)win->x + win->width - right < tt.clip_x1) tt.clip_x1 = (int32_t)(win->x + win->width - right);
            int caps = g_sl_win.title_caps;
            int32_t track = (int32_t)g_sl_win.title_track;
            if (win->focused) sl_text_draw_ex(&tt, f, (int32_t)(win->x + off), base, title, SL_WIN_INK, caps, track);
            else sl_text_draw_ex(&tt, f, (int32_t)(win->x + off), base, title, SL_WIN_MUTED, caps, track);
        }
        if (win->focused && bar_l.on[SL_WIN_ITEM_DOT]) {   // the accent dot, from the theme, where the layout puts it
            uint32_t dx = (uint32_t)((int32_t)win->x + bar_l.x[SL_WIN_ITEM_DOT]);
            sl_ui_ctx_surface(ctx, SL_UI_SURF_NEON_DOT, dx, win->y + SL_WIN_PAD_TOP + (SL_WIN_BAR_H - 10u) / 2u, 10u,
                              10u, 5u);
        }
        if (saved_clip) sl_clip_set(ctx, scx, scy, scw, sch);
        else sl_clip_clear(ctx);
    } else {
        sl_draw_text(ctx, win->x + SL_WIN_PAD_X, win->y + SL_WIN_PAD_TOP + 14u, title, SL_WIN_INK);
    }

    if (win->task && win->task->on_render) {
        uint64_t t0 = peos_time_ns();
        win->task->on_render(ctx, win, win->task->userdata);
        sl_perf_add_app(peos_time_ns() - t0);
    }
    // The skin's piece over the app (window-over), only in the four corners
    // of its nine slices: a picture the size of the window drawn there, and
    // nothing over the middle (it costs only the corners).
    const slsk_entry_t *ov = win->focused ? g_frame.over_active : g_frame.over_inactive;
    if (ov && !win->fullscreen && g_frame.ready == 1u) {
        sl_target_t t = sl_target_from_ctx(ctx);
        int32_t wx = (int32_t)win->x, wy = (int32_t)win->y, ww = (int32_t)win->width, wh = (int32_t)win->height;
        int32_t cl = (int32_t)ov->slice_l - ov->pad_l, cr = (int32_t)ov->slice_r - ov->pad_r;
        int32_t ct = (int32_t)ov->slice_t - ov->pad_t, cb = (int32_t)ov->slice_b - ov->pad_b;
        int32_t rects[4][4] = {
            { wx, wy, wx + cl, wy + ct }, { wx + ww - cr, wy, wx + ww, wy + ct },
            { wx, wy + wh - cb, wx + cl, wy + wh }, { wx + ww - cr, wy + wh - cb, wx + ww, wy + wh },
        };
        for (int k = 0; k < 4; k++) {
            sl_target_t c = t;
            if (rects[k][0] > c.clip_x0) c.clip_x0 = rects[k][0];
            if (rects[k][1] > c.clip_y0) c.clip_y0 = rects[k][1];
            if (rects[k][2] < c.clip_x1) c.clip_x1 = rects[k][2];
            if (rects[k][3] < c.clip_y1) c.clip_y1 = rects[k][3];
            if (c.clip_x1 <= c.clip_x0 || c.clip_y1 <= c.clip_y0) continue;
            sl_blit_sprite(&c, ov, sl_skin_data(&ctx->skin, ov), wx - ov->pad_l, wy - ov->pad_t,
                           win->width + ov->pad_l + ov->pad_r, win->height + ov->pad_t + ov->pad_b);
        }
    }
}

void sl_window_set_fps_profile(sl_window_t *win, uint16_t focused_fps, uint16_t unfocused_fps) {
    if (!win) return;
    win->fps_focused = focused_fps;
    win->fps_unfocused = unfocused_fps;
    win->force_redraw = 1u;
    win->next_render_ns = 0ull;
}

void sl_window_mark_activity(sl_window_t *win, uint64_t now_ns) {
    if (!win) return;
    if (now_ns == 0ull) now_ns = peos_time_ns();
    win->last_activity_ns = now_ns;
    win->next_render_ns = 0ull;
    win->content_pending = 1u;
}

int sl_window_init(sl_window_t *win, sl_ctx_t *ctx, app_instance_t* task, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (!win) return 0;
    peos_memset(win, 0, sizeof(*win));
    win->ctx = ctx;
    win->x = x;
    win->y = y;
    win->width = w;
    win->height = h;
    win->z_index = 0u;
    win->focused = 0u;
    win->pressed_btn = SL_WIN_BTN_NONE;
    win->resizable = 1u;
    win->top_bar_height = SL_WIN_PAD_TOP + SL_WIN_BAR_H;
    win->cache_valid = 0u;
    win->force_redraw = 1u;
    win->anim_opacity = 255u;
    win->fps_focused = 60u;
    win->fps_unfocused = 24u;
    win->next_render_ns = 0ull;
    win->last_activity_ns = peos_time_ns();
    win->opened_ns = win->last_activity_ns;
    static uint32_t s_next_serial = 1u;
    win->serial = s_next_serial++;
    if (s_next_serial == 0u) s_next_serial = 1u;
    if (ctx) (void)sl_window_frame_ready(ctx);
    if (task) {
        win->task = task;
    }
    return 1;
}

void sl_window_shutdown(sl_window_t *win) {
    if (!win) return;
    sl_capture_window_gone(win->serial);   // a capture of it ends
    if (win->client_surface) {
        free(win->client_surface);
        win->client_surface = NULL;
    }
    if (win->anim_underlay) {
        free(win->anim_underlay);
        win->anim_underlay = NULL;
    }
    win->client_cap = 0u;
    win->client_width = 0u;
    win->client_height = 0u;
    win->client_stride = 0u;
    win->anim_underlay_stride = 0u;
    win->anim_underlay_height = 0u;
    win->cache_valid = 0u;
}

// While a window fades in or out, what was under it (screen-clipped outer
// rect) is kept to blend the finished window with.
static int sl_window_capture_underlay(sl_window_t *win, int64_t *ux0, int64_t *uy0, uint32_t *uw, uint32_t *uh) {
    sl_ctx_t *ctx = win->ctx;
    sl_win_rect_t o = sl_window_outer_rect(win);
    int64_t x0 = o.x < 0 ? 0 : o.x, y0 = o.y < 0 ? 0 : o.y;
    int64_t x1 = (int64_t)o.x + o.w, y1 = (int64_t)o.y + o.h;
    if (x1 > (int64_t)ctx->fb.width) x1 = ctx->fb.width;
    if (y1 > (int64_t)ctx->fb.height) y1 = ctx->fb.height;
    if (x1 <= x0 || y1 <= y0) return 0;
    uint32_t w = (uint32_t)(x1 - x0), h = (uint32_t)(y1 - y0);
    uint32_t stride = w * ctx->bytespp;
    if (!win->anim_underlay || win->anim_underlay_stride != stride || win->anim_underlay_height != h) {
        uint8_t *buf = (uint8_t *)realloc(win->anim_underlay, (size_t)stride * h);
        if (!buf) return 0;
        win->anim_underlay = buf;
        win->anim_underlay_stride = stride;
        win->anim_underlay_height = h;
    }
    for (uint32_t row = 0; row < h; row++) {
        memcpy(win->anim_underlay + (size_t)row * stride,
                    ctx->frame + (size_t)(y0 + row) * ctx->row_stride + (size_t)x0 * ctx->bytespp, stride);
    }
    *ux0 = x0;
    *uy0 = y0;
    *uw = w;
    *uh = h;
    return 1;
}

static void sl_window_blend_underlay(sl_window_t *win, int64_t x0, int64_t y0, uint32_t w, uint32_t h) {
    sl_ctx_t *ctx = win->ctx;
    uint32_t a = win->anim_opacity, inv = 255u - a;
    for (uint32_t row = 0; row < h; row++) {
        uint8_t *d = ctx->frame + (size_t)(y0 + row) * ctx->row_stride + (size_t)x0 * ctx->bytespp;
        const uint8_t *b = win->anim_underlay + (size_t)row * win->anim_underlay_stride;
        for (uint32_t col = 0u; col < w; col++, d += ctx->bytespp, b += ctx->bytespp) {
            d[0] = (uint8_t)((d[0] * a + b[0] * inv + 127u) / 255u);
            d[1] = (uint8_t)((d[1] * a + b[1] * inv + 127u) / 255u);
            d[2] = (uint8_t)((d[2] * a + b[2] * inv + 127u) / 255u);
            if (ctx->bytespp == 4u) d[3] = 0xFFu;
        }
    }
}

// ------------------------------------------------- see-through windows
// A skin's body that is not opaque (docs/skin-colors-plan.md, phase 9): the
// window has no cache to copy; where anything under it or in it changes,
// the whole window is composed again over what is under it (the body, then
// the inside without its pearl). Nothing changes: nothing is drawn.

uint8_t sl_window_see_through(const sl_window_t *win) {
    return win && g_sl_win.see_through && !win->fullscreen && !win->minimized;
}

typedef struct {
    const sl_window_t *win;
    int hit;
    uint32_t x0, y0, x1, y1;   // the box of what changed over it
} sl_window_hit_t;

// A change over the window: not one of its own part's (drawn there already).
static void sl_window_hit_cb(uint32_t x, uint32_t y, uint32_t w, uint32_t h, void *user) {
    sl_window_hit_t *t = (sl_window_hit_t *)user;
    const sl_window_t *win = t->win;
    if (win->render_due == 2u && x >= win->part_x && y >= win->part_y &&
        (uint64_t)x + w <= (uint64_t)win->part_x + win->part_w && (uint64_t)y + h <= (uint64_t)win->part_y + win->part_h)
        return;
    if (!t->hit || x < t->x0) t->x0 = x;
    if (!t->hit || y < t->y0) t->y0 = y;
    if (!t->hit || x + w > t->x1) t->x1 = x + w;
    if (!t->hit || y + h > t->y1) t->y1 = y + h;
    t->hit = 1;
}

int sl_window_see_through_hit(sl_window_t *win) {
    if (!sl_window_see_through(win) || win->render_due == 1u) return 0;
    sl_win_rect_t o = sl_window_outer_rect(win);
    int64_t x0 = o.x < 0 ? 0 : o.x, y0 = o.y < 0 ? 0 : o.y;
    int64_t x1 = (int64_t)o.x + o.w, y1 = (int64_t)o.y + o.h;
    if (x1 <= x0 || y1 <= y0) return 0;
    sl_window_hit_t t = { win, 0, 0u, 0u, 0u, 0u };
    sl_dirty_for_each_intersection((uint32_t)x0, (uint32_t)y0, (uint32_t)(x1 - x0), (uint32_t)(y1 - y0),
                                   sl_window_hit_cb, &t);
    if (!t.hit) return 0;
    if (win->anim_opacity < 255u || !win->cache_valid) {
        win->render_due = 1u;   // fading: drawn whole, over what is under it
        return 1;
    }
    // composed again only in the box of what changed (with its own part):
    // the caller makes the whole box dirty, so nothing is blended twice
    if (win->render_due == 2u) {
        uint32_t px1 = win->part_x + win->part_w, py1 = win->part_y + win->part_h;
        if (win->part_x < t.x0) t.x0 = win->part_x;
        if (win->part_y < t.y0) t.y0 = win->part_y;
        if (px1 > t.x1) t.x1 = px1;
        if (py1 > t.y1) t.y1 = py1;
    }
    win->part_x = t.x0;
    win->part_y = t.y0;
    win->part_w = t.x1 - t.x0;
    win->part_h = t.y1 - t.y0;
    win->render_due = 2u;
    return 2;
}

int sl_window_prepare_render(sl_window_t *win, uint64_t now) {
    if (!win) return 0;
    win->render_due = 0u;
    if (!win->ctx || win->minimized) return 0;
    if (sl_window_see_through(win)) {
        // only when something of its own changed; what changes under it is
        // seen later (sl_window_see_through_hit), when the damage is whole
        uint8_t mine = win->content_pending || win->force_redraw || !win->cache_valid || win->pixels_pending;
        if (!mine) return 0;
        // only the app's pixels changed (a graph, a video): composed again
        // there alone, over what is under it (phase 17: Monitor under a clear
        // window composed 5 times the pixels of soft's)
        if (!win->content_pending && !win->force_redraw && win->cache_valid && win->anim_opacity == 255u &&
            win->task && win->task->userdata &&
            sl_app_host_pixels_rect(win, win->task->userdata, &win->part_x, &win->part_y, &win->part_w, &win->part_h)) {
            win->pixels_pending = 0u;
            win->render_due = 2u;
            return 2;
        }
        win->render_due = 1u;
        return 1;
    }
    sl_win_rect_t in = sl_window_inner_rect(win);
    uint8_t resized = win->client_width != in.w || win->client_height != in.h;
    uint8_t whole = win->content_pending || win->force_redraw || !win->cache_valid || resized;
    if (!whole && !win->pixels_pending) return 0;   // nothing new

    uint16_t base_fps = win->focused ? win->fps_focused : win->fps_unfocused;
    uint16_t target_fps = base_fps;
    uint64_t idle_ns = (now > win->last_activity_ns) ? (now - win->last_activity_ns) : 0ull;
    if (idle_ns <= SL_ACTIVITY_BOOST_NS) {
        uint16_t boost = win->focused ? SL_FPS_BOOST_FOCUSED : SL_FPS_BOOST_UNFOCUSED;
        if (boost > target_fps) target_fps = boost;
    } else if (idle_ns >= SL_ACTIVITY_IDLE_NS) {
        uint16_t min_idle = win->focused ? 18u : 6u;
        uint16_t decayed = (base_fps > 1u) ? (uint16_t)(base_fps / 2u) : base_fps;
        if (decayed < min_idle) decayed = min_idle;
        target_fps = decayed;
    }
    win->target_fps = target_fps;
    uint8_t due = !(target_fps > 0u && win->cache_valid && !win->force_redraw && win->next_render_ns > now);
    if (resized) due = 1u;   // the cache is stale
    // Being dragged: the content has not changed, only its place. The
    // redraw waits for the drop, unless something asked for it.
    else if (win->dragging && win->cache_valid && !win->force_redraw) due = 0u;
    if (due && !whole) {   // only the app's pixels: where they changed, if that is still on the window
        win->pixels_pending = 0u;
        uint8_t where = win->task && win->task->userdata &&
                        sl_app_host_pixels_rect(win, win->task->userdata, &win->part_x, &win->part_y, &win->part_w, &win->part_h);
        if (!where) return 0;
        if (win->anim_opacity < 255u) win->content_pending = 1u;   // fading: blended whole, drawn whole
        else due = 2u;
    }
    win->render_due = due;
    return due;
}

int sl_window_render(sl_window_t *win) {
    if (!win || !win->ctx || win->minimized) return 0;
    sl_ctx_t *ctx = win->ctx;
    (void)sl_window_frame_ready(ctx);

    uint64_t now = peos_time_ns();
    uint16_t target_fps = win->target_fps;
    uint8_t due = win->render_due;
    win->render_due = 0u;
    uint8_t fading = win->anim_opacity < 255u;
    int64_t ux0 = 0, uy0 = 0;
    uint32_t uw = 0u, uh = 0u;
    if (fading && !sl_window_capture_underlay(win, &ux0, &uy0, &uw, &uh)) fading = 0u;

    sl_win_rect_t o = sl_window_outer_rect(win);
    int64_t ox0 = o.x < 0 ? 0 : o.x, oy0 = o.y < 0 ? 0 : o.y;
    int64_t ow = (int64_t)o.x + o.w - ox0, oh = (int64_t)o.y + o.h - oy0;
    if (ow > 0 && oh > 0) {
        sl_dirty_for_each_intersection((uint32_t)ox0, (uint32_t)oy0, (uint32_t)ow, (uint32_t)oh,
                                       sl_window_ring_rect, win);
    }

    uint8_t see = sl_window_see_through(win);
    if (due != 1u && !see) {   // a see-through window has no cache: it is due wherever something changed
        sl_win_rect_t in = sl_window_inner_rect(win);
        sl_dirty_for_each_intersection((uint32_t)in.x, (uint32_t)in.y, in.w, in.h, sl_window_blit_cache_rect, win);
    }
    if (due == 2u) {   // over the cache, the inside again where the app's pixels changed
        sl_clip_limit(ctx, win->part_x, win->part_y, win->part_w, win->part_h);
        sl_window_draw_inside(win);
        sl_perf_count_window(1u);
        sl_clip_unlimit(ctx);
        if (!see) {   // a see-through window keeps no cache
            uint64_t c0 = peos_time_ns();
            (void)sl_window_cache_copy(win, win->part_x, win->part_y, win->part_w, win->part_h, 1);
            sl_perf_add_cache(peos_time_ns() - c0);
            if (ctx->check_damage && win->cache_valid && !win->cache_clipped) sl_window_check_part(win);
        }
        uint64_t interval = target_fps > 0u ? 1000000000ull / (uint64_t)target_fps : 0ull;
        win->next_render_ns = now + (interval ? interval : 1ull);
    } else if (due) {
        uint8_t cache_was_valid = win->cache_valid;
        sl_window_draw_inside(win);
        sl_perf_count_window(0u);
        uint64_t c0 = peos_time_ns();
        sl_win_rect_t in = sl_window_inner_rect(win);
        uint32_t rx = 0u, ry = 0u, rw = 0u, rh = 0u;
        if (see) {
            win->cache_valid = 1u;   // nothing kept: "drawn as it is now"
        } else if (cache_was_valid && !win->force_redraw && !fading && win->task && win->task->userdata &&
            sl_app_host_cache_update_rect(win, win->task->userdata, &rx, &ry, &rw, &rh)) {
            win->cache_valid = (uint8_t)sl_window_cache_copy(win, rx, ry, rw, rh, 1);
        } else {
            win->cache_valid = (uint8_t)sl_window_cache_copy(win, in.x, in.y, in.w, in.h, 1);
            // Only what is on screen was kept: moved, the rest is drawn anew.
            win->cache_clipped = in.x < 0 || in.y < 0 || (int64_t)in.x + in.w > (int64_t)ctx->fb.width ||
                                 (int64_t)in.y + in.h > (int64_t)ctx->fb.height;
        }
        sl_perf_add_cache(peos_time_ns() - c0);
        win->force_redraw = 0u;
        win->content_pending = 0u;
        win->pixels_pending = 0u;   // drawn too
        uint64_t interval = target_fps > 0u ? 1000000000ull / (uint64_t)target_fps : 0ull;
        win->next_render_ns = now + (interval ? interval : 1ull);
    }

    if (fading) sl_window_blend_underlay(win, ux0, uy0, uw, uh);
    return 1;
}
