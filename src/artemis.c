// Artemis: see artemis.h. The measures are the design's (1440 x 900,
// design/starlight-gamepad/source/Main, TutteLeApp, PaginaApp); on a lower
// screen the covers shrink so that every row still fits.
#include "render/skin_metrics.h"
#include "artemis.h"

#include "app_host.h"
#include "desktop.h"
#include "gamepad.h"
#include "i18n.h"
#include "keyboard_layout.h"
#include "osk.h"
#include "pad_hint.h"
#include "render/pixels.h"
#include "resources.h"
#include "sysmenu.h"
#include "ui_sdk.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

// The artemis's measures (docs/skin-colors-plan.md, phase 14): soft's, or the
// skin's "metrics artemis" when it has them (sl_skin_metrics_artemis).
static struct {
    uint32_t m;
    uint32_t head_h;
    uint32_t caps_h;
    uint32_t cover_w;
    uint32_t cover_h;
    uint32_t cover_sw;
    uint32_t cover_sh;
    uint32_t cover_gap;
    uint32_t tile;
    uint32_t tile_gap;
    uint32_t all_w;
    uint32_t quick_h;
    uint32_t quick_gap;
    uint32_t big;
    uint32_t grid_x;
    uint32_t grid_top;
    uint32_t grid_pitch;
    uint32_t hint_bottom;
    uint32_t btn;
    uint32_t ring_pad;
} g_m_artemis = { 72u, 84u, 16u, 232u, 309u, 200u, 267u, 40u, 104u, 28u, 184u, 64u, 22u, 132u, 96u, 206u, 208u, 30u, 30u, 7u };
void sl_skin_metrics_artemis(const sl_skin_t *skin) {
    static const sl_mbind_t b[] = {
        { "m", &g_m_artemis.m, 72, 0 },
        { "head_h", &g_m_artemis.head_h, 84, 0 },
        { "caps_h", &g_m_artemis.caps_h, 16, 0 },
        { "cover_w", &g_m_artemis.cover_w, 232, 0 },
        { "cover_h", &g_m_artemis.cover_h, 309, 0 },
        { "cover_sw", &g_m_artemis.cover_sw, 200, 0 },
        { "cover_sh", &g_m_artemis.cover_sh, 267, 0 },
        { "cover_gap", &g_m_artemis.cover_gap, 40, 0 },
        { "tile_gap", &g_m_artemis.tile_gap, 28, 0 },
        { "all_w", &g_m_artemis.all_w, 184, 0 },
        { "quick_h", &g_m_artemis.quick_h, 64, 0 },
        { "quick_gap", &g_m_artemis.quick_gap, 22, 0 },
        { "grid_x", &g_m_artemis.grid_x, 96, 0 },
        { "grid_top", &g_m_artemis.grid_top, 206, 0 },
        { "grid_pitch", &g_m_artemis.grid_pitch, 208, 0 },
        { "hint_bottom", &g_m_artemis.hint_bottom, 30, 0 },
        { "btn", &g_m_artemis.btn, 30, 0 },
        { "ring_pad", &g_m_artemis.ring_pad, 7, 0 },
    };
    sl_metrics_bind(skin, "artemis", b, sizeof(b) / sizeof(b[0]));
    g_m_artemis.tile = sl_skin_shape_size(skin, "hub-blank", 0, 104u);
    g_m_artemis.big = sl_skin_shape_size(skin, "hub-big-blank", 0, 132u);
}

#define GH_M g_m_artemis.m   // the left and right margin
#define GH_HEAD_H g_m_artemis.head_h
#define GH_CAPS_H g_m_artemis.caps_h   // a caps label's line
#define GH_COVER_W g_m_artemis.cover_w   // the chosen cover
#define GH_COVER_H g_m_artemis.cover_h
#define GH_COVER_SW g_m_artemis.cover_sw   // the others
#define GH_COVER_SH g_m_artemis.cover_sh
#define GH_COVER_GAP g_m_artemis.cover_gap
#define GH_TILE g_m_artemis.tile   // the row of apps
#define GH_TILE_GAP g_m_artemis.tile_gap
#define GH_ALL_W g_m_artemis.all_w
#define GH_QUICK_H g_m_artemis.quick_h
#define GH_QUICK_GAP g_m_artemis.quick_gap
#define GH_BIG g_m_artemis.big   // all the apps
#define GH_GRID_X g_m_artemis.grid_x
#define GH_GRID_TOP g_m_artemis.grid_top
#define GH_GRID_COLS 7u
#define GH_GRID_PITCH g_m_artemis.grid_pitch   // tile, label, gap
#define GH_HINT_BOTTOM g_m_artemis.hint_bottom
#define GH_BTN g_m_artemis.btn
#define GH_RING_PAD g_m_artemis.ring_pad   // the design's outline-offset
#define GH_RECENT 8u
#define GH_APPS 128u

enum { GH_HOME = 0, GH_ALL, GH_PAGE };
// The pieces: SL_FOCUS_ID(SL_FOCUS_SRC_HUB, section << 8 | index)
enum { GS_COVER = 1, GS_ROW, GS_QUICK, GS_CAT, GS_SEARCH, GS_GRID, GS_ACT };
enum { GQ_WIFI = 0, GQ_SOUND, GQ_PAD, GQ_SCREEN, GQ_DESKTOP, GQ_POWER, GQ_COUNT };
#define GH_ID(sec, k) SL_FOCUS_ID(SL_FOCUS_SRC_HUB, ((uint32_t)(sec) << 8) | ((uint32_t)(k) & 0xFFu))
#define GH_SEC(id) (((id) >> 8) & 0xFFu)
#define GH_IDX(id) ((id) & 0xFFu)

static struct {
    uint8_t on, shown, screen, back;   // back: the screen B returns to from the page
    size_t page_app;
    uint8_t cat;
    char query[48];
    uint8_t typing, shift;
    uint32_t scroll;                   // all the apps: the first row shown
    uint32_t ring_seen;
    uint32_t hover;                    // the piece under the mouse (its id), 0
    uint32_t ring_last;                // the ring's last piece in Artemis: back there when it shows again
    uint32_t ring_screen[3];           // ... and on each screen: back there when B returns to it
    char recent[GH_RECENT][160];
    uint8_t opening;                   // an app asked to open from Artemis: its window goes to full screen
    const void *tell_fs;               // a window put in full screen as it opened: told once its app is ready
    const slsk_font_t *f_title, *f_mono15, *f_17, *f_mono20, *f_caps, *f_19m, *f_15s, *f_16, *f_18, *f_18m, *f_64,
        *f_20, *f_btn, *f_mono16;
    const slsk_entry_t *g_logo, *g_pad22, *g_wifi22, *g_vol22, *g_play, *g_grid, *g_chev, *g_search,
        *g_quick[GQ_COUNT], *g_dot;
} g_gh;

// --- fonts and colours --------------------------------------------------------

static const slsk_font_t *gh_font(sl_ctx_t *ctx, const char *name) {
    const slsk_entry_t *e = sl_skin_find(&ctx->skin, name);
    return e ? sl_skin_font(&ctx->skin, e) : NULL;
}

static int gh_load(sl_ctx_t *ctx) {
    static uint32_t seen;   // the skin of the lookups (sl_skin_stale)
    if (sl_skin_stale(&seen)) g_gh.f_title = NULL;
    if (g_gh.f_title) return 1;
    if (!ctx->skin_loaded) return 0;
    g_gh.f_title = gh_font(ctx, "ui-22-mid");
    g_gh.f_mono15 = gh_font(ctx, "mono-15");
    g_gh.f_17 = gh_font(ctx, "ui-17");
    g_gh.f_mono20 = gh_font(ctx, "mono-20");
    g_gh.f_caps = gh_font(ctx, "ui-13");
    g_gh.f_19m = gh_font(ctx, "ui-19-mid");
    g_gh.f_15s = gh_font(ctx, "ui-15-semi");
    g_gh.f_16 = gh_font(ctx, "ui-16");
    g_gh.f_18 = gh_font(ctx, "ui-18");
    g_gh.f_18m = gh_font(ctx, "ui-18-mid");
    g_gh.f_64 = gh_font(ctx, "ui-64-light");
    g_gh.f_20 = gh_font(ctx, "ui-20");
    g_gh.f_btn = gh_font(ctx, "ui-13-semi");
    g_gh.f_mono16 = gh_font(ctx, "mono-16");
    const slsk_font_t *all[] = { g_gh.f_title, g_gh.f_mono15, g_gh.f_17, g_gh.f_mono20, g_gh.f_caps, g_gh.f_19m,
                                 g_gh.f_15s, g_gh.f_16, g_gh.f_18, g_gh.f_18m, g_gh.f_64, g_gh.f_20, g_gh.f_btn,
                                 g_gh.f_mono16 };
    for (size_t i = 0u; i < sizeof(all) / sizeof(all[0]); i++) {
        if (!all[i]) {
            g_gh.f_title = NULL;
            return 0;
        }
    }
    g_gh.g_logo = sl_skin_find(&ctx->skin, "bar-logo");   // PeOS's sun, as in the Guide panel (the user's choice, 2026-12-10)
    g_gh.g_pad22 = sl_skin_find(&ctx->skin, "hub-pad-22");
    g_gh.g_wifi22 = sl_skin_find(&ctx->skin, "hub-wifi-22");
    g_gh.g_vol22 = sl_skin_find(&ctx->skin, "hub-vol-22");
    g_gh.g_play = sl_skin_find(&ctx->skin, "hub-play");
    g_gh.g_grid = sl_skin_find(&ctx->skin, "hub-grid");
    g_gh.g_chev = sl_skin_find(&ctx->skin, "chev-right");
    g_gh.g_search = sl_skin_find(&ctx->skin, "search-18");
    g_gh.g_dot = sl_skin_find(&ctx->skin, "dot-12");
    static const char *q[GQ_COUNT] = { "hub-wifi", "hub-vol", "hub-pad", "hub-screen", "hub-desktop", "hub-power" };
    for (int i = 0; i < GQ_COUNT; i++) g_gh.g_quick[i] = sl_skin_find(&ctx->skin, q[i]);
    return 1;
}

typedef struct { uint8_t r, g, b; } gh_rgb_t;

static gh_rgb_t gh_col(sl_ui_color_token_t tok) {
    const sl_ui_color_t *c = sl_ui_runtime_color(tok);
    gh_rgb_t o = { c->r, c->g, c->b };
    return o;
}

// Text on the line cy (the font's ascent and descent), from x; its width.
static int32_t gh_text(sl_target_t *t, const slsk_font_t *f, int32_t x, int32_t cy, const char *s, gh_rgb_t c) {
    sl_text_draw(t, f, x, cy + (f->ascent - f->descent) / 2, s, c.r, c.g, c.b);
    return (int32_t)sl_text_width(f, s);
}

static void gh_text_c(sl_target_t *t, const slsk_font_t *f, int32_t cx, int32_t cy, const char *s, gh_rgb_t c) {
    (void)gh_text(t, f, cx - (int32_t)sl_text_width(f, s) / 2, cy, s, c);
}

// A caps label (13 px, letters a tenth of the size apart), from x.
static void gh_caps(sl_target_t *t, int32_t x, int32_t cy, const char *s) {
    gh_rgb_t c = gh_col(SL_UI_COLOR_TEXT_SECONDARY);
    char ch[8];
    for (size_t i = 0u; s[i];) {
        size_t n = 1u;
        unsigned char b = (unsigned char)s[i];
        if (b >= 0xF0u) n = 4u;
        else if (b >= 0xE0u) n = 3u;
        else if (b >= 0xC0u) n = 2u;
        size_t k = 0u;
        for (; k < n && s[i + k]; k++) ch[k] = s[i + k];
        ch[k] = '\0';
        if (k == 1u && ch[0] >= 'a' && ch[0] <= 'z') ch[0] = (char)(ch[0] - 32);
        x += gh_text(t, g_gh.f_caps, x, cy, ch, c) + 1;   // 13 * 0.1
        i += k;
    }
}

static void gh_mask(sl_ctx_t *ctx, sl_target_t *t, const slsk_entry_t *e, int32_t x, int32_t cy, gh_rgb_t c) {
    if (!e) return;
    sl_blit_mask(t, sl_skin_data(&ctx->skin, e), e->width, e->height, e->width, x, cy - (int32_t)e->height / 2, c.r,
                 c.g, c.b, 255u);
}

// --- what is shown --------------------------------------------------------------

static size_t g_apps[GH_APPS];
static size_t g_napps;

// "Used lately" kept between starts (hub.cfg, beside windows.cfg): a
// bundle a line, the latest first. Read once, written when it changes.
#define GH_RECENT_FILE SL_RESOURCE_CONFIG_DIR "/hub.cfg"
static uint8_t g_recent_loaded;

static void gh_recent_load(void) {
    if (g_recent_loaded) return;
    g_recent_loaded = 1u;
    FILE *f = fopen(GH_RECENT_FILE, "r");
    if (!f) return;
    char line[200];
    size_t n = 0u;
    while (n < GH_RECENT && fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len && (line[len - 1u] == '\n' || line[len - 1u] == '\r')) line[--len] = '\0';
        if (!len || line[0] == '#') continue;
        snprintf(g_gh.recent[n++], sizeof(g_gh.recent[0]), "%s", line);
    }
    fclose(f);
}

static void gh_recent_save(void) {
    FILE *f = fopen(GH_RECENT_FILE, "w");   // a read-only disk (the live ISO): for this session only
    if (!f) return;
    fprintf(f, "# Starlight's Artemis: the apps used lately, the latest first\n");
    for (size_t i = 0u; i < GH_RECENT; i++)
        if (g_gh.recent[i][0]) fprintf(f, "%s\n", g_gh.recent[i]);
    fclose(f);
}

static void gh_recent_push(const char *bundle) {
    if (!bundle || !bundle[0]) return;
    gh_recent_load();
    if (strcmp(g_gh.recent[0], bundle) == 0) return;   // already the latest: nothing to write
    size_t at = GH_RECENT - 1u;
    for (size_t i = 0u; i < GH_RECENT; i++) {
        if (strcmp(g_gh.recent[i], bundle) == 0) {
            at = i;
            break;
        }
    }
    for (size_t i = at; i > 0u; i--) memcpy(g_gh.recent[i], g_gh.recent[i - 1u], sizeof(g_gh.recent[0]));
    snprintf(g_gh.recent[0], sizeof(g_gh.recent[0]), "%s", bundle);
    gh_recent_save();
}

// The covers: the apps used lately, then the dock's, then by name.
static size_t gh_covers(size_t *out, size_t cap) {
    gh_recent_load();
    size_t n = 0u;
    for (size_t r = 0u; r < GH_RECENT && n < cap; r++) {
        if (!g_gh.recent[r][0]) continue;
        for (size_t k = 0u; k < g_napps; k++)
            if (strcmp(sl_hub_app_bundle(g_apps[k]), g_gh.recent[r]) == 0) out[n++] = g_apps[k];
    }
    for (int pass = 0; pass < 2; pass++) {
        for (size_t k = 0u; k < g_napps && n < cap; k++) {
            size_t a = g_apps[k];
            if (pass == 0 && !sl_hub_app_in_dock(a)) continue;
            int dup = 0;
            for (size_t j = 0u; j < n; j++) dup |= out[j] == a;
            if (!dup) out[n++] = a;
        }
    }
    return n;
}

// The title contains the search, whatever the case (ASCII letters).
static int gh_match(const char *title, const char *q) {
    size_t n = strlen(q);
    for (const char *p = title; *p; p++) {
        if (strncasecmp(p, q, n) == 0) return 1;
    }
    return n == 0u;
}

// All the apps in the category chosen, matching the search.
static size_t gh_filtered(size_t *out, size_t cap) {
    size_t n = 0u;
    for (size_t k = 0u; k < g_napps && n < cap; k++) {
        size_t a = g_apps[k];
        if (g_gh.query[0]) {
            if (!gh_match(sl_hub_app_title(a), g_gh.query)) continue;
        } else if (g_gh.cat != 0u && sl_hub_app_category(a) != (int)g_gh.cat) {
            continue;
        }
        out[n++] = a;
    }
    return n;
}

// --- layout ---------------------------------------------------------------------

typedef struct {
    sl_focus_list_t pieces;            // every piece that can be chosen, also for the clicks
    // home
    size_t covers[8];
    uint32_t ncovers, cover_x[8], cover_y[8], cover_w[8], cover_h[8];
    int chosen;                        // the cover with the ring, -1
    uint32_t row1_label, row2_label, row_y;
    size_t row[12];
    uint32_t nrow;
    uint32_t quick_y, quick_x[GQ_COUNT], quick_w[GQ_COUNT];
    // all the apps
    uint32_t cat_y, lb_x, pill_x, pill_w, seg_x[8], seg_w[8], rb_x, search_x;
    size_t grid[GH_APPS];
    uint32_t ngrid, cell_w, rows_shown;
    // the page
    uint32_t pc_x, pc_y, pc_w, pc_h, px, act_y, act_w[2];
} gh_layout_t;

static void gh_add(gh_layout_t *L, uint32_t sec, uint32_t k, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t r) {
    sl_focus_add(&L->pieces, (int32_t)x, (int32_t)y, w, h, r, GH_RING_PAD, GH_ID(sec, k));
}

static void gh_quick_label(uint32_t q, char *out, size_t cap) {
    if (q == GQ_WIFI) {
        char net[24];
        (void)sl_desk_net_text(net, sizeof(net));
        snprintf(out, cap, sl_tr("hub.wifi"), net);
    } else if (q == GQ_SOUND) {
        snprintf(out, cap, sl_tr("hub.sound"), (int)sl_desk_volume_level());
    } else if (q == GQ_PAD) {
        snprintf(out, cap, "%s", sl_tr("hub.controller"));
    } else if (q == GQ_SCREEN) {
        snprintf(out, cap, "%s", sl_tr("hub.screen"));
    } else if (q == GQ_DESKTOP) {
        snprintf(out, cap, "%s", sl_tr("hub.desktop"));
    } else {
        out[0] = '\0';
    }
}

static void gh_layout(sl_ctx_t *ctx, gh_layout_t *L) {
    memset(L, 0, sizeof(*L));
    uint32_t W = ctx->fb.width, H = ctx->fb.height;
    uint32_t ring = sl_focus_current();
    int ring_hub = (ring >> 16) == SL_FOCUS_SRC_HUB;
    g_napps = sl_hub_apps(g_apps, GH_APPS);
    if (g_gh.screen == GH_HOME) {
        L->row1_label = 112u;
        L->row2_label = H > 360u ? H - 360u : 0u;
        L->quick_y = H > 178u ? H - 178u : 0u;
        uint32_t top = L->row1_label + GH_CAPS_H + 22u;
        // the chosen cover's height: what is left above the second row
        uint32_t room = L->row2_label > top + 81u ? L->row2_label - top - 81u : 80u;
        uint32_t ch = room < GH_COVER_H ? room : GH_COVER_H;
        uint32_t cw = ch * GH_COVER_W / GH_COVER_H, sh = ch * GH_COVER_SH / GH_COVER_H,
                 sw = ch * GH_COVER_SW / GH_COVER_H, drop = ch - sh > 28u ? 28u : ch - sh;
        size_t c[8];
        size_t nc = gh_covers(c, 8u);
        L->chosen = ring_hub && GH_SEC(ring) == GS_COVER ? (int)GH_IDX(ring) : -1;
        uint32_t x = GH_M;
        for (size_t i = 0u; i < nc; i++) {
            int big = (int)i == L->chosen;
            uint32_t w = big ? cw : sw, h = big ? ch : sh;
            if (x + w + GH_M > W) break;
            L->covers[i] = c[i];
            L->cover_x[i] = x;
            L->cover_y[i] = top + (big ? 0u : drop);
            L->cover_w[i] = w;
            L->cover_h[i] = h;
            L->ncovers++;
            gh_add(L, GS_COVER, (uint32_t)i, x, L->cover_y[i], w, h, big ? 30u : 28u);
            x += w + GH_COVER_GAP;
        }
        if (L->chosen >= (int)L->ncovers) L->chosen = -1;
        // the row of apps: by name, the covers left out; the last tile is "All the apps"
        L->row_y = L->row2_label + GH_CAPS_H + 18u;
        uint32_t fit = W > 2u * GH_M + GH_ALL_W ? (W - 2u * GH_M - GH_ALL_W) / (GH_TILE + GH_TILE_GAP) : 0u;
        for (size_t k = 0u; k < g_napps && L->nrow < fit && L->nrow < 12u; k++) {
            int dup = 0;
            for (uint32_t j = 0u; j < L->ncovers; j++) dup |= L->covers[j] == g_apps[k];
            if (!dup) L->row[L->nrow++] = g_apps[k];
        }
        x = GH_M;
        for (uint32_t k = 0u; k < L->nrow; k++, x += GH_TILE + GH_TILE_GAP) gh_add(L, GS_ROW, k, x, L->row_y, GH_TILE, GH_TILE, 28u);
        gh_add(L, GS_ROW, 255u, x, L->row_y, GH_ALL_W, GH_TILE, 28u);
        // quick settings, then leaving
        x = GH_M;
        for (uint32_t q = 0u; q < GQ_DESKTOP; q++) {
            char label[48];
            gh_quick_label(q, label, sizeof(label));
            L->quick_w[q] = 16u + 24u + 14u + sl_text_width(g_gh.f_16, label) + 22u;
            L->quick_x[q] = x;
            x += L->quick_w[q] + GH_QUICK_GAP;
        }
        L->quick_w[GQ_POWER] = GH_QUICK_H;
        L->quick_x[GQ_POWER] = W - GH_M - GH_QUICK_H;
        {
            char label[48];
            gh_quick_label(GQ_DESKTOP, label, sizeof(label));
            L->quick_w[GQ_DESKTOP] = 16u + 24u + 14u + sl_text_width(g_gh.f_16, label) + 22u;
            L->quick_x[GQ_DESKTOP] = L->quick_x[GQ_POWER] - GH_QUICK_GAP - L->quick_w[GQ_DESKTOP];
        }
        for (uint32_t q = 0u; q < GQ_COUNT; q++) gh_add(L, GS_QUICK, q, L->quick_x[q], L->quick_y, L->quick_w[q], GH_QUICK_H, 32u);
    } else if (g_gh.screen == GH_ALL) {
        L->cat_y = 104u;
        L->lb_x = GH_M;
        L->pill_x = L->lb_x + sl_pad_hint_width(SL_PAD_HINT_L1) + 18u;
        uint32_t x = L->pill_x + 6u;
        uint32_t nc = sl_hub_categories();
        if (nc > 8u) nc = 8u;
        for (uint32_t c = 0u; c < nc; c++) {
            L->seg_x[c] = x;
            L->seg_w[c] = sl_text_width(g_gh.f_17, sl_hub_category_label(c)) + 44u;
            gh_add(L, GS_CAT, c, x, L->cat_y + 6u, L->seg_w[c], 44u, 22u);
            x += L->seg_w[c] + 4u;
        }
        L->pill_w = x + 2u - L->pill_x;
        L->rb_x = L->pill_x + L->pill_w + 18u;
        L->search_x = W - GH_M - 320u;
        gh_add(L, GS_SEARCH, 0u, L->search_x, L->cat_y + 2u, 320u, 52u, 26u);
        L->ngrid = (uint32_t)gh_filtered(L->grid, GH_APPS);
        L->cell_w = (W - 2u * GH_GRID_X) / GH_GRID_COLS;
        uint32_t bottom = H > 80u ? H - 80u : H;
        L->rows_shown = bottom > GH_GRID_TOP + GH_BIG ? (bottom - GH_GRID_TOP - GH_BIG) / GH_GRID_PITCH + 1u : 1u;
        // the row with the ring in view
        static uint32_t followed;   // only when the ring moves: the right stick scrolls freely
        if (ring_hub && GH_SEC(ring) == GS_GRID && ring != followed) {
            followed = ring;
            uint32_t row = GH_IDX(ring) / GH_GRID_COLS;
            if (row < g_gh.scroll) g_gh.scroll = row;
            if (row >= g_gh.scroll + L->rows_shown) g_gh.scroll = row + 1u - L->rows_shown;
        }
        uint32_t rows = (L->ngrid + GH_GRID_COLS - 1u) / GH_GRID_COLS;
        if (g_gh.scroll + L->rows_shown > rows) g_gh.scroll = rows > L->rows_shown ? rows - L->rows_shown : 0u;
        for (uint32_t k = 0u; k < L->ngrid && k < 255u; k++) {
            uint32_t row = k / GH_GRID_COLS;
            if (row < g_gh.scroll || row >= g_gh.scroll + L->rows_shown) continue;
            uint32_t tx = GH_GRID_X + (k % GH_GRID_COLS) * L->cell_w + (L->cell_w - GH_BIG) / 2u;
            uint32_t ty = GH_GRID_TOP + (row - g_gh.scroll) * GH_GRID_PITCH;
            gh_add(L, GS_GRID, k, tx, ty, GH_BIG, GH_BIG, 34u);
        }
    } else {
        uint32_t room = H > 340u ? H - 340u : 200u;
        L->pc_h = room < 560u ? room : 560u;
        L->pc_w = L->pc_h * 420u / 560u;
        L->pc_x = 96u;
        L->pc_y = 124u;
        L->px = L->pc_x + L->pc_w + 84u;
        L->act_y = 150u + 80u + 10u + 24u + 30u;
        int open = sl_hub_app_open(g_gh.page_app);
        const char *labels[2] = { sl_tr(open ? "hub.continue" : "hub.open"), sl_tr("hub.close") };
        uint32_t x = L->px;
        for (uint32_t k = 0u; k < (open ? 2u : 1u); k++) {
            L->act_w[k] = 34u + 20u + 14u + sl_text_width(g_gh.f_20, labels[k]) + 34u;
            gh_add(L, GS_ACT, k, x, L->act_y, L->act_w[k], 72u, 36u);
            x += L->act_w[k] + 26u;
        }
    }
}

// --- on and off -----------------------------------------------------------------

static void gh_dirty(sl_ctx_t *ctx) {
    sl_dirty_add(ctx, 0u, 0u, ctx->fb.width, ctx->fb.height);
}

int sl_hub_on(void) {
    return g_gh.on;
}

int sl_hub_shown(sl_ctx_t *ctx) {
    return ctx && g_gh.on && !sl_windows_fullscreen(ctx);
}

static void gh_go(sl_ctx_t *ctx, uint8_t screen);

void sl_hub_search(sl_ctx_t *ctx) {
    if (!sl_hub_shown(ctx)) return;
    if (g_gh.screen != GH_ALL) gh_go(ctx, GH_ALL);
    g_gh.typing = 1u;
    printf("starlight: artemis: search\n");
    gh_dirty(ctx);
}

int sl_hub_search_rect(sl_ctx_t *ctx, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (!ctx || !g_gh.on || !g_gh.typing) return 0;
    static gh_layout_t L;
    gh_layout(ctx, &L);
    *x = L.search_x;
    *y = L.cat_y + 2u;
    *w = 320u;
    *h = 52u;
    return 1;
}

int sl_hub_typing(void) {
    return g_gh.on && g_gh.typing;
}

void sl_hub_set(sl_ctx_t *ctx, int on) {
    if (!ctx || (uint8_t)(on ? 1u : 0u) == g_gh.on) return;
    g_gh.on = on ? 1u : 0u;
    g_gh.screen = GH_HOME;
    g_gh.typing = 0u;
    memset(g_gh.ring_screen, 0, sizeof(g_gh.ring_screen));
    g_gh.ring_last = 0u;
    g_gh.query[0] = '\0';
    g_gh.scroll = 0u;
    printf("starlight: artemis %s\n", on ? "on" : "off");
    gh_dirty(ctx);
}

static void gh_go(sl_ctx_t *ctx, uint8_t screen) {
    if (screen == GH_PAGE) g_gh.back = g_gh.screen;
    g_gh.screen = screen;
    g_gh.typing = 0u;
    if (g_gh.ring_screen[screen]) sl_focus_prefer(g_gh.ring_screen[screen]);
    if (screen != GH_ALL) {
        g_gh.query[0] = '\0';
        g_gh.scroll = 0u;
    }
    static const char *names[] = { "home", "all apps", "page" };
    printf("starlight: artemis: %s\n", names[screen]);
    gh_dirty(ctx);
}

void sl_hub_window_opened(sl_ctx_t *ctx, const char *bundle) {
    gh_recent_push(bundle);
    if (!ctx || !g_gh.on) return;
    // from Artemis: to full screen (it is the window in front)
    sl_window_t *front = sl_window_get_focused();
    if (front && front->task && sl_windows_set_fullscreen(ctx, front->task, 1)) {
        // The FULLSCREEN event once the app is ready (sl_hub_input): sent as
        // it starts, it came before the lines the app reads first and Abisso
        // lost its resources' folder.
        g_gh.tell_fs = front->task;
        printf("starlight: artemis: %s in full screen\n", front->title);
    }
    g_gh.opening = 0u;
}

// --- choosing -------------------------------------------------------------------

static void gh_open_app(sl_ctx_t *ctx, size_t app) {
    printf("starlight: artemis: open %s\n", sl_hub_app_title(app));
    int was_open = sl_hub_app_open(app);
    g_gh.opening = 1u;
    if (sl_hub_open_app(ctx, app) && was_open) gh_recent_push(sl_hub_app_bundle(app));
    gh_dirty(ctx);
}

static void gh_settings(sl_ctx_t *ctx, const char *tab) {
    printf("starlight: artemis: settings %s\n", tab);
    g_gh.opening = 1u;
    (void)sl_windows_open_app_id_with(ctx, "impostazioni", tab);
}

static void gh_activate(sl_ctx_t *ctx, const gh_layout_t *L, uint32_t id) {
    uint32_t sec = GH_SEC(id), k = GH_IDX(id);
    if (sec == GS_COVER && k < L->ncovers) gh_open_app(ctx, L->covers[k]);
    else if (sec == GS_ROW && k == 255u) gh_go(ctx, GH_ALL);
    else if (sec == GS_ROW && k < L->nrow) gh_open_app(ctx, L->row[k]);
    else if (sec == GS_GRID && k < L->ngrid) gh_open_app(ctx, L->grid[k]);
    else if (sec == GS_CAT) {
        g_gh.cat = (uint8_t)k;
        g_gh.query[0] = '\0';
        g_gh.scroll = 0u;
        printf("starlight: artemis: category %s\n", sl_hub_category_label(k));
        gh_dirty(ctx);
    } else if (sec == GS_SEARCH) {
        g_gh.typing = 1u;
        printf("starlight: artemis: search\n");
        gh_dirty(ctx);
    } else if (sec == GS_ACT && k == 0u) {
        gh_open_app(ctx, g_gh.page_app);
    } else if (sec == GS_ACT && k == 1u) {
        printf("starlight: artemis: close %s\n", sl_hub_app_title(g_gh.page_app));
        sl_hub_close_app(ctx, g_gh.page_app);
        gh_dirty(ctx);
    } else if (sec == GS_QUICK) {
        if (k == GQ_WIFI) gh_settings(ctx, "tab:wifi");
        else if (k == GQ_SOUND) gh_settings(ctx, "tab:audio");
        else if (k == GQ_PAD) gh_settings(ctx, "tab:controller");
        else if (k == GQ_SCREEN) gh_settings(ctx, "tab:display");
        else if (k == GQ_DESKTOP) sl_hub_set(ctx, 0);
        else if (k == GQ_POWER) sl_sysmenu_ask_power(ctx, 0);
    }
}

// An app's page (X, Menu, the right button on its tile).
static void gh_options(sl_ctx_t *ctx, const gh_layout_t *L, uint32_t id) {
    uint32_t sec = GH_SEC(id), k = GH_IDX(id);
    size_t app = (size_t)-1;
    if (sec == GS_COVER && k < L->ncovers) app = L->covers[k];
    else if (sec == GS_ROW && k < L->nrow) app = L->row[k];
    else if (sec == GS_GRID && k < L->ngrid) app = L->grid[k];
    if (app == (size_t)-1) return;
    g_gh.page_app = app;
    gh_go(ctx, GH_PAGE);
}

static void gh_back(sl_ctx_t *ctx) {
    if (g_gh.typing) {
        g_gh.typing = 0u;
        gh_dirty(ctx);
    } else if (g_gh.screen == GH_PAGE) {
        gh_go(ctx, g_gh.back);
    } else if (g_gh.screen == GH_ALL) {
        gh_go(ctx, GH_HOME);
    }
}

static const sl_focus_item_t *gh_piece_at(const gh_layout_t *L, uint32_t x, uint32_t y) {
    for (uint32_t i = 0u; i < L->pieces.n; i++) {
        const sl_focus_item_t *it = &L->pieces.item[i];
        if ((int32_t)x >= it->x && (int32_t)x < it->x + (int32_t)it->w && (int32_t)y >= it->y &&
            (int32_t)y < it->y + (int32_t)it->h)
            return it;
    }
    return NULL;
}

void sl_hub_search_insert(sl_ctx_t *ctx, const char *text) {
    if (!g_gh.on || !g_gh.typing || !text) return;
    (void)sl_search_append(g_gh.query, sizeof(g_gh.query), text);
    g_gh.scroll = 0u;
    printf("starlight: artemis: search dictated, %u bytes\n", (unsigned)strlen(g_gh.query));
    gh_dirty(ctx);
}

static void gh_type(sl_ctx_t *ctx, const peos_input_event_t *ev) {
    size_t len = strlen(g_gh.query);
    if (ev->code == PEOS_KEY_BACKSPACE) {
        while (len > 0u && ((unsigned char)g_gh.query[len - 1u] & 0xC0u) == 0x80u) len--;   // a whole character
        if (len > 0u) len--;
        g_gh.query[len] = '\0';
    } else {
        char out[8];
        size_t n = sl_keyboard_translate_event(ev, g_gh.shift, 0u, 0u, out, sizeof(out) - 1u);
        if (n == 0u || (unsigned char)out[0] < 0x20u || len + n >= sizeof(g_gh.query)) return;
        memcpy(g_gh.query + len, out, n);
        g_gh.query[len + n] = '\0';
    }
    g_gh.scroll = 0u;
    printf("starlight: artemis: search \"%s\"\n", g_gh.query);
    gh_dirty(ctx);
}

int sl_hub_input(sl_ctx_t *ctx, sl_input_frame_t *in) {
    static gh_layout_t L;
    if (ctx && ctx->cursor_hidden && g_gh.hover) {   // the pointer hidden (the cross): nothing under it
        g_gh.hover = 0u;
        gh_dirty(ctx);
    }
    if (g_gh.tell_fs && ctx) {   // the app opened from Artemis has shown itself: it is told
        sl_window_t *fs = sl_windows_fullscreen(ctx);
        const app_instance_t *task = fs ? fs->task : NULL;
        if (!task || (const void *)task != g_gh.tell_fs) {
            g_gh.tell_fs = NULL;   // gone, or no longer in full screen
        } else if (task->userdata && sl_app_host_ready(task->userdata)) {
            sl_app_host_send_fullscreen(task->userdata, 1);
            printf("starlight: artemis: %s told it is in full screen\n", fs->title);
            g_gh.tell_fs = NULL;
        }
    }
    int shown = sl_hub_shown(ctx);
    if (shown != g_gh.shown) {   // shown again (an app went down), or hidden by one
        g_gh.shown = (uint8_t)shown;
        sl_gamepad_set_hub(shown);
        if (g_gh.on) printf("starlight: artemis %s\n", shown ? "shown" : "hidden");
        if (shown && g_gh.ring_last) sl_focus_prefer(g_gh.ring_last);
        if (shown) gh_dirty(ctx);
    }
    if (!shown || !gh_load(ctx)) return 0;
    if (sl_sysmenu_busy()) return 0;   // its dialog (power off) over Artemis
    gh_layout(ctx, &L);

    // the ring moved: what it is on drawn again (the chosen cover grows)
    uint32_t ring = sl_focus_current();
    if ((ring >> 16) == SL_FOCUS_SRC_HUB) g_gh.ring_last = g_gh.ring_screen[g_gh.screen] = ring;
    if (ring != g_gh.ring_seen) {
        g_gh.ring_seen = ring;
        gh_dirty(ctx);
    }
    if (g_gh.screen == GH_ALL && in->mouse_wheel_y) {   // the right stick, or the wheel: a row
        uint32_t rows = (L.ngrid + GH_GRID_COLS - 1u) / GH_GRID_COLS;
        if (in->mouse_wheel_y > 0 && g_gh.scroll > 0u) g_gh.scroll--;
        else if (in->mouse_wheel_y < 0 && g_gh.scroll + L.rows_shown < rows) g_gh.scroll++;
        gh_dirty(ctx);
    }
    int lbrb = sl_gamepad_take_lbrb();
    if (lbrb && g_gh.screen == GH_ALL) {
        uint32_t nc = sl_hub_categories();
        g_gh.cat = (uint8_t)((g_gh.cat + nc + (uint32_t)(lbrb > 0 ? 1 : nc - 1u)) % nc);
        g_gh.query[0] = '\0';
        g_gh.scroll = 0u;
        printf("starlight: artemis: category %s\n", sl_hub_category_label(g_gh.cat));
        gh_dirty(ctx);
    }
    for (uint8_t i = 0u; i < in->key_event_count; i++) {
        const peos_input_event_t *ev = &in->key_events[i];
        if (ev->code == PEOS_KEY_LSHIFT || ev->code == 0x36u) g_gh.shift = ev->pressed;
        if (!ev->pressed) continue;
        if (ev->code == PEOS_KEY_UP) sl_gamepad_nav(0u);
        else if (ev->code == PEOS_KEY_DOWN) sl_gamepad_nav(1u);
        else if (ev->code == PEOS_KEY_LEFT) sl_gamepad_nav(2u);
        else if (ev->code == PEOS_KEY_RIGHT) sl_gamepad_nav(3u);
        else if (ev->code == PEOS_KEY_ESC) gh_back(ctx);
        else if (ev->code == PEOS_KEY_ENTER) {
            if (g_gh.typing) {   // the search done: the first app found
                g_gh.typing = 0u;
                if (L.ngrid) gh_open_app(ctx, L.grid[0]);
                gh_dirty(ctx);
            } else if ((ring >> 16) == SL_FOCUS_SRC_HUB) {
                gh_activate(ctx, &L, ring);
            }
        } else if (g_gh.screen == GH_ALL && ev->code != PEOS_KEY_LSHIFT && ev->code != 0x36u) {
            gh_type(ctx, ev);   // typed on the screen of all the apps: its search
        }
    }
    if (in->mouse_left_pressed || in->mouse_right_pressed) {
        const sl_focus_item_t *it = gh_piece_at(&L, ctx->cursor_x, ctx->cursor_y);
        if (it && in->mouse_left_pressed) gh_activate(ctx, &L, it->id);
        else if (it) gh_options(ctx, &L, it->id);
    }
    return 1;
}

int sl_hub_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l) {
    if (!sl_hub_shown(ctx) || !gh_load(ctx)) return 0;
    static gh_layout_t L;
    gh_layout(ctx, &L);
    for (uint32_t i = 0u; i < L.pieces.n; i++) {
        const sl_focus_item_t *it = &L.pieces.item[i];
        sl_focus_add(l, it->x, it->y, it->w, it->h, it->r, it->pad, it->id);
    }
    return 1;
}

int sl_hub_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (!sl_hub_shown(ctx) || !gh_load(ctx)) return -1;
    static gh_layout_t L;
    gh_layout(ctx, &L);
    const sl_focus_item_t *it = gh_piece_at(&L, x, y);
    uint32_t id = it && !ctx->cursor_hidden ? it->id : 0u;   // no pointer shown: nothing under it
    if (id != g_gh.hover) {   // the piece under the mouse lit (design: "Sotto il mouse")
        g_gh.hover = id;
        gh_dirty(ctx);
    }
    return it ? SL_CUR_HAND : SL_CUR_ARROW;
}

// --- drawing --------------------------------------------------------------------

// A tile under the mouse: the accent's thin ring inside it, as the dock's.
static void gh_tile_hover(sl_ctx_t *ctx, sl_target_t *t, uint32_t id, int32_t x, int32_t y, int big) {
    if (g_gh.hover != id || !id) return;
    const slsk_entry_t *e = sl_skin_find(&ctx->skin, big ? "ring-132" : "ring-104");
    if (!e) return;
    gh_rgb_t n = gh_col(SL_UI_COLOR_NEON);
    sl_blit_mask(t, sl_skin_data(&ctx->skin, e), e->width, e->height, e->width, x, y, n.r, n.g, n.b, 115u);   // 45%
}

// A cover under the mouse: the same thin ring, at the cover's size (any
// size: its 1 px rounded outline made once and kept while the size stays).
static void gh_cover_hover(sl_target_t *t, uint32_t id, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t r) {
    if (g_gh.hover != id || !id || w < 4u || h < 4u) return;
    static uint8_t *mask;
    static uint32_t mw, mh, mr;
    if (!mask || mw != w || mh != h || mr != r) {
        free(mask);
        mask = (uint8_t *)malloc((size_t)w * h);
        if (!mask) return;
        mw = w, mh = h, mr = r;
        float hx = (float)w / 2.0f - 0.5f, hy = (float)h / 2.0f - 0.5f, rad = (float)r - 0.5f;
        for (uint32_t j = 0u; j < h; j++) {
            for (uint32_t i = 0u; i < w; i++) {
                float qx = fabsf((float)i + 0.5f - (float)w / 2.0f) - (hx - rad);
                float qy = fabsf((float)j + 0.5f - (float)h / 2.0f) - (hy - rad);
                float ox = qx > 0.0f ? qx : 0.0f, oy = qy > 0.0f ? qy : 0.0f;
                float in = qx > qy ? qx : qy;
                float d = sqrtf(ox * ox + oy * oy) + (in < 0.0f ? in : 0.0f) - rad;   // 0 on the line
                float a = 1.0f - fabsf(d);
                mask[(size_t)j * w + i] = (uint8_t)(a <= 0.0f ? 0.0f : a * 255.0f + 0.5f);
            }
        }
    }
    gh_rgb_t n = gh_col(SL_UI_COLOR_NEON);
    sl_blit_mask(t, mask, w, h, w, x, y, n.r, n.g, n.b, 115u);   // 45%, as on the tiles
}

static sl_ui_surf_kind_t gh_raised(uint32_t id) {
    return g_gh.hover == id && id ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED;
}

// What the buttons do, at the bottom right.
static void gh_hints(sl_ctx_t *ctx, sl_target_t *t, const sl_pad_hint_t *btn, const char *const *what, size_t n) {
    int32_t cy = (int32_t)ctx->fb.height - (int32_t)GH_HINT_BOTTOM - (int32_t)GH_BTN / 2;
    int32_t w = 0;
    for (size_t i = 0u; i < n; i++)
        w += (int32_t)sl_pad_hint_width(btn[i]) + 10 + (int32_t)sl_text_width(g_gh.f_16, sl_tr(what[i])) + (i ? 30 : 0);
    int32_t x = (int32_t)ctx->fb.width - (int32_t)GH_M - w;
    gh_rgb_t ink = gh_col(SL_UI_COLOR_TEXT_PRIMARY);
    for (size_t i = 0u; i < n; i++) {
        x += (int32_t)sl_pad_hint_draw(ctx, t, btn[i], x, cy) + 10;
        x += gh_text(t, g_gh.f_16, x, cy, sl_tr(what[i]), ink) + 30;
    }
}

static void gh_time(sl_ctx_t *ctx, sl_target_t *t) {
    char hhmm[8];
    sl_desk_local_hhmm(ctx, hhmm, sizeof(hhmm));
    (void)gh_text(t, g_gh.f_mono20, (int32_t)(ctx->fb.width - GH_M - sl_text_width(g_gh.f_mono20, hhmm)),
                  (int32_t)GH_HEAD_H / 2, hhmm, gh_col(SL_UI_COLOR_TEXT_PRIMARY));
}

// "Artemis > here"
static void gh_crumbs(sl_ctx_t *ctx, sl_target_t *t, const char *here) {
    int32_t cy = (int32_t)GH_HEAD_H / 2, x = (int32_t)GH_M;
    x += gh_text(t, g_gh.f_18, x, cy, sl_tr("hub.title"), gh_col(SL_UI_COLOR_TEXT_SECONDARY)) + 14;
    gh_mask(ctx, t, g_gh.g_chev, x - 3, cy, gh_col(SL_UI_COLOR_TEXT_SECONDARY));
    x += 10 + 14;
    (void)gh_text(t, g_gh.f_18m, x, cy, here, gh_col(SL_UI_COLOR_TEXT_PRIMARY));
    gh_time(ctx, t);
}

// A cover: the app's own, or its icon big on the app tile's navy.
static void gh_cover(sl_ctx_t *ctx, sl_target_t *t, size_t app, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                     uint32_t r, int open) {
    // its own (app.ini cover=), else its icon big on the navy
    sl_ui_ctx_surface(ctx, SL_UI_SURF_NIGHT, x, y, w, h, r);
    if (!sl_hub_draw_cover(ctx, t, app, (int32_t)x, (int32_t)y, w, h, r))
        sl_hub_draw_app(ctx, t, app, 2, (int32_t)(x + w / 2u) - 56, (int32_t)(y + h / 2u) - 56);
    if (!open) return;
    // "Continue" on an open one
    const char *s = sl_tr("hub.continue");
    uint32_t pw = 16u + 12u + 8u + sl_text_width(g_gh.f_15s, s) + 16u;
    uint32_t py = y + h - 18u - 34u;
    sl_ui_ctx_surface(ctx, SL_UI_SURF_NEON_FLAT, x + 18u, py, pw, 34u, 17u);
    gh_rgb_t dark = { 0x0B, 0x10, 0x20 };
    int32_t cy = (int32_t)(py + 17u);
    gh_mask(ctx, t, g_gh.g_play, (int32_t)(x + 18u + 16u), cy, dark);
    (void)gh_text(t, g_gh.f_15s, (int32_t)(x + 18u + 16u + 12u + 8u), cy, s, dark);
}

static void gh_draw_home(sl_ctx_t *ctx, sl_target_t *t, const gh_layout_t *L) {
    gh_rgb_t ink = gh_col(SL_UI_COLOR_TEXT_PRIMARY);
    int32_t cy = (int32_t)GH_HEAD_H / 2;
    // the top bar: no window title, only the state of the machine
    gh_mask(ctx, t, g_gh.g_logo, (int32_t)GH_M, cy, ink);
    (void)gh_text(t, g_gh.f_title, (int32_t)GH_M + (int32_t)(g_gh.g_logo ? g_gh.g_logo->width : 26u) + 16, cy,
                  sl_tr("hub.title"), ink);
    {
        char hhmm[8], vol[8], net[24];
        sl_desk_local_hhmm(ctx, hhmm, sizeof(hhmm));
        int32_t r = (int32_t)(ctx->fb.width - GH_M - sl_text_width(g_gh.f_mono20, hhmm));
        (void)gh_text(t, g_gh.f_mono20, r, cy, hhmm, ink);
        snprintf(vol, sizeof(vol), "%d", (int)sl_desk_volume_level());
        r -= 30 + (int32_t)sl_text_width(g_gh.f_17, vol);
        (void)gh_text(t, g_gh.f_17, r, cy, vol, ink);
        r -= 10 + 22;
        gh_mask(ctx, t, g_gh.g_vol22, r, cy, ink);
        (void)sl_desk_net_text(net, sizeof(net));
        r -= 30 + (int32_t)sl_text_width(g_gh.f_17, net);
        (void)gh_text(t, g_gh.f_17, r, cy, net, ink);
        r -= 10 + 22;
        gh_mask(ctx, t, g_gh.g_wifi22, r, cy, ink);
        uint32_t slot = 0u;
        int battery = -1;
        if (sl_gamepad_first(&slot, &battery)) {
            // "1 · 94%": the controller's number and battery
            char shown[32];
            if (battery >= 0) snprintf(shown, sizeof(shown), "%u \xC2\xB7 %d%%", (unsigned)(slot + 1u), battery);
            else snprintf(shown, sizeof(shown), "%u", (unsigned)(slot + 1u));
            r -= 30 + (int32_t)sl_text_width(g_gh.f_mono15, shown);
            (void)gh_text(t, g_gh.f_mono15, r, cy, shown, ink);
            r -= 10 + 22;
            gh_mask(ctx, t, g_gh.g_pad22, r, cy, ink);
        }
    }
    // the apps used lately
    gh_caps(t, (int32_t)GH_M, (int32_t)(L->row1_label + GH_CAPS_H / 2u), sl_tr("hub.recent"));
    for (uint32_t i = 0u; i < L->ncovers; i++) {
        int big = (int)i == L->chosen;
        gh_cover(ctx, t, L->covers[i], L->cover_x[i], L->cover_y[i], L->cover_w[i], L->cover_h[i], big ? 30u : 28u,
                 sl_hub_app_open(L->covers[i]));
        gh_cover_hover(t, GH_ID(GS_COVER, i), (int32_t)L->cover_x[i], (int32_t)L->cover_y[i], L->cover_w[i],
                       L->cover_h[i], big ? 30u : 28u);
        const slsk_font_t *f = big ? g_gh.f_19m : g_gh.f_17;
        (void)gh_text(t, f, (int32_t)L->cover_x[i], (int32_t)(L->cover_y[i] + L->cover_h[i] + 16u + 12u),
                      sl_hub_app_title(L->covers[i]), ink);
    }
    // all the apps, small; the last tile opens the big grid
    gh_caps(t, (int32_t)GH_M, (int32_t)(L->row2_label + GH_CAPS_H / 2u), sl_tr("hub.all"));
    uint32_t x = GH_M;
    for (uint32_t k = 0u; k < L->nrow; k++, x += GH_TILE + GH_TILE_GAP) {
        sl_hub_draw_app(ctx, t, L->row[k], 0, (int32_t)x, (int32_t)L->row_y);
        gh_tile_hover(ctx, t, GH_ID(GS_ROW, k), (int32_t)x, (int32_t)L->row_y, 0);
    }
    sl_ui_ctx_surface(ctx, gh_raised(GH_ID(GS_ROW, 255u)), x, L->row_y, GH_ALL_W, GH_TILE, 28u);
    {
        const char *s = sl_tr("hub.all_apps");
        uint32_t cw = 26u + 12u + sl_text_width(g_gh.f_17, s);
        int32_t cx = (int32_t)(x + (GH_ALL_W - cw) / 2u), tcy = (int32_t)(L->row_y + GH_TILE / 2u);
        gh_mask(ctx, t, g_gh.g_grid, cx, tcy, ink);
        (void)gh_text(t, g_gh.f_17, cx + 26 + 12, tcy, s, ink);
    }
    // quick settings, then leaving
    for (uint32_t q = 0u; q < GQ_COUNT; q++) {
        sl_ui_ctx_surface(ctx, gh_raised(GH_ID(GS_QUICK, q)), L->quick_x[q], L->quick_y, L->quick_w[q], GH_QUICK_H,
                          GH_QUICK_H / 2u);
        int32_t qcy = (int32_t)(L->quick_y + GH_QUICK_H / 2u);
        if (q == GQ_POWER) {
            gh_mask(ctx, t, g_gh.g_quick[q], (int32_t)(L->quick_x[q] + (GH_QUICK_H - 24u) / 2u), qcy, ink);
            continue;
        }
        char label[48];
        gh_quick_label(q, label, sizeof(label));
        gh_mask(ctx, t, g_gh.g_quick[q], (int32_t)(L->quick_x[q] + 16u), qcy, ink);
        (void)gh_text(t, g_gh.f_16, (int32_t)(L->quick_x[q] + 16u + 24u + 14u), qcy, label, ink);
    }
    static const sl_pad_hint_t btn[] = { SL_PAD_HINT_CONFIRM, SL_PAD_HINT_BACK, SL_PAD_HINT_MENU, SL_PAD_HINT_GUIDE };
    static const char *const what[] = { "hub.open", "hub.back", "hub.options", "hub.panel" };
    gh_hints(ctx, t, btn, what, 4u);
}

static void gh_draw_all(sl_ctx_t *ctx, sl_target_t *t, const gh_layout_t *L) {
    gh_rgb_t ink = gh_col(SL_UI_COLOR_TEXT_PRIMARY), muted = gh_col(SL_UI_COLOR_TEXT_SECONDARY),
             neon = gh_col(SL_UI_COLOR_NEON);
    gh_crumbs(ctx, t, sl_tr("hub.all"));
    int32_t cy = (int32_t)(L->cat_y + 28u);
    // the categories, changed with LB and RB
    (void)sl_pad_hint_draw(ctx, t, SL_PAD_HINT_L1, (int32_t)L->lb_x, cy);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_INSET, L->pill_x, L->cat_y, L->pill_w, 56u, 28u);
    for (uint32_t c = 0u; c < sl_hub_categories() && c < 8u; c++) {
        int on = c == g_gh.cat && !g_gh.query[0];
        if (on) sl_ui_ctx_surface(ctx, SL_UI_SURF_NIGHT_FLAT, L->seg_x[c], L->cat_y + 6u, L->seg_w[c], 44u, 22u);
        (void)gh_text(t, g_gh.f_17, (int32_t)(L->seg_x[c] + 22u), cy, sl_hub_category_label(c), on ? neon : muted);
    }
    (void)sl_pad_hint_draw(ctx, t, SL_PAD_HINT_R1, (int32_t)L->rb_x, cy);
    // the search: the keyboard on the screen
    sl_ui_ctx_surface(ctx, SL_UI_SURF_INSET, L->search_x, L->cat_y + 2u, 320u, 52u, 26u);
    gh_mask(ctx, t, g_gh.g_search, (int32_t)(L->search_x + 20u), cy, muted);
    if (g_gh.query[0] || g_gh.typing) {
        // longer than the field (a dictated sentence): its end, where the caret is
        const char *q = g_gh.query;
        uint32_t room = 320u - 50u - 20u - GH_BTN - 12u;   // up to the key's symbol, a little before it
        while (*q && sl_text_width(g_gh.f_17, q) > room) {
            q++;
            while (*q && ((unsigned char)*q & 0xC0u) == 0x80u) q++;
        }
        int32_t w = gh_text(t, g_gh.f_17, (int32_t)(L->search_x + 50u), cy, q, ink);
        if (g_gh.typing) sl_fill_rect(ctx, L->search_x + 51u + (uint32_t)w, (uint32_t)(cy - 11), 2u, 22u, ink.r, ink.g, ink.b);
    } else {
        (void)gh_text(t, g_gh.f_17, (int32_t)(L->search_x + 50u), cy, sl_tr("hub.search"), muted);
    }
    (void)sl_pad_hint_draw(ctx, t, SL_PAD_HINT_NORTH, (int32_t)(L->search_x + 320u - 20u - GH_BTN), cy);
    // the grid
    uint32_t ring = sl_focus_current();
    for (uint32_t i = 0u; i < L->pieces.n; i++) {
        const sl_focus_item_t *it = &L->pieces.item[i];
        if (GH_SEC(it->id) != GS_GRID) continue;
        uint32_t k = GH_IDX(it->id);
        sl_hub_draw_app(ctx, t, L->grid[k], 1, it->x, it->y);
        gh_tile_hover(ctx, t, it->id, it->x, it->y, 1);
        int chosen = ring == it->id;
        const slsk_font_t *f = chosen ? g_gh.f_18m : g_gh.f_16;
        gh_text_c(t, f, it->x + (int32_t)GH_BIG / 2, it->y + (int32_t)GH_BIG + 16 + 10, sl_hub_app_title(L->grid[k]),
                  chosen ? ink : muted);
    }
    if (!L->ngrid) gh_text_c(t, g_gh.f_17, (int32_t)ctx->fb.width / 2, (int32_t)GH_GRID_TOP + 60, sl_tr("hub.none"), muted);
    static const sl_pad_hint_t btn[] = { SL_PAD_HINT_CONFIRM, SL_PAD_HINT_BACK, SL_PAD_HINT_MENU, SL_PAD_HINT_NORTH };
    static const char *const what[] = { "hub.open", "hub.back", "hub.options", "hub.search" };
    gh_hints(ctx, t, btn, what, 4u);
}

static void gh_draw_page(sl_ctx_t *ctx, sl_target_t *t, const gh_layout_t *L) {
    gh_rgb_t ink = gh_col(SL_UI_COLOR_TEXT_PRIMARY), muted = gh_col(SL_UI_COLOR_TEXT_SECONDARY),
             neon = gh_col(SL_UI_COLOR_NEON);
    size_t app = g_gh.page_app;
    int open = sl_hub_app_open(app);
    gh_crumbs(ctx, t, sl_hub_app_title(app));
    gh_cover(ctx, t, app, L->pc_x, L->pc_y, L->pc_w, L->pc_h, 40u, 0);
    int32_t x = (int32_t)L->px;
    (void)gh_text(t, g_gh.f_64, x, 150 + 40, sl_hub_app_title(app), ink);
    int32_t scy = 150 + 80 + 10 + 12;
    if (open) {
        gh_mask(ctx, t, g_gh.g_dot, x - 1, scy, neon);
        (void)gh_text(t, g_gh.f_20, x + 20, scy, sl_tr("hub.is_open"), muted);
    } else {
        (void)gh_text(t, g_gh.f_20, x, scy, sl_tr("hub.is_closed"), muted);
    }
    // Continue (or Open), Close
    uint32_t ring = sl_focus_current();
    uint32_t bx = L->px;
    for (uint32_t k = 0u; k < (open ? 2u : 1u); k++) {
        int lit = ring == GH_ID(GS_ACT, k);
        sl_ui_ctx_surface(ctx, lit ? SL_UI_SURF_NIGHT_FLAT : gh_raised(GH_ID(GS_ACT, k)), bx, L->act_y, L->act_w[k], 72u, 36u);
        int32_t acy = (int32_t)(L->act_y + 36u);
        gh_rgb_t c = lit ? neon : ink;
        const slsk_entry_t *g = k == 0u ? g_gh.g_play : g_gh.g_quick[GQ_POWER];
        gh_mask(ctx, t, k == 0u ? sl_skin_find(&ctx->skin, "hub-play-18") : sl_skin_find(&ctx->skin, "win-close"),
                (int32_t)(bx + 34u + (k == 0u ? 1u : 4u)), acy, c);
        (void)g;
        (void)gh_text(t, g_gh.f_20, (int32_t)(bx + 34u + 20u + 14u), acy,
                      sl_tr(k == 0u ? (open ? "hub.continue" : "hub.open") : "hub.close"), c);
        bx += L->act_w[k] + 26u;
    }
    int32_t ncy = (int32_t)(L->act_y + 72u + 30u + 12u);
    (void)gh_text(t, g_gh.f_17, x, ncy, sl_tr("hub.fullscreen_note"), muted);
    // version, category, where it comes from
    uint32_t fy = (uint32_t)ncy + 12u + 30u, fw = ctx->fb.width > L->px + 100u ? ctx->fb.width - L->px - 100u : 600u;
    if (fw > 740u) fw = 740u;
    sl_ui_ctx_surface(ctx, SL_UI_SURF_INSET, L->px, fy, fw, 98u, 28u);
    char version[32];
    int system = 0;
    sl_hub_app_facts(app, version, sizeof(version), &system);
    const char *labels[3] = { "hub.version", "hub.category", "hub.source" };
    const char *values[3] = { version[0] ? version : "-", sl_hub_category_label((uint32_t)sl_hub_app_category(app)),
                              sl_tr(system ? "hub.source_system" : "hub.source_installed") };
    uint32_t colw = (fw - 60u) / 3u;
    for (uint32_t k = 0u; k < 3u; k++) {
        int32_t cx = (int32_t)(L->px + 30u + k * colw);
        gh_caps(t, cx, (int32_t)(fy + 26u + 8u), sl_tr(labels[k]));
        (void)gh_text(t, k == 0u ? g_gh.f_mono16 : g_gh.f_17, cx, (int32_t)(fy + 26u + 16u + 8u + 11u), values[k], ink);
    }
    static const sl_pad_hint_t btn[] = { SL_PAD_HINT_CONFIRM, SL_PAD_HINT_BACK };
    const char *what[] = { open ? "hub.continue" : "hub.open", "hub.back" };
    gh_hints(ctx, t, btn, what, 2u);
}

static void gh_draw_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    sl_clip_set(ctx, x, y, w, h);
    sl_target_t t = sl_target_from_ctx(ctx);
    gh_rgb_t bg = gh_col(SL_UI_COLOR_BG_CANVAS);
    sl_fill_rect(ctx, x, y, w, h, bg.r, bg.g, bg.b);
    static gh_layout_t L;
    gh_layout(ctx, &L);
    if (g_gh.screen == GH_HOME) gh_draw_home(ctx, &t, &L);
    else if (g_gh.screen == GH_ALL) gh_draw_all(ctx, &t, &L);
    else gh_draw_page(ctx, &t, &L);
    sl_clip_clear(ctx);
}

void sl_hub_render(sl_ctx_t *ctx) {
    if (!sl_hub_shown(ctx) || !gh_load(ctx)) return;
    sl_dirty_for_each_intersection(0u, 0u, ctx->fb.width, ctx->fb.height, gh_draw_rect, ctx);
}
