// The Guide button's panel: see guide.h.
#include "render/skin_metrics.h"
#include "guide.h"

#include "desktop.h"
#include "artemis.h"
#include "gamepad.h"
#include "pad_hint.h"
#include "i18n.h"
#include "sysmenu.h"
#include "render/pixels.h"
#include "ui_sdk.h"

#include <stdio.h>
#include <string.h>

// The guide's measures (docs/skin-colors-plan.md, phase 14): soft's, or the
// skin's "metrics guide" when it has them (sl_skin_metrics_guide).
static struct {
    uint32_t m;
    uint32_t w;
    uint32_t px;
    uint32_t py;
    uint32_t row;
    uint32_t row_gap;
    uint32_t tile;
    uint32_t tile_gap;
    uint32_t veil;
    uint32_t label_h;
} g_m_guide = { 28u, 460u, 28u, 30u, 60u, 6u, 60u, 14u, 140u, 16u };
void sl_skin_metrics_guide(const sl_skin_t *skin) {
    static const sl_mbind_t b[] = {
        { "m", &g_m_guide.m, 28, 0 },
        { "w", &g_m_guide.w, 460, 0 },
        { "px", &g_m_guide.px, 28, 0 },
        { "py", &g_m_guide.py, 30, 0 },
        { "row", &g_m_guide.row, 60, 0 },
        { "row_gap", &g_m_guide.row_gap, 6, 0 },
        { "tile_gap", &g_m_guide.tile_gap, 14, 0 },
        { "veil", &g_m_guide.veil, 140, 0 },
        { "label_h", &g_m_guide.label_h, 16, 0 },
    };
    sl_metrics_bind(skin, "guide", b, sizeof(b) / sizeof(b[0]));
    g_m_guide.tile = sl_skin_shape_size(skin, "dock-blank", 0, 60u);   // the dock's tiles
}

#define GD_M g_m_guide.m   // from the screen's edges
#define GD_W g_m_guide.w
#define GD_PX g_m_guide.px   // inside, left and right
#define GD_PY g_m_guide.py   // inside, top and bottom
#define GD_ROW g_m_guide.row
#define GD_ROW_GAP g_m_guide.row_gap
#define GD_TILE g_m_guide.tile
#define GD_TILE_GAP g_m_guide.tile_gap
#define GD_APPS_MAX 5u
#define GD_VEIL g_m_guide.veil
#define GD_LABEL_H g_m_guide.label_h

// The pieces (their focus.h index under SL_FOCUS_SRC_GUIDE)
enum { GD_CLOSE = 0, GD_DESKTOP = 1, GD_VOL = 2, GD_OFF = 3, GD_RESTART = 4, GD_HUB = 5, GD_APP0 = 8 };

typedef struct {
    uint32_t px, py, pw, ph;
    uint32_t x0, iw;                 // the inside
    uint32_t head_y;
    uint32_t nrows;
    uint8_t row_id[3];
    uint32_t row_y[3];
    uint8_t hub_on, hub_shown;
    size_t apps[GD_APPS_MAX];
    uint32_t napps, apps_label_y, apps_y;
    uint32_t vol_label_y, vol_y;     // the bar's row (GD_ROW / 2 high)
    uint32_t pad_y;                  // the controller's line (0: none)
    uint32_t btn_y, hint_y;
    const char *front;
} gd_layout_t;

static struct {
    uint8_t open;
    int hover;                       // the piece under the pointer, -1
    const slsk_font_t *row_f, *small_f, *title_f, *mono_f, *hint_f;
    const slsk_entry_t *logo, *close_g, *min_g, *vol_g, *hub_g;
} g_gd = { .hover = -1 };

static int gd_fonts(sl_ctx_t *ctx) {
    static uint32_t seen;   // the skin of the lookups (sl_skin_stale)
    if (sl_skin_stale(&seen)) g_gd.row_f = NULL;
    if (g_gd.row_f) return 1;
    if (!ctx->skin_loaded) return 0;
    const char *names[5] = { "ui-18-mid", "ui-12", "ui-20-mid", "mono-16", "ui-14" };
    const slsk_font_t *f[5];
    for (int i = 0; i < 5; i++) {
        const slsk_entry_t *e = sl_skin_find(&ctx->skin, names[i]);
        if (!e) return 0;
        f[i] = sl_skin_font(&ctx->skin, e);
    }
    g_gd.row_f = f[0];
    g_gd.small_f = f[1];
    g_gd.title_f = f[2];
    g_gd.mono_f = f[3];
    g_gd.hint_f = f[4];
    g_gd.logo = sl_skin_find(&ctx->skin, "bar-logo");
    g_gd.close_g = sl_skin_find(&ctx->skin, "win-close");
    g_gd.min_g = sl_skin_find(&ctx->skin, "win-min");
    g_gd.vol_g = sl_skin_find(&ctx->skin, "bar-volume");
    g_gd.hub_g = sl_skin_find(&ctx->skin, "hub-pad");
    return 1;
}

static void gd_layout(const sl_ctx_t *ctx, gd_layout_t *L) {
    memset(L, 0, sizeof(*L));
    L->px = GD_M;
    L->py = GD_M;
    L->pw = GD_W;
    L->ph = ctx->fb.height > 2u * GD_M ? ctx->fb.height - 2u * GD_M : ctx->fb.height;
    L->x0 = L->px + GD_PX;
    L->iw = L->pw - 2u * GD_PX;
    L->front = sl_windows_front_title();
    size_t all[16];
    size_t n = sl_windows_guide_apps(all, 16u);
    L->napps = (uint32_t)(n < GD_APPS_MAX ? n : GD_APPS_MAX);
    for (uint32_t i = 0u; i < L->napps; i++) L->apps[i] = all[i];
    uint32_t y = L->py + GD_PY;
    L->head_y = y;
    y += 30u + 18u;
    // Artemis first: into it from the desktop, back to it over an app opened from it
    L->hub_on = (uint8_t)sl_hub_on();
    L->hub_shown = (uint8_t)sl_hub_shown((sl_ctx_t *)ctx);
    if (L->hub_shown) L->front = NULL;   // the windows are under it
    if (!L->hub_shown) {
        L->row_id[L->nrows] = GD_HUB;
        L->row_y[L->nrows++] = y;
        y += GD_ROW + GD_ROW_GAP;
    }
    if (L->front) {
        L->row_id[L->nrows] = GD_CLOSE;
        L->row_y[L->nrows++] = y;
        y += GD_ROW + GD_ROW_GAP;
    }
    if (n || L->hub_on) {
        L->row_id[L->nrows] = GD_DESKTOP;
        L->row_y[L->nrows++] = y;
        y += GD_ROW + GD_ROW_GAP;
    }
    y += 12u;
    if (L->napps) {
        L->apps_label_y = y;
        y += GD_LABEL_H + 10u;
        L->apps_y = y;
        y += GD_TILE + 18u;
    }
    L->vol_label_y = y;
    y += GD_LABEL_H + 10u;
    L->vol_y = y;
    y += GD_ROW / 2u + 18u;
    L->pad_y = y;
    L->hint_y = L->py + L->ph - GD_PY - 28u;
    L->btn_y = L->hint_y - 18u - GD_ROW;
}

// The pieces with their rectangles (also the ring's).
static int gd_piece_rect(const gd_layout_t *L, int id, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (id == GD_CLOSE || id == GD_DESKTOP || id == GD_HUB) {
        for (uint32_t i = 0u; i < L->nrows; i++) {
            if (L->row_id[i] != id) continue;
            *x = L->x0;
            *y = L->row_y[i];
            *w = L->iw;
            *h = GD_ROW;
            return 1;
        }
        return 0;
    }
    if (id == GD_VOL) {
        *x = L->x0;
        *y = L->vol_y;
        *w = L->iw;
        *h = GD_ROW / 2u;
        return 1;
    }
    if (id == GD_OFF || id == GD_RESTART) {
        uint32_t bw = (L->iw - 14u) / 2u;
        *x = L->x0 + (id == GD_RESTART ? bw + 14u : 0u);
        *y = L->btn_y;
        *w = bw;
        *h = GD_ROW;
        return 1;
    }
    if (id >= GD_APP0 && (uint32_t)(id - GD_APP0) < L->napps) {
        *x = L->x0 + (uint32_t)(id - GD_APP0) * (GD_TILE + GD_TILE_GAP);
        *y = L->apps_y;
        *w = GD_TILE;
        *h = GD_TILE;
        return 1;
    }
    return 0;
}

static int gd_piece_at(const gd_layout_t *L, uint32_t px, uint32_t py) {
    static const int fixed[] = { GD_HUB, GD_CLOSE, GD_DESKTOP, GD_VOL, GD_OFF, GD_RESTART };
    for (size_t i = 0u; i < sizeof(fixed) / sizeof(fixed[0]); i++) {
        uint32_t x, y, w, h;
        if (gd_piece_rect(L, fixed[i], &x, &y, &w, &h) && px >= x && px < x + w && py >= y && py < y + h) return fixed[i];
    }
    for (uint32_t k = 0u; k < L->napps; k++) {
        uint32_t x, y, w, h;
        if (gd_piece_rect(L, GD_APP0 + (int)k, &x, &y, &w, &h) && px >= x && px < x + w && py >= y && py < y + h)
            return GD_APP0 + (int)k;
    }
    return -1;
}

static void gd_dirty_panel(sl_ctx_t *ctx) {
    gd_layout_t L;
    gd_layout(ctx, &L);
    sl_dirty_add(ctx, L.px > 24u ? L.px - 24u : 0u, L.py > 24u ? L.py - 24u : 0u, L.pw + 48u, L.ph + 48u);
}

static void gd_set_open(sl_ctx_t *ctx, int open) {
    if ((uint8_t)(open ? 1u : 0u) == g_gd.open) return;
    g_gd.open = open ? 1u : 0u;
    g_gd.hover = -1;
    sl_gamepad_set_panel(open);
    sl_dirty_add(ctx, 0u, 0u, ctx->fb.width, ctx->fb.height);   // the veil comes or goes
    printf("starlight: guide panel %s\n", open ? "open" : "closed");
}

void sl_guide_toggle(sl_ctx_t *ctx) {
    if (ctx) gd_set_open(ctx, !g_gd.open);
}

int sl_guide_open(void) {
    return g_gd.open;
}

static void gd_volume_at(sl_ctx_t *ctx, const gd_layout_t *L, uint32_t x) {
    uint32_t bx = L->x0 + 34u, bw = L->iw - 34u - 44u;
    int32_t v = x <= bx ? 0 : x >= bx + bw ? 100 : (int32_t)((x - bx) * 100u / bw);
    sl_desk_volume_set_level(ctx, v, 1u);
    gd_dirty_panel(ctx);
}

int sl_guide_handle_click(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (!ctx || !g_gd.open) return 0;
    gd_layout_t L;
    gd_layout(ctx, &L);
    if (x < L.px || x >= L.px + L.pw || y < L.py || y >= L.py + L.ph) {
        gd_set_open(ctx, 0);   // a click outside closes it, and does nothing else
        return 1;
    }
    int id = gd_piece_at(&L, x, y);
    if (id == GD_VOL) {
        gd_volume_at(ctx, &L, x);
        return 1;
    }
    if (id < 0) return 1;
    gd_set_open(ctx, 0);
    if (id == GD_CLOSE) sl_windows_key_close(ctx);
    else if (id == GD_HUB) {
        sl_hub_set(ctx, 1);
        sl_hub_app_down(ctx);   // the app in full screen goes down: Artemis shows
    } else if (id == GD_DESKTOP && L.hub_on) sl_hub_set(ctx, 0);
    else if (id == GD_DESKTOP) sl_windows_guide_desktop(ctx);
    else if (id == GD_OFF || id == GD_RESTART) sl_sysmenu_ask_power(ctx, id == GD_RESTART);
    else if (id >= GD_APP0) sl_windows_guide_front(ctx, L.apps[id - GD_APP0]);
    return 1;
}

int sl_guide_handle_key(sl_ctx_t *ctx, const peos_input_event_t *ev) {
    if (!ctx || !ev || !g_gd.open) return 0;
    if (ev->pressed && ev->code == PEOS_KEY_ESC) gd_set_open(ctx, 0);
    return 1;
}

int sl_guide_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (!ctx || !g_gd.open) return -1;
    gd_layout_t L;
    gd_layout(ctx, &L);
    int id = gd_piece_at(&L, x, y);
    if (id != g_gd.hover) {
        g_gd.hover = id;
        gd_dirty_panel(ctx);
    }
    return id >= 0 ? SL_CUR_HAND : SL_CUR_ARROW;
}

int sl_guide_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l) {
    if (!ctx || !l || !g_gd.open) return 0;
    gd_layout_t L;
    gd_layout(ctx, &L);
    static const int order[] = { GD_HUB, GD_CLOSE, GD_DESKTOP };
    for (size_t i = 0u; i < 3u; i++) {
        uint32_t x, y, w, h;
        if (gd_piece_rect(&L, order[i], &x, &y, &w, &h))
            sl_focus_add(l, (int32_t)x, (int32_t)y, w, h, GD_ROW / 2u, 2u, SL_FOCUS_ID(SL_FOCUS_SRC_GUIDE, (uint32_t)order[i]));
    }
    for (uint32_t k = 0u; k < L.napps; k++) {
        uint32_t x = 0u, y = 0u, w = 0u, h = 0u;
        if (!gd_piece_rect(&L, GD_APP0 + (int)k, &x, &y, &w, &h)) continue;
        sl_focus_add(l, (int32_t)x, (int32_t)y, w, h, 18u, 6u, SL_FOCUS_ID(SL_FOCUS_SRC_GUIDE, GD_APP0 + k));
    }
    static const int rest[] = { GD_VOL, GD_OFF, GD_RESTART };
    for (size_t i = 0u; i < 3u; i++) {
        uint32_t x, y, w, h;
        if (gd_piece_rect(&L, rest[i], &x, &y, &w, &h))
            sl_focus_add(l, (int32_t)x, (int32_t)y, w, h, h / 2u, 3u, SL_FOCUS_ID(SL_FOCUS_SRC_GUIDE, (uint32_t)rest[i]));
    }
    return 1;
}

int sl_guide_adjust(sl_ctx_t *ctx, uint32_t id, int step) {
    if (!ctx || !g_gd.open || id != SL_FOCUS_ID(SL_FOCUS_SRC_GUIDE, GD_VOL)) return 0;
    int32_t v = sl_desk_volume_level() + step;
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    sl_desk_volume_set_level(ctx, v, 1u);
    printf("starlight: guide panel: volume %d\n", (int)v);
    gd_dirty_panel(ctx);
    return 1;
}

// --- drawing -------------------------------------------------------------------

// Text and glyphs centred on the line cy (the font's ascent and descent, as
// the dock's tiles do), so that every piece of a row sits on its middle.
static void gd_text(sl_target_t *t, const slsk_font_t *f, int32_t x, int32_t cy, const char *s, sl_ui_color_token_t tok) {
    const sl_ui_color_t *c = sl_ui_runtime_color(tok);
    sl_text_draw(t, f, x, cy + (f->ascent - f->descent) / 2, s, c->r, c->g, c->b);
}

static void gd_mask(sl_ctx_t *ctx, sl_target_t *t, const slsk_entry_t *e, int32_t x, int32_t cy, sl_ui_color_token_t tok) {
    if (!e) return;
    const sl_ui_color_t *c = sl_ui_runtime_color(tok);
    sl_blit_mask(t, sl_skin_data(&ctx->skin, e), e->width, e->height, e->width, x, cy - (int32_t)e->height / 2, c->r,
                 c->g, c->b, 255u);
}

static void gd_upper(char *out, size_t cap, const char *s) {
    size_t i = 0u;
    for (; s[i] && i + 1u < cap; i++) out[i] = (s[i] >= 'a' && s[i] <= 'z') ? (char)(s[i] - 32) : s[i];
    out[i] = '\0';
}

// A key (pad_hint.h: the same symbols everywhere) and what it does.
static void gd_hint(sl_ctx_t *ctx, sl_target_t *t, int32_t *x, int32_t y, sl_pad_hint_t key, const char *what) {
    int32_t kw = (int32_t)sl_pad_hint_draw(ctx, t, key, *x, y + 14);
    gd_text(t, g_gd.hint_f, *x + kw + 8, y + 14, what, SL_UI_COLOR_TEXT_SECONDARY);
    *x += kw + 8 + (int32_t)sl_text_width(g_gd.hint_f, what) + 22;
}

static void gd_draw_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    sl_clip_set(ctx, x, y, w, h);
    sl_target_t t = sl_target_from_ctx(ctx);
    const sl_ui_color_t *veil = sl_ui_runtime_color(SL_UI_COLOR_ACCENT);
    sl_fill_rect_a(ctx, x, y, w, h, veil->r, veil->g, veil->b, GD_VEIL);
    gd_layout_t L;
    gd_layout(ctx, &L);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, L.px, L.py, L.pw, L.ph, 40u);

    // the head: the sun, the app in front (or Starlight), the time
    int32_t hc = (int32_t)L.head_y + 15;   // the head's middle
    gd_mask(ctx, &t, g_gd.logo, (int32_t)L.x0, hc, SL_UI_COLOR_TEXT_PRIMARY);
    gd_text(&t, g_gd.title_f, (int32_t)L.x0 + 40, hc, L.front ? L.front : "Starlight", SL_UI_COLOR_TEXT_PRIMARY);
    char hhmm[8];
    sl_desk_local_hhmm(ctx, hhmm, sizeof(hhmm));
    gd_text(&t, g_gd.mono_f, (int32_t)(L.x0 + L.iw - sl_text_width(g_gd.mono_f, hhmm)), hc, hhmm,
            SL_UI_COLOR_TEXT_PRIMARY);

    // the rows
    for (uint32_t i = 0u; i < L.nrows; i++) {
        int id = L.row_id[i];
        uint32_t ry = L.row_y[i];
        if (g_gd.hover == id) sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED_HI, L.x0, ry, L.iw, GD_ROW, GD_ROW / 2u);
        char label[96];
        if (id == GD_CLOSE) snprintf(label, sizeof(label), sl_tr("guide.close"), L.front);
        else if (id == GD_HUB) snprintf(label, sizeof(label), "%s", sl_tr(L.hub_on ? "guide.hub_back" : "guide.hub"));
        else snprintf(label, sizeof(label), "%s", sl_tr("guide.desktop"));
        int32_t rc = (int32_t)(ry + GD_ROW / 2u);
        if (id == GD_HUB) gd_mask(ctx, &t, g_gd.hub_g, (int32_t)L.x0 + 16, rc, SL_UI_COLOR_TEXT_PRIMARY);
        else gd_mask(ctx, &t, id == GD_CLOSE ? g_gd.close_g : g_gd.min_g, (int32_t)L.x0 + 22, rc, SL_UI_COLOR_TEXT_PRIMARY);
        gd_text(&t, g_gd.row_f, (int32_t)L.x0 + 52, rc, label, SL_UI_COLOR_TEXT_PRIMARY);
    }

    // the open apps
    if (L.napps) {
        char up[48];
        gd_upper(up, sizeof(up), sl_tr("guide.apps"));
        gd_text(&t, g_gd.small_f, (int32_t)L.x0, (int32_t)(L.apps_label_y + GD_LABEL_H / 2u), up, SL_UI_COLOR_TEXT_SECONDARY);
        for (uint32_t k = 0u; k < L.napps; k++) {
            uint32_t ax = L.x0 + k * (GD_TILE + GD_TILE_GAP);
            sl_windows_guide_draw_app(ctx, &t, L.apps[k], g_gd.hover == GD_APP0 + (int)k, (int32_t)ax, (int32_t)L.apps_y);
        }
    }

    // the volume
    {
        char up[48];
        gd_upper(up, sizeof(up), sl_tr("guide.volume"));
        gd_text(&t, g_gd.small_f, (int32_t)L.x0, (int32_t)(L.vol_label_y + GD_LABEL_H / 2u), up, SL_UI_COLOR_TEXT_SECONDARY);
        int32_t vc = (int32_t)(L.vol_y + GD_ROW / 4u);   // the volume row's middle
        uint32_t by = (uint32_t)vc - 7u;
        gd_mask(ctx, &t, g_gd.vol_g, (int32_t)L.x0, vc, SL_UI_COLOR_TEXT_PRIMARY);
        uint32_t bx = L.x0 + 34u, bw = L.iw - 34u - 44u;
        int32_t v = sl_desk_volume_level();
        sl_ui_ctx_surface(ctx, SL_UI_SURF_INSET, bx, by, bw, 14u, 7u);
        uint32_t fw = (uint32_t)(v < 0 ? 0 : v > 100 ? 100 : v) * bw / 100u;
        if (fw >= 14u) sl_ui_ctx_surface(ctx, SL_UI_SURF_NIGHT_FLAT, bx, by, fw, 14u, 7u);
        char num[8];
        snprintf(num, sizeof(num), "%d", (int)v);
        gd_text(&t, g_gd.mono_f, (int32_t)(L.x0 + L.iw - sl_text_width(g_gd.mono_f, num)), vc, num,
                SL_UI_COLOR_TEXT_PRIMARY);
    }

    // the controller
    {
        char line[96];
        if (sl_gamepad_describe(line, sizeof(line), sl_tr("guide.battery"), sl_tr("guide.controller"), "Bluetooth", "USB"))
            gd_text(&t, g_gd.hint_f, (int32_t)L.x0, (int32_t)L.pad_y + 11, line, SL_UI_COLOR_TEXT_SECONDARY);
    }

    // power off, restart
    for (int b = 0; b < 2; b++) {
        int id = b ? GD_RESTART : GD_OFF;
        uint32_t bx, by, bw, bh;
        (void)gd_piece_rect(&L, id, &bx, &by, &bw, &bh);
        sl_ui_ctx_surface(ctx, g_gd.hover == id ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED, bx, by, bw, bh, bh / 2u);
        const char *s = sl_tr(b ? "menu.restart" : "menu.shutdown");
        int32_t tw = (int32_t)sl_text_width(g_gd.row_f, s);
        gd_text(&t, g_gd.row_f, (int32_t)(bx + bw / 2u) - tw / 2, (int32_t)(by + bh / 2u), s, SL_UI_COLOR_TEXT_PRIMARY);
    }

    // what the buttons do
    int32_t hx = (int32_t)L.x0;
    gd_hint(ctx, &t, &hx, (int32_t)L.hint_y, SL_PAD_HINT_CONFIRM, sl_tr("guide.choose"));
    gd_hint(ctx, &t, &hx, (int32_t)L.hint_y, SL_PAD_HINT_BACK, sl_tr(L.front ? "guide.back" : "common.close"));
    sl_clip_clear(ctx);
}

void sl_guide_render(sl_ctx_t *ctx) {
    if (!ctx || !g_gd.open || !gd_fonts(ctx)) return;
    sl_dirty_for_each_intersection(0u, 0u, ctx->fb.width, ctx->fb.height, gd_draw_rect, ctx);
}
