#include "winpick.h"

#include "capture.h"
#include "desktop.h"
#include "i18n.h"
#include "render/blit.h"
#include "render/clip_thumb.h"
#include "render/pixels.h"
#include "render/skin.h"
#include "text_cut.h"
#include "ui_sdk.h"
#include "window.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The measures of design/piu-finestre.
#define WP_GAP_DOCK 46u     // from the dock's right edge
#define WP_PAD 16u
#define WP_R 26u
#define WP_REACH 24u        // its shadow
#define WP_W 184u           // a window's picture
#define WP_H 124u
#define WP_THUMB_R 14u
#define WP_STEP_X 196u
#define WP_LABEL_Y 132u     // its name, under it
#define WP_LABEL_H 30u
#define WP_LABEL_R 12u
#define WP_CELL_H 162u
#define WP_STEP_Y 174u      // more windows than fit in a row: another row
#define WP_NEW_W 100u
#define WP_X 24u            // the cross, 6 px inside the picture's corner
#define WP_X_IN 6u
#define WP_NEW_PLUS 18u

static struct {
    uint8_t open, may_new;
    size_t item, closed;        // closed: whose card the last press closed ((size_t)-1: none)
    uint32_t x, y, w, h, per_row;
    size_t n;                   // the windows; the cell after them is "New"
    uint32_t serial[SL_APP_WINDOWS_MAX];
    char title[SL_APP_WINDOWS_MAX][64];
    uint8_t down[SL_APP_WINDOWS_MAX], front[SL_APP_WINDOWS_MAX], have[SL_APP_WINDOWS_MAX];
    uint32_t *px;               // the pictures, WP_W * WP_H each
    uint64_t sig;               // the windows as last read
    int32_t sel;                // the cell under the mouse, or chosen with the keys (-1: none)
} g_wp = { .closed = (size_t)-1, .sel = -1 };

static size_t wp_cells(void) { return g_wp.n + (g_wp.may_new ? 1u : 0u); }

static void wp_cell(size_t i, uint32_t *x, uint32_t *y) {
    *x = g_wp.x + WP_PAD + (uint32_t)(i % g_wp.per_row) * WP_STEP_X;
    *y = g_wp.y + WP_PAD + (uint32_t)(i / g_wp.per_row) * WP_STEP_Y;
}

static uint32_t wp_cell_w(size_t i) { return i < g_wp.n ? WP_W : WP_NEW_W; }

static int wp_in(uint32_t x, uint32_t y, uint32_t rx, uint32_t ry, uint32_t rw, uint32_t rh) {
    return x >= rx && y >= ry && x < rx + rw && y < ry + rh;
}

static int32_t wp_hit(uint32_t x, uint32_t y) {
    for (size_t i = 0u; i < wp_cells(); i++) {
        uint32_t cx, cy;
        wp_cell(i, &cx, &cy);
        if (wp_in(x, y, cx, cy, wp_cell_w(i), WP_CELL_H)) return (int32_t)i;
    }
    return -1;
}

static int wp_on_cross(int32_t i, uint32_t x, uint32_t y) {
    if (i < 0 || (size_t)i >= g_wp.n) return 0;
    uint32_t cx, cy;
    wp_cell((size_t)i, &cx, &cy);
    return wp_in(x, y, cx + WP_W - WP_X_IN - WP_X, cy + WP_X_IN, WP_X, WP_X);
}

static void wp_dirty(sl_ctx_t *ctx) {
    if (!g_wp.w) return;
    uint32_t x = g_wp.x > WP_REACH ? g_wp.x - WP_REACH : 0u, y = g_wp.y > WP_REACH ? g_wp.y - WP_REACH : 0u;
    sl_dirty_add(ctx, x, y, g_wp.w + 2u * WP_REACH, g_wp.h + 2u * WP_REACH);
}

// What the card shows of the windows, as a number: another one, read again.
static uint64_t wp_sig(sl_window_t *const *win, size_t n, uint8_t may_new) {
    uint64_t s = 1469598103934665603ull ^ may_new;
    for (size_t i = 0u; i < n; i++) {
        uint32_t v = win[i]->serial << 3 | (win[i]->minimized ? 1u : 0u) | (win[i]->focused ? 2u : 0u) |
                     (win[i]->cache_valid && win[i]->client_width ? 4u : 0u);
        s = (s ^ v) * 1099511628211ull;
        for (const char *c = win[i]->title; *c; c++) s = (s ^ (uint8_t)*c) * 1099511628211ull;
        s = (s ^ sl_ui_runtime_version()) * 1099511628211ull;
    }
    return s;
}

// The windows read again, the card placed by the tile: 0 when there is
// nothing to show.
static int wp_read(sl_ctx_t *ctx) {
    sl_window_t *win[SL_APP_WINDOWS_MAX];
    size_t n = sl_launcher_windows(g_wp.item, win, SL_APP_WINDOWS_MAX);
    uint32_t right = 0u, mid = 0u;
    if (!n || !sl_launcher_tile_place(ctx, g_wp.item, &right, &mid)) return 0;
    if (!g_wp.px) g_wp.px = (uint32_t *)malloc((size_t)WP_W * WP_H * 4u * SL_APP_WINDOWS_MAX);
    const sl_ui_color_t *bg = sl_ui_runtime_color(SL_UI_COLOR_BG_PANEL);
    g_wp.n = n;
    g_wp.may_new = (uint8_t)sl_launcher_may_new(g_wp.item);
    g_wp.sig = wp_sig(win, n, g_wp.may_new);
    for (size_t i = 0u; i < n; i++) {
        uint32_t *px = g_wp.px ? g_wp.px + i * WP_W * WP_H : NULL;
        g_wp.serial[i] = win[i]->serial;
        snprintf(g_wp.title[i], sizeof(g_wp.title[i]), "%s", win[i]->title);
        g_wp.down[i] = win[i]->minimized;
        g_wp.front[i] = win[i]->focused && !win[i]->minimized;
        g_wp.have[i] = (uint8_t)(px && sl_capture_window_thumb(ctx, win[i], px, WP_W, WP_H));
        if (!g_wp.have[i] || !g_wp.down[i]) continue;
        for (size_t k = 0u; k < (size_t)WP_W * WP_H; k++) {   // down in the dock: 45 % of it over the card
            uint32_t r = (((px[k] >> 16) & 255u) * 45u + bg->r * 55u) / 100u, g = (((px[k] >> 8) & 255u) * 45u + bg->g * 55u) / 100u;
            uint32_t b = ((px[k] & 255u) * 45u + bg->b * 55u) / 100u;
            px[k] = 0xFF000000u | r << 16 | g << 8 | b;
        }
    }
    size_t cells = wp_cells();
    g_wp.x = right + WP_GAP_DOCK;
    uint32_t room = ctx->fb.width > g_wp.x + 12u + 2u * WP_PAD ? ctx->fb.width - g_wp.x - 12u - 2u * WP_PAD : 0u;
    uint32_t whole = (uint32_t)(n - 1u) * WP_STEP_X + WP_W + (g_wp.may_new ? WP_STEP_X - WP_W + WP_NEW_W : 0u);
    g_wp.per_row = (uint32_t)cells;
    if (whole > room) {
        g_wp.per_row = (room + WP_STEP_X - WP_W) / WP_STEP_X;
        if (!g_wp.per_row) g_wp.per_row = 1u;
        whole = g_wp.per_row * WP_STEP_X - (WP_STEP_X - WP_W);
    }
    uint32_t rows = (uint32_t)((cells + g_wp.per_row - 1u) / g_wp.per_row);
    g_wp.w = whole + 2u * WP_PAD;
    g_wp.h = (rows - 1u) * WP_STEP_Y + WP_CELL_H + 2u * WP_PAD;
    uint32_t top = SL_DESK_BAR_HEIGHT + 8u;
    g_wp.y = mid > g_wp.h / 2u + top ? mid - g_wp.h / 2u : top;
    if (g_wp.y + g_wp.h + 12u > ctx->fb.height) g_wp.y = ctx->fb.height > g_wp.h + 12u + top ? ctx->fb.height - g_wp.h - 12u : top;
    if (g_wp.sel >= (int32_t)cells) g_wp.sel = -1;
    return 1;
}

int sl_winpick_open(void) { return g_wp.open; }

void sl_winpick_close(sl_ctx_t *ctx) {
    if (!g_wp.open) return;
    wp_dirty(ctx);
    g_wp.open = 0u;
    g_wp.w = 0u;
    g_wp.sel = -1;
    free(g_wp.px);
    g_wp.px = NULL;
    sl_launcher_tile_raise(ctx, (size_t)-1);
    printf("starlight: dock: the windows' card closed\n");
}

void sl_winpick_show(sl_ctx_t *ctx, size_t item) {
    if (!ctx) return;
    sl_winpick_close(ctx);
    sl_launcher_tile_raise(ctx, (size_t)-1);   // its name goes, the card is there
    g_wp.item = item;
    if (!wp_read(ctx)) {
        free(g_wp.px);
        g_wp.px = NULL;
        return;
    }
    g_wp.open = 1u;
    sl_launcher_tile_raise(ctx, item);
    wp_dirty(ctx);
    printf("starlight: dock: the windows' card open at %u,%u: %u windows%s\n", (unsigned)g_wp.x, (unsigned)g_wp.y,
           (unsigned)g_wp.n, g_wp.may_new ? " and a new one" : "");
}

int sl_winpick_just_closed(size_t item) {
    int was = g_wp.closed == item;
    g_wp.closed = (size_t)-1;
    return was;
}

int sl_winpick_covers(uint32_t x, uint32_t y) {
    return g_wp.open && wp_in(x, y, g_wp.x, g_wp.y, g_wp.w, g_wp.h);
}

static void wp_pick(sl_ctx_t *ctx, int32_t i) {
    if (i < 0 || (size_t)i >= wp_cells()) return;
    size_t item = g_wp.item;
    uint32_t serial = (size_t)i < g_wp.n ? g_wp.serial[i] : 0u;
    int fresh = (size_t)i >= g_wp.n;
    sl_winpick_close(ctx);
    if (fresh) (void)sl_launcher_new_window(ctx, item);
    else sl_launcher_window_front(ctx, serial);
}

int sl_winpick_handle_click(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    g_wp.closed = (size_t)-1;
    if (!ctx || !g_wp.open) return 0;
    if (!sl_winpick_covers(x, y)) {
        uint32_t right = 0u, mid = 0u;
        int on_dock = sl_launcher_tile_place(ctx, g_wp.item, &right, &mid) && x < right;
        if (on_dock) g_wp.closed = g_wp.item;   // on its own tile: only closed
        sl_winpick_close(ctx);
        return !on_dock;
    }
    int32_t i = wp_hit(x, y);
    if (wp_on_cross(i, x, y)) sl_launcher_window_close(ctx, g_wp.serial[i]);
    else wp_pick(ctx, i);
    return 1;
}

int sl_winpick_handle_key(sl_ctx_t *ctx, const peos_input_event_t *ev) {
    if (!ctx || !ev || !g_wp.open) return 0;
    int32_t n = (int32_t)wp_cells(), step = 0;
    switch (ev->code) {
        case PEOS_KEY_RIGHT: step = 1; break;
        case PEOS_KEY_LEFT: step = -1; break;
        case PEOS_KEY_DOWN: step = (int32_t)g_wp.per_row < n ? (int32_t)g_wp.per_row : 1; break;
        case PEOS_KEY_UP: step = (int32_t)g_wp.per_row < n ? -(int32_t)g_wp.per_row : -1; break;
        case PEOS_KEY_ENTER:
        case PEOS_KEY_ESC: break;
        default: return 0;
    }
    if (!ev->pressed) return 1;
    if (step) {
        int32_t to = g_wp.sel < 0 ? (step > 0 ? 0 : n - 1) : g_wp.sel + step;
        if (to >= 0 && to < n) g_wp.sel = to;
        else if (step == 1 || step == -1) g_wp.sel = (to + n) % n;
        wp_dirty(ctx);
    } else if (ev->code == PEOS_KEY_ESC) {
        sl_winpick_close(ctx);
    } else if (g_wp.sel >= 0) {
        wp_pick(ctx, g_wp.sel);
    }
    return 1;
}

int sl_winpick_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (!g_wp.open) return -1;
    int inside = sl_winpick_covers(x, y);
    int32_t i = inside ? wp_hit(x, y) : -1;
    if (i != g_wp.sel && (inside || g_wp.sel >= 0)) {
        g_wp.sel = i;
        wp_dirty(ctx);
    }
    if (!inside) return -1;
    return i >= 0 ? SL_CUR_HAND : SL_CUR_ARROW;
}

int sl_winpick_focus_items(sl_focus_list_t *l) {
    if (!g_wp.open) return 0;
    for (size_t i = 0u; i < wp_cells(); i++) {
        uint32_t x, y;
        wp_cell(i, &x, &y);
        sl_focus_add(l, (int32_t)x, (int32_t)y, wp_cell_w(i), WP_H, WP_THUMB_R, 2u, SL_FOCUS_ID(SL_FOCUS_SRC_MENU, 0x100u + (uint32_t)i));
    }
    return 1;
}

void sl_winpick_tick(sl_ctx_t *ctx) {
    if (!ctx || !g_wp.open) return;
    sl_window_t *win[SL_APP_WINDOWS_MAX];
    size_t n = sl_launcher_windows(g_wp.item, win, SL_APP_WINDOWS_MAX);
    if (n && wp_sig(win, n, (uint8_t)sl_launcher_may_new(g_wp.item)) == g_wp.sig) return;
    wp_dirty(ctx);
    if (!wp_read(ctx)) {
        sl_winpick_close(ctx);
        return;
    }
    wp_dirty(ctx);
}

// ------------------------------------------------------------ drawing

static uint32_t wp_rgb(const sl_ui_color_t *c) { return (uint32_t)c->r << 16 | (uint32_t)c->g << 8 | c->b; }

// A name on the middle of its pill; more: a second word after it, quieter.
static void wp_label(sl_ctx_t *ctx, const sl_target_t *t, uint32_t x, uint32_t y, uint32_t w, const char *name, const char *more,
                     uint8_t front, uint8_t hot) {
    const sl_ui_color_t *ink = sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY), *soft = sl_ui_runtime_color(SL_UI_COLOR_TEXT_SECONDARY);
    const slsk_entry_t *fe = sl_skin_find(&ctx->skin, "ui-14");
    const slsk_font_t *f = fe ? sl_skin_font(&ctx->skin, fe) : sl_ui_ctx_face(ctx);
    if (front) sl_ui_ctx_surface(ctx, SL_UI_SURF_NIGHT_FLAT, x, y, w, WP_LABEL_H, WP_LABEL_R);
    else if (hot) sl_clip_box(t, (int32_t)x, (int32_t)y, w, WP_LABEL_H, WP_LABEL_R, wp_rgb(ink), 16u);
    if (!f) return;
    uint32_t mw = more ? sl_text_width(f, more) + 6u : 0u;
    char s[64];
    snprintf(s, sizeof(s), "%s", name);
    sl_text_cut_middle(f, s, sizeof(s), w > mw + 16u ? w - mw - 16u : 1u);
    uint32_t nw = sl_text_width(f, s);
    int32_t tx = (int32_t)(x + w / 2u) - (int32_t)(nw + mw) / 2, base = (int32_t)(y + WP_LABEL_H / 2u) + (f->ascent - f->descent) / 2;
    if (front) sl_text_draw(t, f, tx, base, s, 0xEA, 0xF4, 0xFF);
    else sl_text_draw(t, f, tx, base, s, ink->r, ink->g, ink->b);
    if (more) sl_text_draw(t, f, tx + (int32_t)nw + 6, base, more, soft->r, soft->g, soft->b);
}

static void wp_draw_rect(uint32_t rx, uint32_t ry, uint32_t rw, uint32_t rh, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    const sl_ui_color_t *ink = sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY), *neon = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    const sl_ui_color_t *bg = sl_ui_runtime_color(SL_UI_COLOR_BG_PANEL);
    uint8_t night = sl_ui_runtime_night();
    sl_clip_set(ctx, rx, ry, rw, rh);
    sl_target_t t = sl_target_from_ctx(ctx);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, g_wp.x, g_wp.y, g_wp.w, g_wp.h, WP_R);
    for (size_t i = 0u; i < wp_cells(); i++) {
        uint32_t x, y, w = wp_cell_w(i);
        uint8_t hot = g_wp.sel == (int32_t)i;
        wp_cell(i, &x, &y);
        if (i >= g_wp.n) {   // "New"
            sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, x, y, w, WP_H, WP_THUMB_R);
            if (hot) {
                sl_clip_box(&t, (int32_t)x - 2, (int32_t)y - 2, w + 4u, WP_H + 4u, WP_THUMB_R + 2u, wp_rgb(neon), 255u);
                sl_clip_box(&t, (int32_t)x, (int32_t)y, w, WP_H, WP_THUMB_R, wp_rgb(bg), 255u);
            }
            // the accent, dark enough to be seen by day
            uint32_t c = night ? wp_rgb(neon)
                               : (uint32_t)(neon->r / 8u) << 16 | (uint32_t)(neon->g * 9u / 20u) << 8 | (uint32_t)(neon->b * 51u / 100u);
            if (!night && neon->r > neon->b) c = wp_rgb(ink);   // a warm accent darkened so is no colour of its theme
            int32_t mx = (int32_t)(x + w / 2u), my = (int32_t)(y + WP_H / 2u);
            sl_clip_box(&t, mx - (int32_t)WP_NEW_PLUS / 2, my - 1, WP_NEW_PLUS, 2u, 1u, c, 255u);
            sl_clip_box(&t, mx - 1, my - (int32_t)WP_NEW_PLUS / 2, 2u, WP_NEW_PLUS, 1u, c, 255u);
            wp_label(ctx, &t, x, y + WP_LABEL_Y, w, sl_tr("apps.windows.new"), NULL, 0u, hot);
            continue;
        }
        if (hot) sl_clip_box(&t, (int32_t)x - 2, (int32_t)y - 2, w + 4u, WP_H + 4u, WP_THUMB_R + 2u, wp_rgb(neon), 255u);
        if (g_wp.have[i]) {
            sl_clip_thumb_t th = { g_wp.px + i * WP_W * WP_H, WP_W, WP_H, 0u };
            sl_clip_thumb_draw(&t, &th, (int32_t)x, (int32_t)y, w, WP_H, WP_THUMB_R + 2u, night);
        } else {   // it has not drawn yet
            sl_clip_box(&t, (int32_t)x, (int32_t)y, w, WP_H, WP_THUMB_R, 0x111626u, 255u);
        }
        if (hot) {
            uint32_t cx = x + w - WP_X_IN - WP_X, cy = y + WP_X_IN;
            sl_clip_box(&t, (int32_t)cx, (int32_t)cy, WP_X, WP_X, WP_X / 2u, wp_rgb(bg), 255u);
            const slsk_entry_t *m = sl_skin_find(&ctx->skin, "win-close");
            if (m) sl_blit_mask(&t, sl_skin_data(&ctx->skin, m), m->width, m->height, m->width,
                                (int32_t)(cx + WP_X / 2u) - (int32_t)m->width / 2, (int32_t)(cy + WP_X / 2u) - (int32_t)m->height / 2,
                                ink->r, ink->g, ink->b, 255u);
        }
        wp_label(ctx, &t, x, y + WP_LABEL_Y, w, g_wp.title[i], g_wp.down[i] ? sl_tr("apps.windows.down") : NULL, g_wp.front[i], hot);
    }
    sl_clip_clear(ctx);
}

void sl_winpick_render(sl_ctx_t *ctx) {
    if (!ctx || !g_wp.open) return;
    uint32_t x = g_wp.x > WP_REACH ? g_wp.x - WP_REACH : 0u, y = g_wp.y > WP_REACH ? g_wp.y - WP_REACH : 0u;
    sl_dirty_for_each_intersection(x, y, g_wp.w + 2u * WP_REACH, g_wp.h + 2u * WP_REACH, wp_draw_rect, ctx);
}
