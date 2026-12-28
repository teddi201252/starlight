#include "ui_sdk.h"

#include "clipboard.h"
#include "context_menu_renderer.h"
#include "i18n.h"
#include "peos/shortcuts.h"
#include "peos/text_undo.h"
#include "starlight_input.h"   // sl_input_classic

#include "keyboard_layout.h"
#include "render/control.h"
#include "render/surface.h"
#include "starlight_internal.h"   // sl_frame_time_ns

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static sl_ui_theme_t g_runtime_theme;
static uint32_t g_runtime_theme_version = 1u;
static uint8_t g_runtime_theme_initialized = 0u;

static sl_ui_color_t sl_ui_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    sl_ui_color_t c;
    c.r = r;
    c.g = g;
    c.b = b;
    c.a = a;
    return c;
}

void sl_ui_theme_set_default(sl_ui_theme_t *theme) {
    if (!theme) return;
    theme->night = 0u;
    // Soft UI, day (design/starlight-soft-ui, tavola Componenti e colori):
    // pearl ground, ink text, night accent, neon focus.
    theme->colors[SL_UI_COLOR_BG_CANVAS] = sl_ui_rgba(0xE3u, 0xE6u, 0xECu, 255u);
    theme->colors[SL_UI_COLOR_BG_PANEL] = sl_ui_rgba(0xE3u, 0xE6u, 0xECu, 255u);
    theme->colors[SL_UI_COLOR_BG_CONTROL] = sl_ui_rgba(0xE3u, 0xE6u, 0xECu, 255u);
    theme->colors[SL_UI_COLOR_BG_CONTROL_HOVER] = sl_ui_rgba(0xEAu, 0xEDu, 0xF2u, 255u);
    theme->colors[SL_UI_COLOR_BG_CONTROL_ACTIVE] = sl_ui_rgba(0xDAu, 0xDEu, 0xE5u, 255u);
    theme->colors[SL_UI_COLOR_BORDER] = sl_ui_rgba(0xC9u, 0xCDu, 0xD6u, 255u);
    theme->colors[SL_UI_COLOR_BORDER_FOCUS] = sl_ui_rgba(0x59u, 0xD0u, 0xFFu, 255u);
    theme->colors[SL_UI_COLOR_TEXT_PRIMARY] = sl_ui_rgba(0x1Au, 0x1Du, 0x26u, 255u);
    theme->colors[SL_UI_COLOR_TEXT_SECONDARY] = sl_ui_rgba(0x5Au, 0x60u, 0x6Eu, 255u);
    theme->colors[SL_UI_COLOR_TEXT_DISABLED] = sl_ui_rgba(0x9Au, 0xA0u, 0xACu, 255u);
    theme->colors[SL_UI_COLOR_ACCENT] = sl_ui_rgba(0x11u, 0x16u, 0x26u, 255u);
    theme->colors[SL_UI_COLOR_ACCENT_HOVER] = sl_ui_rgba(0x1Cu, 0x24u, 0x40u, 255u);
    theme->colors[SL_UI_COLOR_ACCENT_ACTIVE] = sl_ui_rgba(0x0Au, 0x11u, 0x26u, 255u);
    theme->colors[SL_UI_COLOR_DANGER] = sl_ui_rgba(0xD0u, 0x4Au, 0x55u, 255u);
    theme->colors[SL_UI_COLOR_SUCCESS] = sl_ui_rgba(0x2Fu, 0xA8u, 0x7Au, 255u);
    theme->colors[SL_UI_COLOR_WARNING] = sl_ui_rgba(0xD9u, 0x9Au, 0x2Bu, 255u);
    theme->colors[SL_UI_COLOR_SHADOW_DARK] = sl_ui_rgba(0xBCu, 0xC1u, 0xCBu, 255u);
    theme->colors[SL_UI_COLOR_SHADOW_LIGHT] = sl_ui_rgba(0xFFu, 0xFFu, 0xFFu, 255u);
    theme->colors[SL_UI_COLOR_NEON] = sl_ui_rgba(0x59u, 0xD0u, 0xFFu, 255u);
    theme->colors[SL_UI_COLOR_OUTLINE] = sl_ui_rgba(0xC9u, 0xCDu, 0xD6u, 255u);
}

// Soft UI, night: the same surfaces on a deep navy ground.
void sl_ui_theme_set_night(sl_ui_theme_t *theme) {
    if (!theme) return;
    sl_ui_theme_set_default(theme);
    theme->night = 1u;
    theme->colors[SL_UI_COLOR_BG_CANVAS] = sl_ui_rgba(0x1Au, 0x21u, 0x36u, 255u);
    theme->colors[SL_UI_COLOR_BG_PANEL] = sl_ui_rgba(0x1Au, 0x21u, 0x36u, 255u);
    theme->colors[SL_UI_COLOR_BG_CONTROL] = sl_ui_rgba(0x1Au, 0x21u, 0x36u, 255u);
    theme->colors[SL_UI_COLOR_BG_CONTROL_HOVER] = sl_ui_rgba(0x22u, 0x2Au, 0x42u, 255u);
    theme->colors[SL_UI_COLOR_BG_CONTROL_ACTIVE] = sl_ui_rgba(0x14u, 0x1Au, 0x2Cu, 255u);
    theme->colors[SL_UI_COLOR_BORDER] = sl_ui_rgba(0x2Bu, 0x33u, 0x52u, 255u);
    theme->colors[SL_UI_COLOR_TEXT_PRIMARY] = sl_ui_rgba(0xEAu, 0xF4u, 0xFFu, 255u);
    theme->colors[SL_UI_COLOR_TEXT_SECONDARY] = sl_ui_rgba(0x9Fu, 0xB4u, 0xD8u, 255u);
    theme->colors[SL_UI_COLOR_TEXT_DISABLED] = sl_ui_rgba(0x5Au, 0x65u, 0x84u, 255u);
    theme->colors[SL_UI_COLOR_ACCENT] = sl_ui_rgba(0x0Bu, 0x10u, 0x20u, 255u);
    theme->colors[SL_UI_COLOR_ACCENT_HOVER] = sl_ui_rgba(0x14u, 0x1Bu, 0x30u, 255u);
    theme->colors[SL_UI_COLOR_ACCENT_ACTIVE] = sl_ui_rgba(0x07u, 0x0Au, 0x16u, 255u);
    theme->colors[SL_UI_COLOR_DANGER] = sl_ui_rgba(0xE0u, 0x60u, 0x6Au, 255u);
    theme->colors[SL_UI_COLOR_SUCCESS] = sl_ui_rgba(0x4Fu, 0xE3u, 0xB0u, 255u);
    theme->colors[SL_UI_COLOR_WARNING] = sl_ui_rgba(0xFFu, 0xB5u, 0x47u, 255u);
    theme->colors[SL_UI_COLOR_SHADOW_DARK] = sl_ui_rgba(0x0Cu, 0x10u, 0x20u, 255u);
    theme->colors[SL_UI_COLOR_SHADOW_LIGHT] = sl_ui_rgba(0x2Au, 0x33u, 0x54u, 255u);
    theme->colors[SL_UI_COLOR_OUTLINE] = sl_ui_rgba(0x2Bu, 0x33u, 0x52u, 255u);
}

const sl_ui_color_t *sl_ui_runtime_color(sl_ui_color_token_t token) {
    static const sl_ui_color_t fallback = {255u, 0u, 255u, 255u};
    if (!g_runtime_theme_initialized) {
        sl_ui_theme_set_default(&g_runtime_theme);
        g_runtime_theme_initialized = 1u;
    }
    return token < SL_UI_COLOR_COUNT ? &g_runtime_theme.colors[token] : &fallback;
}

uint8_t sl_ui_runtime_night(void) {
    return g_runtime_theme_initialized ? g_runtime_theme.night : 0u;
}

uint32_t sl_ui_runtime_version(void) {
    return g_runtime_theme_version;
}

void sl_ui_theme_apply(sl_ui_ctx_t *ui, const sl_ui_theme_t *theme) {
    if (!ui || !theme) return;
    ui->theme = *theme;
    ui->theme_initialized = 1u;
    ui->theme_version = g_runtime_theme_version;
}

void sl_ui_theme_reset(sl_ui_ctx_t *ui) {
    if (!ui) return;
    sl_ui_theme_set_default(&ui->theme);
    ui->theme_initialized = 1u;
    ui->theme_version = g_runtime_theme_version;
}

void sl_ui_theme_set_accent(sl_ui_ctx_t *ui, uint8_t r, uint8_t g, uint8_t b) {
    sl_ui_theme_set_accent_a(ui, r, g, b, 255u);
}

void sl_ui_theme_set_accent_a(sl_ui_ctx_t *ui, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (!ui) return;
    if (!ui->theme_initialized) sl_ui_theme_reset(ui);
    ui->theme.colors[SL_UI_COLOR_ACCENT] = sl_ui_rgba(r, g, b, a);
    ui->theme.colors[SL_UI_COLOR_ACCENT_HOVER] = sl_ui_rgba(
        (uint8_t)((r + 28u > 255u) ? 255u : r + 28u),
        (uint8_t)((g + 28u > 255u) ? 255u : g + 28u),
        (uint8_t)((b + 28u > 255u) ? 255u : b + 28u), a);
    ui->theme.colors[SL_UI_COLOR_ACCENT_ACTIVE] = sl_ui_rgba(
        (uint8_t)((r > 24u) ? (r - 24u) : 0u),
        (uint8_t)((g > 24u) ? (g - 24u) : 0u),
        (uint8_t)((b > 24u) ? (b - 24u) : 0u), a);
}

const sl_ui_color_t *sl_ui_theme_color(const sl_ui_ctx_t *ui, sl_ui_color_token_t token) {
    static const sl_ui_color_t fallback = {255u, 0u, 255u, 255u};
    if (!ui || token >= SL_UI_COLOR_COUNT) return &fallback;
    return &ui->theme.colors[token];
}

void sl_ui_theme_runtime_set(const sl_ui_theme_t *theme) {
    if (!theme) return;
    g_runtime_theme = *theme;
    g_runtime_theme_initialized = 1u;
    g_runtime_theme_version++;
    if (g_runtime_theme_version == 0u) g_runtime_theme_version = 1u;
}

// The theme's colours did not change but what is drawn with them did (the
// skin baked again from them): everything that kept something looks again.
void sl_ui_runtime_touch(void) {
    g_runtime_theme_version++;
    if (g_runtime_theme_version == 0u) g_runtime_theme_version = 1u;
}

void sl_ui_theme_runtime_get(sl_ui_theme_t *out) {
    if (!out) return;
    if (!g_runtime_theme_initialized) {
        sl_ui_theme_set_default(&g_runtime_theme);
        g_runtime_theme_initialized = 1u;
    }
    *out = g_runtime_theme;
}

static void sl_ui_fill_tok(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h, sl_ui_color_token_t token) {
    const sl_ui_color_t *c = sl_ui_theme_color(ui, token);
    if (c->a >= 255u) sl_fill_rect(ui->ctx, x, y, w, h, c->r, c->g, c->b);
    else sl_fill_rect_a(ui->ctx, x, y, w, h, c->r, c->g, c->b, c->a);
}

static void sl_ui_fill_selection(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    const sl_ui_color_t *c = sl_ui_theme_color(ui, SL_UI_COLOR_NEON);
    if (!ui || !ui->ctx || w == 0u || h == 0u) return;
    sl_fill_rect_a(ui->ctx, x, y, w, h, c->r, c->g, c->b, 90u);
}

// ------------------------------------------------------------ soft UI faces
//
// With the skin loaded, labels and controls use Outfit and text fields use
// JetBrains Mono on a fixed integer cell, so the column arithmetic of the
// fields (carets, selections, hits) keeps working. Without it, the global
// font as before.

#define SL_UI_MONO_CELL_W 8u

static struct {
    const sl_skin_t *skin;
    uint32_t version;             // the theme's: a skin over the main one may bring its own fonts
    const slsk_font_t *ui[4];     // 14, 16, 20, 24 px
    const slsk_font_t *mono;
} g_faces;

static void sl_ui_faces_load(const sl_ctx_t *ctx) {
    if (!ctx || !ctx->skin_loaded) return;
    // Looked up again when the skin changes (docs/skin-colors-plan.md, phase
    // 8): a theme's skin may have fonts, and the one before is freed.
    uint32_t version = sl_ui_runtime_version();
    if (g_faces.skin == &ctx->skin && g_faces.version == version) return;
    static const char *names[4] = { "ui-14", "ui-16", "ui-20", "ui-24" };
    memset(&g_faces, 0, sizeof(g_faces));
    g_faces.skin = &ctx->skin;
    g_faces.version = version;
    for (int i = 0; i < 4; i++) {
        const slsk_entry_t *e = sl_skin_find(&ctx->skin, names[i]);
        g_faces.ui[i] = e ? sl_skin_font(&ctx->skin, e) : NULL;
    }
    const slsk_entry_t *m = sl_skin_find(&ctx->skin, "mono-13");
    g_faces.mono = m ? sl_skin_font(&ctx->skin, m) : NULL;
}

// The label face for the app's font size (0 = default).
static const slsk_font_t *sl_ui_face(const sl_ui_ctx_t *ui) {
    if (!ui || !ui->ctx || !ui->ctx->skin_loaded) return NULL;
    sl_ui_faces_load(ui->ctx);
    uint32_t px = ui->font_px;
    int i = (px == 0u || px <= 15u) ? 0 : (px <= 18u ? 1 : (px <= 22u ? 2 : 3));
    return g_faces.ui[i];
}

static const slsk_font_t *sl_ui_mono(const sl_ui_ctx_t *ui) {
    if (!ui || !ui->ctx || !ui->ctx->skin_loaded) return NULL;
    sl_ui_faces_load(ui->ctx);
    return g_faces.mono;
}

// Height of the capitals: proportional text is laid out by it, so a label
// placed at y covers about what the old 8 px font did and the layouts the
// apps made for it still fit (descenders hang below, as they would).
static uint32_t sl_ui_cap(const slsk_font_t *f) {
    return ((uint32_t)f->px * 72u + 50u) / 100u;
}

// Proportional text with its capitals' top at y.
static void sl_ui_text_tok(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, const char *text, sl_ui_color_token_t token) {
    const sl_ui_color_t *c = sl_ui_theme_color(ui, token);
    const slsk_font_t *f = sl_ui_face(ui);
    if (f) {
        (void)sl_draw_text_face(ui->ctx, f, (int32_t)x, (int32_t)(y + sl_ui_cap(f)), text, c->r, c->g, c->b);
        return;
    }
    sl_draw_text_px(ui->ctx, x, y, text, c->r, c->g, c->b, ui->font_px);
}

// The text on a night surface (a primary button, the chosen segment): the
// theme's neon, or the skin's own (control night-text: white on Acciaio's
// red, phase 16 of docs/skin-colors-plan.md).
void sl_ui_veil_rgb(uint8_t rgb[3]) {
    sl_surf_style_t st = { 0 };
    st.fill_r = 0x0Bu, st.fill_g = 0x10u, st.fill_b = 0x20u;
    sl_skin_style("veil", &st);
    rgb[0] = st.fill_r, rgb[1] = st.fill_g, rgb[2] = st.fill_b;
}

void sl_ui_night_ink(uint8_t rgb[3]) {
    const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    sl_surf_style_t st = { 0 };
    st.fill_r = n->r, st.fill_g = n->g, st.fill_b = n->b;
    sl_skin_style("night-text", &st);
    rgb[0] = st.fill_r, rgb[1] = st.fill_g, rgb[2] = st.fill_b;
}

static void sl_ui_text_night(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, const char *text) {
    const sl_ui_color_t *n = sl_ui_theme_color(ui, SL_UI_COLOR_NEON);
    sl_surf_style_t st = { 0 };
    st.fill_r = n->r, st.fill_g = n->g, st.fill_b = n->b;
    sl_skin_style("night-text", &st);
    const slsk_font_t *f = sl_ui_face(ui);
    if (f) {
        (void)sl_draw_text_face(ui->ctx, f, (int32_t)x, (int32_t)(y + sl_ui_cap(f)), text, st.fill_r, st.fill_g, st.fill_b);
        return;
    }
    sl_draw_text_px(ui->ctx, x, y, text, st.fill_r, st.fill_g, st.fill_b, ui->font_px);
}

static uint32_t sl_ui_text_width(const sl_ui_ctx_t *ui, const char *text) {
    const slsk_font_t *f = sl_ui_face(ui);
    if (f) return sl_text_width(f, text);
    return sl_text_measure_width_px(text, ui ? ui->font_px : 0u);
}

// Cell metrics of the text fields.
static uint32_t sl_ui_font_w(const sl_ui_ctx_t *ui) {
    if (sl_ui_mono(ui)) return SL_UI_MONO_CELL_W;
    uint32_t w = sl_text_cell_w_px(ui ? ui->font_px : 0u);
    return w ? w : 8u;
}

static uint32_t sl_ui_font_h(const sl_ui_ctx_t *ui) {
    const slsk_font_t *m = sl_ui_mono(ui);
    if (m) return (uint32_t)(m->ascent + m->descent + 2);
    uint32_t h = sl_text_cell_h_px(ui ? ui->font_px : 0u);
    return h ? h : 8u;
}

// Mono text on the field cells, top at y: each character centred in its cell.
static void sl_ui_text_cells(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, const char *text, sl_ui_color_token_t token) {
    const slsk_font_t *m = sl_ui_mono(ui);
    if (!m) {
        sl_ui_text_tok(ui, x, y, text, token);
        return;
    }
    const sl_ui_color_t *c = sl_ui_theme_color(ui, token);
    sl_target_t t = sl_target_from_ctx(ui->ctx);
    const slsk_glyph_t *gl = sl_skin_glyphs(m);
    const uint8_t *atlas = sl_skin_atlas(m);
    int32_t base = (int32_t)y + 1 + m->ascent;
    int32_t pen = (int32_t)x;
    const char *s = text;
    while (*s) {
        uint32_t cp = sl_utf8_next(&s);
        int gi = sl_skin_glyph_index(m, cp);
        if (gi >= 0 && gl[gi].w) {
            const slsk_glyph_t *g = &gl[gi];
            int32_t gx = pen + ((int32_t)SL_UI_MONO_CELL_W * 64 - (int32_t)g->advance) / 128 + g->xoff;
            sl_blit_mask(&t, atlas + (size_t)g->y * m->atlas_w + g->x, g->w, g->h, m->atlas_w,
                         gx, base + g->yoff, c->r, c->g, c->b, 255u);
        } else if (gi < 0 && g_sl_text_missing) {   // from the font file, centred in its cell (phase 12)
            slsk_glyph_t g;
            memset(&g, 0, sizeof(g));
            const uint8_t *bmp = g_sl_text_missing(m, cp, &g);
            if (bmp && g.w && g.h) {
                int32_t gx = pen + ((int32_t)SL_UI_MONO_CELL_W * 64 - (int32_t)g.advance) / 128 + g.xoff;
                sl_blit_mask(&t, bmp, g.w, g.h, g.w, gx, base + g.yoff, c->r, c->g, c->b, 255u);
            }
        }
        pen += (int32_t)SL_UI_MONO_CELL_W;
    }
}

// The top of a line of proportional text centred in [y, y + h).
static uint32_t sl_ui_text_center_y(const sl_ui_ctx_t *ui, uint32_t y, uint32_t h) {
    const slsk_font_t *f = sl_ui_face(ui);
    uint32_t fh = f ? sl_ui_cap(f) : sl_ui_font_h(ui);
    return y + ((h > fh) ? ((h - fh) / 2u) : 0u);
}

// ----------------------------------------------------------- soft UI surfaces


// The outline's alpha: the theme's outline as strong as the shadows are
// weak (both shadows opaque: none; both transparent: all of it), times its
// own alpha (docs/skin-colors-plan.md, phase 4).
uint8_t sl_ui_outline_alpha(const sl_ui_color_t *outline, const sl_ui_color_t *dark, const sl_ui_color_t *light) {
    return sl_ctl_outline_alpha((const sl_ctl_color_t *)(const void *)outline, (const sl_ctl_color_t *)(const void *)dark,
                                (const sl_ctl_color_t *)(const void *)light);
}

static void sl_ui_surface_style(sl_ui_ctx_t *ui, const sl_surf_style_t *style, uint32_t x, uint32_t y, uint32_t w,
                                uint32_t h, uint32_t r);

// The controls' surfaces come from the skin ("control KIND ..." lines,
// docs/skin-colors-plan.md, phase 10): read in a table when the skin or the
// mode changes, their colours taken from the theme at each draw. The kinds
// in the order of sl_ui_surf_kind_t, then SL_UI_SURF_PANEL and PANEL_WELL.
_Static_assert(SLSK_TOK_OUTLINE == (int)SL_UI_COLOR_OUTLINE && SLSK_TOK_COUNT == (int)SL_UI_COLOR_COUNT,
               "the skin's colour names are the theme's tokens");
_Static_assert(sizeof(sl_ctl_color_t) == sizeof(sl_ui_color_t), "a theme colour, the same bytes");
#define SL_UI_CTL_KINDS (SL_UI_SURF_DARK + 1u)
static const char *const k_ui_ctl_names[SL_UI_CTL_KINDS] = {
    "raised", "raised-hi", "inset", "flat", "night", "night-glow", "neon-dot", "night-flat",
    "neon-hi", "neon-flat", "drop-edge", "drop-fill", "band", "panel", "panel-well", "dark",
};

static struct {
    uint8_t loaded;
    uint8_t night;
    uint32_t seen;
    int32_t radius;                     // -1: what the app asks
    uint8_t have[SL_UI_CTL_KINDS];
    slsk_control_t c[SL_UI_CTL_KINDS];  // copies: the skin they came from may go
    const slsk_entry_t *img[SL_UI_CTL_KINDS];   // a picture instead (ctl-KIND-a), looked up again when the skin changes
} g_ui_ctl;

static void sl_ui_controls_load(const sl_ui_ctx_t *ui) {
    uint8_t night = sl_ui_runtime_night();
    int stale = sl_skin_stale(&g_ui_ctl.seen);
    if (g_ui_ctl.loaded && !stale && g_ui_ctl.night == night) return;
    g_ui_ctl.loaded = 1u;
    g_ui_ctl.night = night;
    const sl_skin_t *skin = &ui->ctx->skin;
    for (uint32_t k = 0; k < SL_UI_CTL_KINDS; k++) {
        // "control-KIND-n", the night's own, else "control-KIND" that serves both
        char name[SLSK_NAME_MAX];
        size_t pl = sizeof(SLSK_CONTROL_PREFIX) - 1u, kl = strlen(k_ui_ctl_names[k]);
        memcpy(name, SLSK_CONTROL_PREFIX, pl);
        memcpy(name + pl, k_ui_ctl_names[k], kl);
        memcpy(name + pl + kl, "-n", 3u);
        const slsk_entry_t *e = night ? sl_skin_find(skin, name) : NULL;
        if (!e) {
            name[pl + kl] = '\0';
            e = sl_skin_find(skin, name);
        }
        g_ui_ctl.have[k] = (uint8_t)(e && e->kind == SLSK_KIND_CONTROL && e->size == sizeof(slsk_control_t));
        if (g_ui_ctl.have[k]) memcpy(&g_ui_ctl.c[k], sl_skin_data(skin, e), sizeof(slsk_control_t));
        // a picture of the skin for it (phase 17): "surface ctl-KIND-a image=..."
        // ("ctl-KIND-n-a" at night first), drawn in nine slices at each size
        char pic[SLSK_NAME_MAX];
        snprintf(pic, sizeof(pic), "ctl-%s%s-a", k_ui_ctl_names[k], night ? "-n" : "");
        const slsk_entry_t *im = sl_skin_find(skin, pic);
        if (!im && night) {
            snprintf(pic, sizeof(pic), "ctl-%s-a", k_ui_ctl_names[k]);
            im = sl_skin_find(skin, pic);
        }
        g_ui_ctl.img[k] = (im && (im->kind == SLSK_KIND_PREMUL || im->kind == SLSK_KIND_OPAQUE)) ? im : NULL;
        if (k == SL_UI_SURF_DARK && !g_ui_ctl.have[k] && !g_ui_ctl.img[k]) {   // no dark card of its own: as night
            g_ui_ctl.have[k] = g_ui_ctl.have[SL_UI_SURF_NIGHT];
            g_ui_ctl.c[k] = g_ui_ctl.c[SL_UI_SURF_NIGHT];
            g_ui_ctl.img[k] = g_ui_ctl.img[SL_UI_SURF_NIGHT];
        }
    }
    const char *w = sl_skin_metric_word(skin, "controls", "radius", NULL);
    int32_t r = sl_skin_metric_int(skin, "controls", "radius", -1);
    g_ui_ctl.radius = (w || r < 0) ? -1 : r;
}

static void sl_ui_surface_style(sl_ui_ctx_t *ui, const sl_surf_style_t *style, uint32_t x, uint32_t y, uint32_t w,
                                uint32_t h, uint32_t r);

// Starlight's own surfaces by name (phase 14): the skin's entry, kept by
// the name's address (a literal) until the skin or the mode changes.
#define SL_SKIN_STYLES_MAX 64u
static const sl_skin_t *g_style_skin;
static struct {
    const char *name;
    uint32_t version;   // the theme's + 1 (0: not looked up)
    uint8_t night;
    uint8_t have;
    slsk_control_t c;
} g_styles[SL_SKIN_STYLES_MAX];

void sl_skin_style_init(const sl_skin_t *skin) {
    g_style_skin = skin;
    memset(g_styles, 0, sizeof(g_styles));
}

int sl_skin_style(const char *name, sl_surf_style_t *st) {
    if (!g_style_skin || !name || !st) return 0;
    uint32_t i = 0u;
    while (i < SL_SKIN_STYLES_MAX && g_styles[i].name && g_styles[i].name != name) i++;
    if (i == SL_SKIN_STYLES_MAX) return 0;   // more names than room: the code's look
    uint32_t version = sl_ui_runtime_version() + 1u;
    uint8_t night = sl_ui_runtime_night();
    if (g_styles[i].name != name || g_styles[i].version != version || g_styles[i].night != night) {
        g_styles[i].name = name;
        g_styles[i].version = version;
        g_styles[i].night = night;
        char full[SLSK_NAME_MAX];
        size_t pl = sizeof(SLSK_CONTROL_PREFIX) - 1u, nl = strlen(name);
        const slsk_entry_t *e = NULL;
        if (pl + nl + 2u < SLSK_NAME_MAX) {
            memcpy(full, SLSK_CONTROL_PREFIX, pl);
            memcpy(full + pl, name, nl);
            memcpy(full + pl + nl, "-n", 3u);
            if (night) e = sl_skin_find(g_style_skin, full);
            if (!e) {
                full[pl + nl] = '\0';
                e = sl_skin_find(g_style_skin, full);
            }
        }
        g_styles[i].have = (uint8_t)(e && e->kind == SLSK_KIND_CONTROL && e->size == sizeof(slsk_control_t));
        if (g_styles[i].have) memcpy(&g_styles[i].c, sl_skin_data(g_style_skin, e), sizeof(slsk_control_t));
    }
    if (!g_styles[i].have) return 0;
    if (!g_runtime_theme_initialized) (void)sl_ui_runtime_color(SL_UI_COLOR_BG_CANVAS);
    sl_ctl_style(&g_styles[i].c, (const sl_ctl_color_t *)(const void *)g_runtime_theme.colors, st);
    return 1;
}

void sl_skin_ink(const char *name, uint8_t rgb[3]) {
    sl_surf_style_t st;
    if (!rgb || !sl_skin_style(name, &st)) return;
    rgb[0] = st.fill_r, rgb[1] = st.fill_g, rgb[2] = st.fill_b;
}

// Draw a soft UI surface at the exact size: rendered once per size and
// theme, then copied from the cache.
static void sl_ui_surface(sl_ui_ctx_t *ui, sl_ui_surf_kind_t kind, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                          uint32_t r) {
    if (!ui || !ui->ctx || w == 0u || h == 0u || (uint32_t)kind >= SL_UI_CTL_KINDS) return;
    if (ui->ctx->skin_loaded) sl_ui_controls_load(ui);
    if (ui->ctx->skin_loaded && g_ui_ctl.img[kind]) {   // the skin's picture, in nine slices
        const slsk_entry_t *e = g_ui_ctl.img[kind];
        sl_draw_skin(ui->ctx, e, (int32_t)x, (int32_t)y, w, h);
        return;
    }
    if (!ui->ctx->skin_loaded || !g_ui_ctl.have[kind]) {   // no skin: the flat look of before
        sl_ui_fill_tok(ui, x, y, w, h, kind >= SL_UI_SURF_NIGHT ? SL_UI_COLOR_ACCENT : SL_UI_COLOR_BG_CONTROL);
        return;
    }
    if (g_ui_ctl.radius >= 0) {   // a skin's own corners (sharp ones: 0)
        uint32_t m = (w < h ? w : h) / 2u;
        r = (uint32_t)g_ui_ctl.radius < m ? (uint32_t)g_ui_ctl.radius : m;
    }
    sl_surf_style_t st;
    sl_ctl_style(&g_ui_ctl.c[kind], (const sl_ctl_color_t *)(const void *)ui->theme.colors, &st);
    sl_ui_surface_style(ui, &st, x, y, w, h, r);
}

// A surface the skin may give a name of its own (docs/skin-colors-plan.md,
// phase 17): "pressed" (a button held down, apart from a field's inset),
// "switch-on" (the track of a switch that is on), "switch-knob-on" (its
// knob). Without the line, the kind of before.
static void sl_ui_surface_as(sl_ui_ctx_t *ui, const char *name, sl_ui_surf_kind_t kind, uint32_t x, uint32_t y,
                             uint32_t w, uint32_t h, uint32_t r) {
    sl_surf_style_t st;
    if (!name || !ui || !ui->ctx || !ui->ctx->skin_loaded || !sl_skin_style(name, &st)) {
        sl_ui_surface(ui, kind, x, y, w, h, r);
        return;
    }
    sl_ui_controls_load(ui);
    if (g_ui_ctl.radius >= 0) {   // the skin's own corners, as the controls'
        uint32_t m = (w < h ? w : h) / 2u;
        r = (uint32_t)g_ui_ctl.radius < m ? (uint32_t)g_ui_ctl.radius : m;
    }
    sl_ui_surface_style(ui, &st, x, y, w, h, r);
}

// A surface of a style of its own (the plancia's, design/pegasus-barra/):
// from the cache, its inside filled when it is big.
static void sl_ui_surface_style(sl_ui_ctx_t *ui, const sl_surf_style_t *style, uint32_t x, uint32_t y, uint32_t w,
                                uint32_t h, uint32_t r) {
    if (!ui || !ui->ctx || w == 0u || h == 0u) return;
    if (!ui->ctx->skin_loaded) {
        sl_fill_rect(ui->ctx, x, y, w, h, style->fill_r, style->fill_g, style->fill_b);
        return;
    }
    sl_surf_style_t st = *style;
    const sl_surf_t *s = sl_surf_get(&st, w, h, r);
    if (!s) {
        sl_ui_fill_tok(ui, x, y, w, h, SL_UI_COLOR_BG_CONTROL);
        return;
    }
    slsk_entry_t e;
    memset(&e, 0, sizeof(e));
    e.kind = SLSK_KIND_PREMUL;
    e.width = (uint16_t)s->w;
    e.height = (uint16_t)s->h;
    sl_target_t t = sl_target_from_ctx(ui->ctx);
    int32_t sx = (int32_t)x - (int32_t)s->pad_l, sy = (int32_t)y - (int32_t)s->pad_t;

    // Away from its edges a surface is its fill: past the corners and the
    // reach of its inner shadows. A big one (a text area) fills that inside
    // and blends only the ring around it.
    uint32_t m = r;
    for (uint8_t i = 0; i < st.shadow_count; i++) {
        if (!st.shadows[i].inset) continue;
        int32_t d = st.shadows[i].dx < 0 ? -st.shadows[i].dx : st.shadows[i].dx;
        int32_t dy = st.shadows[i].dy < 0 ? -st.shadows[i].dy : st.shadows[i].dy;
        if (dy > d) d = dy;
        uint32_t reach = (uint32_t)d + (3u * st.shadows[i].blur + 1u) / 2u;
        if (reach > m) m = reach;
    }
    m += 2u;
    if (st.shadow_count == 4u || w < 2u * m + 64u || h < 2u * m + 32u) {   // see-through: blended all of it
        sl_blit_sprite(&t, &e, s->px, sx, sy, s->w, s->h);
        return;
    }
    sl_fill_rect(ui->ctx, x + m, y + m, w - 2u * m, h - 2u * m, st.fill_r, st.fill_g, st.fill_b);
    int32_t ix0 = (int32_t)(x + m), iy0 = (int32_t)(y + m), ix1 = (int32_t)(x + w - m), iy1 = (int32_t)(y + h - m);
    int32_t ex = sx + (int32_t)s->w, ey = sy + (int32_t)s->h;
    const int32_t strips[4][4] = {
        { sx, sy, ex, iy0 }, { sx, iy1, ex, ey }, { sx, iy0, ix0, iy1 }, { ix1, iy0, ex, iy1 },
    };
    for (int k = 0; k < 4; k++) {
        sl_target_t tt = t;
        if (strips[k][0] > tt.clip_x0) tt.clip_x0 = strips[k][0];
        if (strips[k][1] > tt.clip_y0) tt.clip_y0 = strips[k][1];
        if (strips[k][2] < tt.clip_x1) tt.clip_x1 = strips[k][2];
        if (strips[k][3] < tt.clip_y1) tt.clip_y1 = strips[k][3];
        if (tt.clip_x1 <= tt.clip_x0 || tt.clip_y1 <= tt.clip_y0) continue;
        sl_blit_sprite(&tt, &e, s->px, sx, sy, s->w, s->h);
    }
}

// For Starlight's own popups (menus, cards): the runtime theme, no app.
void sl_ui_ctx_surface(sl_ctx_t *ctx, sl_ui_surf_kind_t kind, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                       uint32_t r) {
    static sl_ui_ctx_t tmp;
    tmp.ctx = ctx;
    sl_ui_theme_runtime_get(&tmp.theme);
    tmp.theme_initialized = 1u;
    sl_ui_surface(&tmp, kind, x, y, w, h, r);
}

const slsk_font_t *sl_ui_ctx_face(sl_ctx_t *ctx) {
    static sl_ui_ctx_t tmp;
    tmp.ctx = ctx;
    tmp.font_px = 0u;
    return sl_ui_face(&tmp);
}

uint32_t sl_ui_ctx_text_width(sl_ctx_t *ctx, const char *text) {
    const slsk_font_t *f = sl_ui_ctx_face(ctx);
    return f ? sl_text_width(f, text) : sl_text_measure_width(text);
}

int sl_ui_ctx_mono_cell(sl_ctx_t *ctx, uint32_t *cell_w, uint32_t *cell_h) {
    static sl_ui_ctx_t tmp;
    tmp.ctx = ctx;
    if (!sl_ui_mono(&tmp)) return 0;
    *cell_w = sl_ui_font_w(&tmp);
    *cell_h = sl_ui_font_h(&tmp);
    return 1;
}

void sl_ui_ctx_mono_text(sl_ctx_t *ctx, uint32_t x, uint32_t y, const char *text, uint8_t r, uint8_t g, uint8_t b) {
    static sl_ui_ctx_t tmp;
    tmp.ctx = ctx;
    tmp.theme_initialized = 1u;
    tmp.theme.colors[SL_UI_COLOR_TEXT_PRIMARY] = sl_ui_rgba(r, g, b, 255u);
    sl_ui_text_cells(&tmp, x, y, text, SL_UI_COLOR_TEXT_PRIMARY);
}

static uint32_t sl_ui_pill_r(uint32_t h, uint32_t max_r) {
    uint32_t r = h / 2u;
    return r > max_r ? max_r : r;
}

static void sl_ui_selection_collapse(sl_ui_ctx_t *ui, uint32_t id, uint32_t pos) {
    if (!ui) return;
    ui->text_select_id = id;
    ui->text_select_anchor_pos = pos;
    ui->text_select_focus_pos = pos;
}

static uint8_t sl_ui_selection_range(const sl_ui_ctx_t *ui, uint32_t id, uint32_t *out_start, uint32_t *out_end) {
    uint32_t a = 0u, b = 0u;
    if (!ui || ui->text_select_id != id) return 0u;
    a = ui->text_select_anchor_pos;
    b = ui->text_select_focus_pos;
    if (a == b) return 0u;
    if (a > b) {
        uint32_t tmp = a;
        a = b;
        b = tmp;
    }
    if (out_start) *out_start = a;
    if (out_end) *out_end = b;
    return 1u;
}

static void sl_ui_move_caret(sl_ui_ctx_t *ui, uint32_t id, uint32_t old_pos, uint32_t new_pos, uint8_t extend_selection) {
    if (!ui) return;
    ui->text_caret_id = id;
    ui->text_caret_pos = new_pos;
    if (extend_selection) {
        if (ui->text_select_id != id || ui->text_select_anchor_pos == ui->text_select_focus_pos) {
            ui->text_select_id = id;
            ui->text_select_anchor_pos = old_pos;
        }
        ui->text_select_focus_pos = new_pos;
        return;
    }
    sl_ui_selection_collapse(ui, id, new_pos);
}

static uint8_t sl_ui_text_delete_selection(sl_ui_ctx_t *ui, uint32_t id,
                                           char *text, uint32_t *len, uint32_t *caret);
static uint8_t sl_ui_text_apply_paste(sl_ui_ctx_t *ui, uint32_t id,
                                      char *text, uint32_t *len, uint32_t text_cap, uint32_t *caret);
static uint8_t sl_ui_text_apply_bytes(sl_ui_ctx_t *ui, uint32_t id, char *text, uint32_t *len, uint32_t text_cap,
                                      uint32_t *caret, const char *clip_text, uint32_t clip_len);
static uint8_t sl_ui_utf8_is_cont(char c);
static uint32_t sl_ui_utf8_count_between(const char *text, uint32_t start, uint32_t end);
static uint32_t sl_ui_utf8_prev_pos(const char *text, uint32_t pos);
static uint32_t sl_ui_utf8_advance_cols(const char *text, uint32_t pos, uint32_t len, uint32_t cols);
static uint32_t sl_ui_text_line_col_at(const char *text, uint32_t pos, uint32_t *col_out);

static void sl_ui_field_menu_draw(sl_ui_ctx_t *ui);

static uint8_t sl_ui_field_is_secret(const sl_ui_ctx_t *ui, uint32_t id) {
    return ui && ui->field_secret && ui->field_secret(ui->field_menu_app_user, id);
}

// The focused field's line with the caret, as the keyboard on the screen
// shows it (ui_sdk.h field_line): the caret's line of a text area, the end
// near the caret when it is long, asterisks for a password.
static void sl_ui_field_line_note(sl_ui_ctx_t *ui, uint32_t id, const char *text) {
    uint32_t caret = ui->text_caret_pos, len = (uint32_t)strlen(text);
    if (caret > len) caret = len;
    uint32_t a = caret, b = caret;
    while (a > 0u && text[a - 1u] != '\n') a--;
    while (b < len && text[b] != '\n') b++;
    uint8_t secret = sl_ui_field_is_secret(ui, id);
    uint32_t cap = (uint32_t)sizeof(ui->field_line) - 1u;
    // long: keep what ends at the caret (UTF-8 whole)
    while (caret - a > cap - 8u) {
        a++;
        while (a < caret && ((unsigned char)text[a] & 0xC0u) == 0x80u) a++;
    }
    uint32_t n = 0u, at = 0u;
    for (uint32_t p = a; p < b && n < cap;) {
        if (p == caret) at = n;
        uint32_t q = p + 1u;
        while (q < b && ((unsigned char)text[q] & 0xC0u) == 0x80u) q++;
        if (secret) ui->field_line[n++] = '*';
        else if (n + (q - p) <= cap) { memcpy(ui->field_line + n, text + p, q - p); n += q - p; }
        else break;
        p = q;
    }
    if (caret >= b) at = n;
    ui->field_line[n] = '\0';
    ui->field_line_caret = at;
    ui->field_line_id = id;
}

static uint8_t sl_ui_clipboard_copy_selection(const sl_ui_ctx_t *ui, uint32_t id, const char *text) {
    uint32_t sel_start = 0u, sel_end = 0u;
    if (!ui || !text) return 0u;
    if (sl_ui_field_is_secret(ui, id)) return 0u;   // a password never goes to the clipboard
    if (!sl_ui_selection_range(ui, id, &sel_start, &sel_end)) return 0u;
    return sl_clipboard_set_text(text + sel_start, sel_end - sel_start);
}

// ---- the fields' text (docs/skin-colors-plan.md, phase 19, step 9) ----------
//
// A field's text is in the interface's face (the labels' one, a theme's
// font when it has one), placed by the real width of each letter with its
// kerning: the caret, the selection, a click and the scrolling. A text area
// that asks for it (SL_UI_TA_MONO: an editor of code, Voyager) keeps the
// mono cells, one fixed width per character; without a skin, the cells too.

static uint32_t sl_ui_ta_flags(const sl_ui_ctx_t *ui, uint32_t id);
static uint32_t sl_ui_text_pos_from_line_col(const char *text, uint32_t target_line, uint32_t target_col);
static uint32_t sl_ui_text_line_end(const char *text, uint32_t start);

typedef struct {
    const slsk_font_t *f;   // the face (NULL: no skin, the global font's cells)
    uint8_t cells;          // a fixed cell for each character
    uint8_t secret;         // a password: an asterisk for each character
} sl_fld_t;

static sl_fld_t sl_ui_fld(const sl_ui_ctx_t *ui, uint32_t id) {
    sl_fld_t d = { NULL, 1u, sl_ui_field_is_secret(ui, id) };
    if (!(sl_ui_ta_flags(ui, id) & SL_UI_TA_MONO)) {
        const slsk_font_t *f = sl_ui_face(ui);
        if (f) {
            d.f = f;
            d.cells = 0u;
            return d;
        }
    }
    d.f = sl_ui_mono(ui);
    return d;
}

// A line's height: the face's ascent and descent and 2 (the cells' too).
static uint32_t sl_fld_h(const sl_ui_ctx_t *ui, const sl_fld_t *d) {
    if (!d->cells && d->f) return (uint32_t)(d->f->ascent + d->f->descent + 2);
    return sl_ui_font_h(ui);
}

// The top of a line in the middle of [y, y + h): its real ascent and descent.
static uint32_t sl_fld_center_y(const sl_ui_ctx_t *ui, const sl_fld_t *d, uint32_t y, uint32_t h) {
    uint32_t fh = sl_fld_h(ui, d);
    return y + ((h > fh) ? ((h - fh) / 2u) : 0u);
}

// The width of text[a, b) in pixels.
static uint32_t sl_fld_w(const sl_ui_ctx_t *ui, const sl_fld_t *d, const char *text, uint32_t a, uint32_t b) {
    if (b <= a) return 0u;
    if (d->cells) return sl_ui_utf8_count_between(text, a, b) * sl_ui_font_w(ui);
    if (d->secret) return sl_ui_utf8_count_between(text, a, b) * sl_text_width(d->f, "*");
    return sl_text_width_n(d->f, text + a, b - a);
}

// The character boundary in [a, b] nearest px pixels from a's left (cells:
// the cell under px, as before).
static uint32_t sl_fld_hit(const sl_ui_ctx_t *ui, const sl_fld_t *d, const char *text, uint32_t a, uint32_t b,
                           uint32_t px) {
    if (b <= a) return a;
    if (d->cells) return sl_ui_utf8_advance_cols(text, a, b, px / sl_ui_font_w(ui));
    if (d->secret) {
        uint32_t aw = sl_text_width(d->f, "*");
        return sl_ui_utf8_advance_cols(text, a, b, aw ? (px + aw / 2u) / aw : 0u);
    }
    return a + (uint32_t)sl_text_hit(d->f, text + a, b - a, (int32_t)px);
}

// The text (already cut to what shows) with its line's top at y.
static void sl_fld_draw(sl_ui_ctx_t *ui, const sl_fld_t *d, uint32_t x, uint32_t y, const char *text,
                        sl_ui_color_token_t token) {
    if (d->cells || !d->f) {
        sl_ui_text_cells(ui, x, y, text, token);
        return;
    }
    const sl_ui_color_t *c = sl_ui_theme_color(ui, token);
    (void)sl_draw_text_face(ui->ctx, d->f, (int32_t)x, (int32_t)y + 1 + d->f->ascent, text, c->r, c->g, c->b);
}

// Where a one-line field starts to show its text: its scroll, on a character.
static uint32_t sl_ui_text_input_start(const sl_ui_ctx_t *ui, const char *text, uint32_t len) {
    uint32_t start = ui->text_input_scroll_col;
    if (start > len) start = len;
    if (start > 0u && sl_ui_utf8_is_cont(text[start])) start = sl_ui_utf8_prev_pos(text, start);
    return start;
}

static void sl_ui_text_input_copy_point(const sl_ui_ctx_t *ui, uint32_t id,
                                        uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                        const char *text, uint32_t len,
                                        int32_t *out_x, int32_t *out_y) {
    if (!ui || !out_x || !out_y) return;
    sl_fld_t d = sl_ui_fld(ui, id);
    uint32_t avail = (w > 12u) ? (w - 12u) : 0u;
    uint32_t start = sl_ui_text_input_start(ui, text, len);
    uint32_t caret = ui->text_caret_pos;
    if (caret < start) caret = start;
    if (caret > len) caret = len;
    uint32_t cx = sl_fld_w(ui, &d, text, start, caret);
    if (cx > avail) cx = avail;
    *out_x = (int32_t)(x + 6u + cx);
    *out_y = (int32_t)(sl_fld_center_y(ui, &d, y, h) + (sl_fld_h(ui, &d) / 2u));
}

static uint32_t sl_ui_ta_gutter(const sl_ui_ctx_t *ui, uint32_t id, const char *text, uint32_t *digits_out);

static void sl_ui_text_area_copy_point(const sl_ui_ctx_t *ui, uint32_t id,
                                       uint32_t x, uint32_t y,
                                       const char *text,
                                       int32_t *out_x, int32_t *out_y) {
    uint32_t caret_col = 0u, caret_line = 0u, fw = 0u, fh = 0u;
    uint32_t draw_col = 0u, draw_line = 0u;
    if (!ui || !out_x || !out_y) return;
    sl_fld_t fd = sl_ui_fld(ui, id);
    fw = sl_ui_font_w(ui);
    fh = sl_fld_h(ui, &fd);
    caret_line = sl_ui_text_line_col_at(text, ui->text_caret_pos, &caret_col);
    draw_col = (caret_col > ui->text_area_scroll_col) ? (caret_col - ui->text_area_scroll_col) : 0u;
    draw_line = (caret_line > ui->text_area_scroll_line) ? (caret_line - ui->text_area_scroll_line) : 0u;
    uint32_t dx = draw_col * fw;
    if (!fd.cells) {   // from the line's scroll to the caret, in the face
        uint32_t sp = sl_ui_text_pos_from_line_col(text, caret_line, ui->text_area_scroll_col);
        dx = sl_fld_w(ui, &fd, text, sp, ui->text_caret_pos);
    }
    *out_x = (int32_t)(x + 6u + sl_ui_ta_gutter(ui, id, text, NULL) + dx);
    *out_y = (int32_t)(y + 6u + (draw_line * fh) + (fh / 2u));
}

static void sl_ui_clipboard_notify_copy_feedback(const sl_ui_ctx_t *ui,
                                                 const char *text,
                                                 uint32_t sel_start, uint32_t sel_end,
                                                 int32_t start_x, int32_t start_y) {
    if (!ui || !ui->ctx || !text || sel_end <= sel_start) return;
    sl_clipboard_notify_copy(ui->ctx, text + sel_start, sel_end - sel_start,
                             start_x, start_y,
                             (int32_t)ui->ctx->cursor_x, (int32_t)ui->ctx->cursor_y);
}

static uint32_t sl_ui_text_input_hit_pos(sl_ui_ctx_t *ui, uint32_t id,
                                         uint32_t x, uint32_t w,
                                         const char *text, uint32_t len) {
    if (!ui || !text) return 0u;
    sl_fld_t d = sl_ui_fld(ui, id);
    uint32_t avail = (w > 12u) ? (w - 12u) : 0u;
    uint32_t start = sl_ui_text_input_start(ui, text, len);
    if (ui->cursor_x <= x + 6u || avail == 0u) return start;
    uint32_t rel = ui->cursor_x - (x + 6u);
    if (rel > avail) rel = avail;
    return sl_fld_hit(ui, &d, text, start, len, rel);
}

void sl_ui_set_font_px(sl_ui_ctx_t *ui, uint32_t font_px) {
    if (!ui) return;
    ui->font_px = font_px;
}

uint32_t sl_ui_get_font_px(const sl_ui_ctx_t *ui) {
    if (!ui) return 0u;
    return ui->font_px;
}

static sl_ui_color_token_t sl_ui_state_text_token(sl_ui_control_state_t state) {
    return (state == SL_UI_STATE_DISABLED) ? SL_UI_COLOR_TEXT_DISABLED : SL_UI_COLOR_TEXT_PRIMARY;
}

static int sl_ui_point_in_rect(uint32_t px, uint32_t py,
                               uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (w == 0u || h == 0u) return 0;
    // x and y may be negative (a row half above the window)
    int64_t dx = (int64_t)(int32_t)px - (int32_t)x, dy = (int64_t)(int32_t)py - (int32_t)y;
    return dx >= 0 && dy >= 0 && dx < (int64_t)w && dy < (int64_t)h;
}

void sl_ui_begin(sl_ui_ctx_t *ui, sl_ctx_t *ctx, const sl_window_t *win,
                 uint32_t cursor_x, uint32_t cursor_y,
                 uint8_t mouse_down, uint8_t mouse_pressed, uint8_t mouse_released,
                 int32_t wheel_x, int32_t wheel_y,
                 uint32_t clipboard_cmds, uint8_t caps_lock_on) {
    if (!ui) return;
    ui->ctx = ctx;
    ui->win = win;
    ui->label_face = NULL;
    ui->cursor_x = cursor_x;
    ui->cursor_y = cursor_y;
    ui->mouse_down = mouse_down;
    ui->mouse_pressed = mouse_pressed;
    ui->mouse_released = mouse_released;
    ui->wheel_x = wheel_x;
    ui->wheel_y = wheel_y;
    ui->clipboard_cmds = clipboard_cmds;
    ui->caps_lock_on = caps_lock_on;
    ui->wheel_consumed = 0u;
    ui->select_overlay_pending = 0u;
    ui->select_overlay_options_pipe = NULL;
    if (!g_runtime_theme_initialized) {
        sl_ui_theme_set_default(&g_runtime_theme);
        g_runtime_theme_initialized = 1u;
    }
    if (!ui->theme_initialized || ui->theme_version != g_runtime_theme_version) {
        ui->theme = g_runtime_theme;
        ui->theme_initialized = 1u;
        ui->theme_version = g_runtime_theme_version;
    }
}

void sl_ui_label(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, const char *text,
                 sl_ui_color_token_t token) {
    if (!ui || !ui->ctx || !text) return;
    if (ui->label_face) {
        const sl_ui_color_t *c = sl_ui_theme_color(ui, token);
        sl_ui_label_rgb(ui, x, y, text, c->r, c->g, c->b);
        return;
    }
    sl_ui_text_tok(ui, x, y, text, token);
}

void sl_ui_label_rgb(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, const char *text,
                     uint8_t r, uint8_t g, uint8_t b) {
    if (!ui || !ui->ctx || !text) return;
    const slsk_font_t *f = ui->label_face ? ui->label_face : sl_ui_face(ui);
    if (f) {
        (void)sl_draw_text_face(ui->ctx, f, (int32_t)x, (int32_t)(y + sl_ui_cap(f)), text, r, g, b);
        return;
    }
    sl_draw_text_px(ui->ctx, x, y, text, r, g, b, ui->font_px);
}

uint8_t sl_ui_button(sl_ui_ctx_t *ui, uint32_t id,
                     uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                     const char *text) {
    return sl_ui_button_state(ui, id, x, y, w, h, text, 1u);
}

uint8_t sl_ui_button_state(sl_ui_ctx_t *ui, uint32_t id,
                           uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                           const char *text, uint8_t enabled) {
    if (!ui || !ui->ctx || !text || w < 8u || h < 8u) return 0u;

    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    if (enabled && hovered && ui->mouse_pressed) {
        ui->active_id = id;
    }

    int active = (ui->active_id == id);
    sl_ui_control_state_t state = SL_UI_STATE_NORMAL;
    if (!enabled) state = SL_UI_STATE_DISABLED;
    else if (active && ui->mouse_down) state = SL_UI_STATE_ACTIVE;
    else if (hovered) state = SL_UI_STATE_HOVER;

    // Raised, higher under the mouse, sunk while pressed, flat if disabled;
    // the label centred.
    sl_ui_surf_kind_t kind = SL_UI_SURF_RAISED;
    if (state == SL_UI_STATE_DISABLED) kind = SL_UI_SURF_FLAT;
    else if (state == SL_UI_STATE_ACTIVE) kind = SL_UI_SURF_INSET;
    else if (state == SL_UI_STATE_HOVER) kind = SL_UI_SURF_RAISED_HI;
    sl_ui_surface_as(ui, kind == SL_UI_SURF_INSET ? "pressed" : NULL, kind, x, y, w, h, sl_ui_pill_r(h, 14u));
    {
        uint32_t tw = sl_ui_text_width(ui, text);
        uint32_t tx = (tw + 12u < w) ? x + (w - tw) / 2u : x + 6u;
        sl_ui_text_tok(ui, tx, sl_ui_text_center_y(ui, y, h), text, sl_ui_state_text_token(state));
    }
    if (!enabled && active) ui->active_id = 0u;

    if (enabled && ui->mouse_released && active) {
        ui->active_id = 0u;
        return hovered ? 1u : 0u;
    }

    return 0u;
}

uint8_t sl_ui_button_primary_state(sl_ui_ctx_t *ui, uint32_t id,
                                   uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                   const char *text, uint8_t enabled) {
    if (!ui || !ui->ctx || !text || w < 8u || h < 8u) return 0u;

    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    if (enabled && hovered && ui->mouse_pressed) ui->active_id = id;
    int active = (ui->active_id == id);
    int pressed = enabled && active && ui->mouse_down;

    // Night at rest, lit under the mouse, without its shadow while pressed;
    // flat and grey if disabled.
    sl_ui_surf_kind_t kind = !enabled ? SL_UI_SURF_FLAT
                             : pressed ? SL_UI_SURF_NIGHT_FLAT
                             : hovered ? SL_UI_SURF_NIGHT_GLOW : SL_UI_SURF_NIGHT;
    sl_ui_surface(ui, kind, x, y, w, h, sl_ui_pill_r(h, 24u));
    {
        uint32_t tw = sl_ui_text_width(ui, text);
        uint32_t tx = (tw + 12u < w) ? x + (w - tw) / 2u : x + 6u;
        if (enabled) sl_ui_text_night(ui, tx, sl_ui_text_center_y(ui, y, h), text);
        else sl_ui_text_tok(ui, tx, sl_ui_text_center_y(ui, y, h), text, SL_UI_COLOR_TEXT_DISABLED);
    }
    if (!enabled && active) ui->active_id = 0u;
    if (enabled && ui->mouse_released && active) {
        ui->active_id = 0u;
        return hovered ? 1u : 0u;
    }
    return 0u;
}

// The lit key of a group (the = of the Calculator): neon, its label night;
// whiter with a wider glow under the mouse, without its glow while pressed.
uint8_t sl_ui_button_neon_state(sl_ui_ctx_t *ui, uint32_t id,
                                uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                const char *text, uint8_t enabled) {
    if (!ui || !ui->ctx || !text || w < 8u || h < 8u) return 0u;
    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    if (enabled && hovered && ui->mouse_pressed) ui->active_id = id;
    int active = (ui->active_id == id);
    int pressed = enabled && active && ui->mouse_down;
    uint32_t r = sl_ui_pill_r(h, 22u);
    if (!enabled) sl_ui_surface(ui, SL_UI_SURF_FLAT, x, y, w, h, r);
    else if (pressed) sl_ui_surface(ui, SL_UI_SURF_NEON_FLAT, x, y, w, h, r);
    else sl_ui_surface(ui, hovered ? SL_UI_SURF_NEON_HI : SL_UI_SURF_NEON_DOT, x, y, w, h, r);
    if (text[0]) {
        uint32_t tw = sl_ui_text_width(ui, text);
        uint32_t tx = (tw + 12u < w) ? x + (w - tw) / 2u : x + 6u;
        sl_ui_text_tok(ui, tx, sl_ui_text_center_y(ui, y, h), text,
                       enabled ? SL_UI_COLOR_ACCENT : SL_UI_COLOR_TEXT_DISABLED);
    }
    if (!enabled && active) ui->active_id = 0u;
    if (enabled && ui->mouse_released && active) {
        ui->active_id = 0u;
        return hovered ? 1u : 0u;
    }
    return 0u;
}

// A link (SLUI SDK 1.0.38, slui_link): the text in the accent, in the face
// of the labels before it, centred in the height of its box; under the
// mouse the accent's hover tone and a line under it (design/developer-
// portal, "PeStore: lo sviluppatore"), pressed the active tone. Only the
// text is the target, not the rest of its box. Clicked as a button is.
uint8_t sl_ui_link_state(sl_ui_ctx_t *ui, uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                         const char *all, uint8_t enabled) {
    if (!ui || !ui->ctx || !all || !all[0] || h < 8u) return 0u;
    // "link|rest": the rest of the line after it, in the secondary text (the
    // app cannot measure the link's width; Starlight places what follows)
    char text[160];
    const char *bar = strchr(all, '|');
    size_t n = bar ? (size_t)(bar - all) : strlen(all);
    if (n >= sizeof(text)) n = sizeof(text) - 1u;
    memcpy(text, all, n);
    text[n] = '\0';
    const char *rest = bar ? bar + 1 : "";
    // the labels' face (slui_face), as the words around it
    const slsk_font_t *f = ui->label_face ? ui->label_face : sl_ui_face(ui);
    uint32_t tw = f ? sl_text_width(f, text) : sl_ui_text_width(ui, text);
    if (w && tw > w) tw = w;
    uint32_t cap = f ? sl_ui_cap(f) : sl_ui_font_h(ui);
    uint32_t ty = y + (h > cap ? (h - cap) / 2u : 0u);
    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, ty > 4u ? ty - 4u : 0u, tw, cap + 8u);
    if (enabled && hovered && ui->mouse_pressed) ui->active_id = id;
    int active = (ui->active_id == id);
    int pressed = enabled && active && ui->mouse_down;
    // The link's blue, as peoverse.com's (design/developer-portal): by day
    // #0B6F99, #06506F under the mouse and pressed; by night the neon,
    // #9BE4FF under the mouse. (The theme's accent is the buttons' night.)
    sl_ui_color_t c = ui->theme.night ? (hovered || pressed ? sl_ui_rgba(0x9Bu, 0xE4u, 0xFFu, 255u) : *sl_ui_theme_color(ui, SL_UI_COLOR_NEON))
                                      : (hovered || pressed ? sl_ui_rgba(0x06u, 0x50u, 0x6Fu, 255u) : sl_ui_rgba(0x0Bu, 0x6Fu, 0x99u, 255u));
    if (!enabled) c = *sl_ui_theme_color(ui, SL_UI_COLOR_TEXT_DISABLED);
    if (f) (void)sl_draw_text_face(ui->ctx, f, (int32_t)x, (int32_t)(ty + cap), text, c.r, c.g, c.b);
    else sl_draw_text_px(ui->ctx, x, ty, text, c.r, c.g, c.b, ui->font_px);
    if (enabled && hovered) sl_ui_rect_rgb(ui, x, ty + cap + 3u, tw, 1u, c.r, c.g, c.b);   // under the baseline
    if (rest[0]) {
        const sl_ui_color_t *rc = sl_ui_theme_color(ui, SL_UI_COLOR_TEXT_SECONDARY);
        if (f) (void)sl_draw_text_face(ui->ctx, f, (int32_t)(x + tw), (int32_t)(ty + cap), rest, rc->r, rc->g, rc->b);
        else sl_draw_text_px(ui->ctx, x + tw, ty, rest, rc->r, rc->g, rc->b, ui->font_px);
    }
    if (!enabled && active) ui->active_id = 0u;
    if (enabled && ui->mouse_released && active) {
        ui->active_id = 0u;
        return hovered ? 1u : 0u;
    }
    return 0u;
}

// Text in a colour of its own, its capitals' top at y.
static void sl_ui_text_rgb(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, const char *text, uint8_t r, uint8_t g, uint8_t b) {
    const slsk_font_t *f = sl_ui_face(ui);
    if (f) {
        (void)sl_draw_text_face(ui->ctx, f, (int32_t)x, (int32_t)(y + sl_ui_cap(f)), text, r, g, b);
        return;
    }
    sl_draw_text_px(ui->ctx, x, y, text, r, g, b, ui->font_px);
}

uint8_t sl_ui_tab_state(sl_ui_ctx_t *ui, uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                        const char *text, uint8_t current, uint8_t enabled) {
    if (!ui || !ui->ctx || !text || w < 48u || h < 16u) return 0u;
    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    int over_x = hovered && ui->cursor_x >= x + w - (h - 2u);   // the x's part, at the right
    if (enabled && hovered && ui->mouse_pressed) ui->active_id = id;
    int active = (ui->active_id == id);
    // The open one night (lit under the mouse), the others raised (tavola
    // "Schede e plancia sotto il mouse": ombra 4/10 sotto il mouse).
    sl_ui_surf_kind_t kind = !enabled ? SL_UI_SURF_FLAT
                             : current ? (hovered ? SL_UI_SURF_NIGHT_GLOW : SL_UI_SURF_NIGHT)
                             : hovered ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED;
    sl_ui_surface(ui, kind, x, y, w, h, sl_ui_pill_r(h, 14u));
    uint32_t tx = x + 14u;
    if (current) {   // the neon dot, 6 px
        sl_ui_surface(ui, SL_UI_SURF_NEON_DOT, x + 14u, y + (h - 6u) / 2u, 6u, 6u, 3u);
        tx = x + 28u;
    }
    static const char cross[] = "\xc3\x97";
    uint32_t xw = sl_ui_text_width(ui, cross);
    uint32_t xx = x + w - 12u - xw, ty = sl_ui_text_center_y(ui, y, h);
    // The title, cut to the room before the x (whole characters, then "...").
    char buf[160];
    size_t n = 0u;
    for (; text[n] && n + 1u < sizeof(buf); n++) buf[n] = text[n];
    buf[n] = '\0';
    uint32_t room = xx > tx + 8u ? xx - 8u - tx : 0u;
    if (sl_ui_text_width(ui, buf) > room) {
        static const char dots[] = "\xe2\x80\xa6";
        while (n > 0u) {
            do { n--; } while (n > 0u && ((uint8_t)buf[n] & 0xC0u) == 0x80u);
            if (n + sizeof(dots) > sizeof(buf)) continue;
            for (size_t k = 0u; k < sizeof(dots); k++) buf[n + k] = dots[k];
            if (sl_ui_text_width(ui, buf) <= room) break;
        }
        if (n == 0u) buf[0] = '\0';
    }
    if (current) {   // light on the night, both by day and at night
        sl_ui_text_rgb(ui, tx, ty, buf, 0xEAu, 0xF4u, 0xFFu);
        sl_ui_text_rgb(ui, xx, ty, cross, 0x9Fu, 0xB4u, 0xD8u);
    } else {
        sl_ui_text_tok(ui, tx, ty, buf, enabled ? SL_UI_COLOR_TEXT_PRIMARY : SL_UI_COLOR_TEXT_DISABLED);
        sl_ui_text_tok(ui, xx, ty, cross, !enabled ? SL_UI_COLOR_TEXT_DISABLED
                                         : hovered ? SL_UI_COLOR_TEXT_PRIMARY : SL_UI_COLOR_TEXT_SECONDARY);
    }
    if (!enabled && active) ui->active_id = 0u;
    if (enabled && ui->mouse_released && active) {
        ui->active_id = 0u;
        return hovered ? (over_x ? 2u : 1u) : 0u;
    }
    return 0u;
}

// ------------------------------------------- a menu's panel (SLUI SDK 1.0.31)
//
// Pegasus's plancia (design/pegasus-barra/, "La plancia di giorno", "di
// notte", "Schede e plancia sotto il mouse"): by day pearl, raised like a
// window, its rows and tiles raised buttons; at night night and neon, its
// rows #1C2440, under the mouse #26305A with a neon hairline. The colours
// are the design's.

static sl_surf_shadow_t sl_ui_rgb_shadow(int8_t d, uint8_t blur, uint8_t inset, uint32_t rgb, uint8_t a) {
    sl_surf_shadow_t sh = { d, d, blur, inset, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, a };
    return sh;
}

static sl_surf_style_t sl_ui_rgb_style(uint32_t rgb) {
    sl_surf_style_t st;
    memset(&st, 0, sizeof(st));
    st.fill_r = (uint8_t)(rgb >> 16);
    st.fill_g = (uint8_t)(rgb >> 8);
    st.fill_b = (uint8_t)rgb;
    return st;
}

static void sl_ui_style_add(sl_surf_style_t *st, sl_surf_shadow_t sh) {
    if (st->shadow_count < SL_SURF_MAX_SHADOWS) st->shadows[st->shadow_count++] = sh;
}

#define SL_UI_NEON_RGB 0x59D0FFu

// A named font of the skin ("ui-15", "mono-12"); NULL without it.
static const slsk_font_t *sl_ui_named_face(const sl_ui_ctx_t *ui, const char *name) {
    if (!ui || !ui->ctx || !ui->ctx->skin_loaded) return NULL;
    const slsk_entry_t *e = sl_skin_find(&ui->ctx->skin, name);
    return e ? sl_skin_font(&ui->ctx->skin, e) : NULL;
}

// Text of face f in the middle of y .. y + h (its capitals centred, as the
// controls' labels): from x (align 0), centred on x (1), ending at x (2).
static void sl_ui_face_text(sl_ui_ctx_t *ui, const slsk_font_t *f, uint32_t x, uint32_t y, uint32_t h, uint32_t align,
                            const char *text, uint32_t rgb) {
    uint8_t r = (uint8_t)(rgb >> 16), g = (uint8_t)(rgb >> 8), b = (uint8_t)rgb;
    if (!text || !text[0]) return;
    if (!f) {
        uint32_t tw = sl_text_measure_width_px(text, ui->font_px);
        uint32_t tx = align == 1u ? x - tw / 2u : align == 2u ? x - tw : x;
        uint32_t fh = sl_text_cell_h_px(ui->font_px);
        sl_draw_text_px(ui->ctx, tx, y + (h > fh ? (h - fh) / 2u : 0u), text, r, g, b, ui->font_px);
        return;
    }
    uint32_t tw = sl_text_width(f, text), cap = sl_ui_cap(f);
    uint32_t tx = align == 1u ? x - tw / 2u : align == 2u ? x - tw : x;
    uint32_t ty = y + (h > cap ? (h - cap) / 2u : 0u);
    (void)sl_draw_text_face(ui->ctx, f, (int32_t)tx, (int32_t)(ty + cap), text, r, g, b);
}

uint8_t sl_ui_menu_item_state(sl_ui_ctx_t *ui, uint32_t id, uint32_t kind, uint32_t x, uint32_t y, uint32_t w,
                              uint32_t h, const char *text, const char *hint, uint32_t flags, uint8_t enabled) {
    if (!ui || !ui->ctx || w < 8u || h < 8u || kind > SL_UI_MENU_OPEN) return 0u;
    if (!text) text = "";
    if (!hint) hint = "";
    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    if (enabled && hovered && ui->mouse_pressed) ui->active_id = id;
    int active = (ui->active_id == id);
    int pressed = enabled && active && ui->mouse_down && hovered;
    // Under the mouse, or chosen with the keyboard (the app's arrows): the same.
    int lit = enabled && (hovered || (flags & SL_UI_MENU_CHOSEN));
    uint8_t night = sl_ui_runtime_night();
    uint32_t r = kind == SL_UI_MENU_TILE ? 16u : kind == SL_UI_MENU_DANGER ? 12u : kind == SL_UI_MENU_ROW ? 14u : h / 2u;
    if (kind == SL_UI_MENU_OPEN) {
        // The bar's button while its panel is open: night (by day with its
        // shadow), at night the neon ring with its glow.
        if (!night) {
            sl_ui_surface(ui, SL_UI_SURF_NIGHT, x, y, w, h, r);
        } else {
            sl_surf_style_t st = sl_ui_rgb_style(0x0B1020u);
            sl_ui_style_add(&st, sl_ui_rgb_shadow(0, 0, SL_SURF_OUTLINE, SL_UI_NEON_RGB, 255u));
            sl_ui_style_add(&st, sl_ui_rgb_shadow(0, 0, SL_SURF_OUTLINE_IN, SL_UI_NEON_RGB, 128u));
            sl_ui_style_add(&st, sl_ui_rgb_shadow(0, 10, 0, SL_UI_NEON_RGB, 128u));
            sl_skin_style("menu-open", &st);
            sl_ui_surface_style(ui, &st, x, y, w, h, r);
        }
    } else if (kind == SL_UI_MENU_SWITCH) {
        // The label, and the switch at the right, 40 x 24: on, by day night
        // with a neon knob, at night neon with a dark knob; off, inset with a
        // grey knob. The whole row is the switch's.
        uint32_t sw = 40u, sh = 24u, sx = x + w - sw, sy = y + (h - sh) / 2u, on = (flags & SL_UI_MENU_ON) != 0u;
        sl_surf_style_t track, knob;
        if (on && !night) {
            track = sl_ui_rgb_style(0x111626u);
            sl_ui_style_add(&track, sl_ui_rgb_shadow(3, 7, 0, 0xBCC1CBu, 255u));
            knob = sl_ui_rgb_style(SL_UI_NEON_RGB);
            sl_skin_style("menu-switch-on", &track);
            sl_skin_style("menu-knob-on", &knob);
        } else if (on) {
            track = sl_ui_rgb_style(SL_UI_NEON_RGB);
            sl_ui_style_add(&track, sl_ui_rgb_shadow(0, 8, 0, SL_UI_NEON_RGB, 153u));
            knob = sl_ui_rgb_style(0x0A0E1Au);
            sl_skin_style("menu-switch-on", &track);
            sl_skin_style("menu-knob-on", &knob);
        } else if (!night) {
            track = sl_ui_rgb_style(0xE3E6ECu);
            sl_ui_style_add(&track, sl_ui_rgb_shadow(2, 5, 1, 0xC2C6D0u, 255u));
            sl_ui_style_add(&track, sl_ui_rgb_shadow(-2, 5, 1, 0xFFFFFFu, 255u));
            knob = sl_ui_rgb_style(0xB9BEC9u);
            sl_skin_style("menu-switch-off", &track);
            sl_skin_style("menu-knob-off", &knob);
        } else {
            track = sl_ui_rgb_style(0x111626u);
            sl_ui_style_add(&track, sl_ui_rgb_shadow(2, 5, 1, 0x070A14u, 255u));
            knob = sl_ui_rgb_style(0x5A6584u);
            sl_skin_style("menu-switch-off", &track);
            sl_skin_style("menu-knob-off", &knob);
        }
        if (lit && (flags & SL_UI_MENU_CHOSEN)) {   // chosen with the keyboard: a neon ring around it
            sl_surf_style_t ring = sl_ui_rgb_style(SL_UI_NEON_RGB);
            sl_ui_style_add(&ring, sl_ui_rgb_shadow(0, 0, SL_SURF_CLEAR, 0u, 255u));
            sl_ui_style_add(&ring, sl_ui_rgb_shadow(0, 0, SL_SURF_OUTLINE, SL_UI_NEON_RGB, 255u));
            sl_ui_style_add(&ring, sl_ui_rgb_shadow(0, 0, SL_SURF_OUTLINE_IN, SL_UI_NEON_RGB, 128u));
            sl_skin_style("menu-switch-ring", &ring);
            sl_ui_surface_style(ui, &ring, sx - 3u, sy - 3u, sw + 6u, sh + 6u, (sh + 6u) / 2u);
        }
        sl_ui_surface_style(ui, &track, sx, sy, sw, sh, sh / 2u);
        sl_ui_surface_style(ui, &knob, on ? sx + 19u : sx + 3u, sy + 3u, 18u, 18u, 9u);
        sl_ui_face_text(ui, sl_ui_named_face(ui, "ui-15"), x, y, h, 0u, text, night ? 0xEAF4FFu : 0x1A1D26u);
    } else if (!night) {
        // By day: raised as the buttons, higher under the mouse, pressed in.
        sl_ui_surface_as(ui, enabled && pressed ? "pressed" : NULL,
                         !enabled ? SL_UI_SURF_FLAT : pressed ? SL_UI_SURF_INSET : lit ? SL_UI_SURF_RAISED_HI
                                                                                       : SL_UI_SURF_RAISED,
                         x, y, w, h, r);
    } else {
        // At night: #1C2440 (the danger row the panel's #111626, the round
        // ones with a shadow), under the mouse #26305A with a neon hairline.
        sl_surf_style_t st = sl_ui_rgb_style(lit && !pressed ? 0x26305Au
                                             : kind == SL_UI_MENU_DANGER ? 0x111626u : 0x1C2440u);
        if (lit && !pressed) sl_ui_style_add(&st, sl_ui_rgb_shadow(0, 0, SL_SURF_OUTLINE, SL_UI_NEON_RGB, 89u));
        if (kind == SL_UI_MENU_ROUND) sl_ui_style_add(&st, sl_ui_rgb_shadow(3, 7, 0, 0x070A14u, 255u));
        int hi = lit && !pressed;
        sl_skin_style(kind == SL_UI_MENU_ROUND ? (hi ? "menu-round-hi" : "menu-round")
                      : kind == SL_UI_MENU_DANGER ? (hi ? "menu-danger-hi" : "menu-danger")
                                                  : (hi ? "menu-row-hi" : "menu-row"),
                      &st);
        sl_ui_surface_style(ui, &st, x, y, w, h, r);
    }
    uint32_t ink = !enabled ? (night ? 0x5A6584u : 0x9AA0ACu) : night ? 0xEAF4FFu : 0x1A1D26u;
    if (kind == SL_UI_MENU_ROW) {
        // The text on the left, the shortcut on the right in mono: secondary,
        // under the mouse the text's colour by day and neon at night.
        sl_ui_face_text(ui, sl_ui_named_face(ui, "ui-15"), x + 14u, y, h, 0u, text, ink);
        uint32_t hint_ink = lit ? (night ? SL_UI_NEON_RGB : 0x1A1D26u) : (night ? 0x9FB4D8u : 0x5A606Eu);
        sl_ui_face_text(ui, sl_ui_named_face(ui, "mono-12"), x + w - 14u, y, h, 2u, hint, hint_ink);
    } else if (kind == SL_UI_MENU_TILE) {
        // Under its icon (the app's, 22 px, 8 above the line), all centred in h.
        const slsk_font_t *f = sl_ui_named_face(ui, "ui-12");
        uint32_t line = f ? (uint32_t)(f->ascent + f->descent) : 15u;
        uint32_t top = y + (h > 30u + line ? (h - 30u - line) / 2u : 0u) + 30u;
        sl_ui_face_text(ui, f, x + w / 2u, top, line, 1u, text, ink);
    } else if (kind == SL_UI_MENU_DANGER) {
        sl_ui_face_text(ui, sl_ui_named_face(ui, "ui-14"), x + w / 2u, y, h, 1u, text,
                        !enabled ? ink : night ? 0xFFB38Au : 0xB3531Fu);
    }
    if (!enabled && active) ui->active_id = 0u;
    if (enabled && ui->mouse_released && active) {
        ui->active_id = 0u;
        return hovered ? 1u : 0u;
    }
    return 0u;
}

uint8_t sl_ui_swatch_state(sl_ui_ctx_t *ui, uint32_t id, uint32_t x, uint32_t y, uint32_t size,
                           uint8_t r, uint8_t g, uint8_t b, uint8_t chosen, uint8_t enabled) {
    if (!ui || !ui->ctx || size < 12u) return 0u;
    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, size, size);
    if (enabled && hovered && ui->mouse_pressed) ui->active_id = id;
    int active = (ui->active_id == id);
    sl_ui_surf_kind_t kind = !enabled ? SL_UI_SURF_FLAT
                             : (active && ui->mouse_down) ? SL_UI_SURF_INSET
                             : hovered ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED;
    sl_ui_surface_as(ui, kind == SL_UI_SURF_INSET ? "pressed" : NULL, kind, x, y, size, size, size / 2u);
    // The dot (tavola Finestre: 22 on 44, chosen 26 with a glow of its colour).
    uint32_t d = chosen ? (size * 13u) / 22u : size / 2u;
    if (ui->ctx->skin_loaded) {
        sl_surf_style_t st;
        memset(&st, 0, sizeof(st));
        st.fill_r = r;
        st.fill_g = g;
        st.fill_b = b;
        if (chosen) {
            st.shadow_count = 1;
            st.shadows[0] = (sl_surf_shadow_t){ 0, 0, 10, 0, r, g, b, 255u };
        }
        const sl_surf_t *sf = sl_surf_get(&st, d, d, d / 2u);
        if (sf) {
            slsk_entry_t e;
            memset(&e, 0, sizeof(e));
            e.kind = SLSK_KIND_PREMUL;
            e.width = (uint16_t)sf->w;
            e.height = (uint16_t)sf->h;
            sl_target_t t = sl_target_from_ctx(ui->ctx);
            int32_t dx = (int32_t)(x + (size - d) / 2u), dy = (int32_t)(y + (size - d) / 2u);
            sl_blit_sprite(&t, &e, sf->px, dx - (int32_t)sf->pad_l, dy - (int32_t)sf->pad_t, sf->w, sf->h);
        }
    } else {
        sl_fill_rect(ui->ctx, x + (size - d) / 2u, y + (size - d) / 2u, d, d, r, g, b);
    }
    if (!enabled && active) ui->active_id = 0u;
    if (enabled && ui->mouse_released && active) {
        ui->active_id = 0u;
        return hovered ? 1u : 0u;
    }
    return 0u;
}

// Option i of "A|B|C" into out.
static void sl_ui_pipe_option(const char *pipe, uint32_t index, char *out, size_t cap) {
    size_t n = 0u;
    uint32_t at = 0u;
    if (cap == 0u) return;
    for (const char *p = pipe ? pipe : ""; *p; p++) {
        if (*p == '|') {
            if (at++ == index) break;
            continue;
        }
        if (at == index && n + 1u < cap) out[n++] = *p;
    }
    out[n] = '\0';
}

uint8_t sl_ui_segment_state(sl_ui_ctx_t *ui, uint32_t id,
                            uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                            uint32_t option_count, uint32_t *selected,
                            const char *options_pipe, uint8_t enabled) {
    if (!ui || !ui->ctx || !selected || option_count == 0u || w < option_count * 16u || h < 16u) return 0u;
    if (*selected >= option_count) *selected = 0u;

    // The pill (tavola Componenti: padding 6, radius 26 on 52) and the cells.
    uint32_t pad = h >= 40u ? 6u : 3u;
    uint32_t cell_w = (w - 2u * pad) / option_count;
    uint32_t cell_h = h - 2u * pad;
    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    uint32_t over = (uint32_t)-1;
    if (hovered && ui->cursor_x >= x + pad && cell_w > 0u) {
        over = (ui->cursor_x - x - pad) / cell_w;
        if (over >= option_count) over = option_count - 1u;
    }
    if (enabled && hovered && ui->mouse_pressed) ui->active_id = id;
    int active = (ui->active_id == id);

    // The choice is made on release: take it before drawing, so this very
    // frame already shows the new cell (not only after the mouse moves).
    uint8_t changed = 0u;
    if (enabled && ui->mouse_released && active) {
        if (over < option_count && over != *selected) {
            *selected = over;
            changed = 1u;
        }
    }

    sl_ui_surface(ui, enabled ? SL_UI_SURF_RAISED : SL_UI_SURF_FLAT, x, y, w, h, sl_ui_pill_r(h, 26u));
    for (uint32_t i = 0u; i < option_count; i++) {
        uint32_t cx = x + pad + i * cell_w;
        char label[64];
        sl_ui_pipe_option(options_pipe, i, label, sizeof(label));
        sl_ui_color_token_t tok = SL_UI_COLOR_TEXT_SECONDARY;
        uint8_t night = 0u;
        if (!enabled) {
            tok = SL_UI_COLOR_TEXT_DISABLED;
        } else if (i == *selected) {
            sl_ui_surface(ui, SL_UI_SURF_NIGHT_FLAT, cx, y + pad, cell_w, cell_h, sl_ui_pill_r(cell_h, 20u));
            night = 1u;
        } else if (i == over) {
            tok = SL_UI_COLOR_TEXT_PRIMARY;
        }
        uint32_t tw = sl_ui_text_width(ui, label);
        uint32_t tx = (tw + 8u < cell_w) ? cx + (cell_w - tw) / 2u : cx + 4u;
        if (night) sl_ui_text_night(ui, tx, sl_ui_text_center_y(ui, y + pad, cell_h), label);
        else sl_ui_text_tok(ui, tx, sl_ui_text_center_y(ui, y + pad, cell_h), label, tok);
    }
    if (!enabled && active) ui->active_id = 0u;
    if (enabled && ui->mouse_released && active) ui->active_id = 0u;
    return changed;
}

uint8_t sl_ui_slider_u32(sl_ui_ctx_t *ui, uint32_t id,
                         uint32_t x, uint32_t y, uint32_t w,
                         uint32_t min_v, uint32_t max_v, uint32_t *value) {
    return sl_ui_slider_u32_state(ui, id, x, y, w, min_v, max_v, value, 1u);
}

uint8_t sl_ui_slider_u32_state(sl_ui_ctx_t *ui, uint32_t id,
                               uint32_t x, uint32_t y, uint32_t w,
                               uint32_t min_v, uint32_t max_v, uint32_t *value,
                               uint8_t enabled) {
    if (!ui || !ui->ctx || !value || w < 24u || min_v > max_v) return 0u;

    uint32_t h = 16u;
    uint32_t knob_w = 10u;   // the round knob is 16 px, centred on these 10
    uint32_t track_x = x + 2u;
    uint32_t track_w = w - 4u;

    if (enabled && sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h) && ui->mouse_pressed) {
        ui->active_id = id;
    }

    uint8_t changed = 0u;
    if (enabled && ui->active_id == id && ui->mouse_down) {
        uint32_t cx = ui->cursor_x;
        if (cx < track_x) cx = track_x;
        if (cx > track_x + track_w) cx = track_x + track_w;

        uint32_t range = max_v - min_v;
        uint32_t nv = min_v;
        if (range > 0u && track_w > 0u) {
            nv = min_v + (uint32_t)(((uint64_t)(cx - track_x) * (uint64_t)range) / (uint64_t)track_w);
        }
        if (nv != *value) {
            *value = nv;
            changed = 1u;
        }
    }

    if (ui->mouse_released && ui->active_id == id) {
        ui->active_id = 0u;
    }

    sl_ui_control_state_t state = enabled ? SL_UI_STATE_NORMAL : SL_UI_STATE_DISABLED;
    if (enabled && ui->active_id == id && ui->mouse_down) state = SL_UI_STATE_ACTIVE;
    // An inset track, filled with night up to the knob.
    sl_ui_surface(ui, SL_UI_SURF_INSET, x, y + 4u, w, 8u, 4u);

    uint32_t knob_x = track_x;
    if (max_v > min_v) {
        uint32_t range = max_v - min_v;
        uint32_t rel = *value;
        if (rel < min_v) rel = min_v;
        if (rel > max_v) rel = max_v;
        rel -= min_v;
        knob_x = track_x + (uint32_t)(((uint64_t)rel * (uint64_t)track_w) / (uint64_t)range);
    }
    if (knob_x + knob_w > x + w) knob_x = (x + w > knob_w) ? (x + w - knob_w) : x;

    if (knob_x > x + 4u && state != SL_UI_STATE_DISABLED) {
        sl_ui_surface(ui, SL_UI_SURF_NIGHT, x + 1u, y + 5u, knob_x + knob_w / 2u - x - 1u, 6u, 3u);
    }
    sl_ui_surface(ui, state == SL_UI_STATE_DISABLED ? SL_UI_SURF_FLAT
                      : (state == SL_UI_STATE_ACTIVE ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED),
                  knob_x - 3u, y, knob_w + 6u, 16u, 8u);
    return changed;
}

static uint16_t sl_ui_norm_keycode(uint16_t code) {
    if ((code & 0xFF00u) == 0xE000u) {
        return (uint16_t)(code & 0x00FFu);
    }
    return code;
}

static uint32_t sl_ui_strlen(const char *s) {
    uint32_t n = 0u;
    if (!s) return 0u;
    while (s[n]) n++;
    return n;
}

static uint8_t sl_ui_utf8_is_cont(char c) {
    return (((uint8_t)c & 0xC0u) == 0x80u) ? 1u : 0u;
}

static uint32_t sl_ui_utf8_prev_pos(const char *text, uint32_t pos) {
    if (!text || pos == 0u) return 0u;
    pos--;
    while (pos > 0u && sl_ui_utf8_is_cont(text[pos])) pos--;
    return pos;
}

static uint32_t sl_ui_utf8_next_pos(const char *text, uint32_t pos, uint32_t len) {
    if (!text || pos >= len) return len;
    pos++;
    while (pos < len && sl_ui_utf8_is_cont(text[pos])) pos++;
    return pos;
}

static uint32_t sl_ui_utf8_count_between(const char *text, uint32_t start, uint32_t end) {
    uint32_t count = 0u;
    if (!text) return 0u;
    while (start < end && text[start]) {
        start = sl_ui_utf8_next_pos(text, start, end);
        count++;
    }
    return count;
}

static uint32_t sl_ui_utf8_advance_cols(const char *text, uint32_t pos, uint32_t len, uint32_t cols) {
    while (cols > 0u && pos < len && text[pos]) {
        pos = sl_ui_utf8_next_pos(text, pos, len);
        cols--;
    }
    return pos;
}

uint8_t sl_ui_toggle(sl_ui_ctx_t *ui, uint32_t id,
                     uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                     uint8_t *value, const char *text) {
    return sl_ui_toggle_state(ui, id, x, y, w, h, value, text, 1u);
}

uint8_t sl_ui_toggle_state(sl_ui_ctx_t *ui, uint32_t id,
                           uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                           uint8_t *value, const char *text, uint8_t enabled) {
    if (!ui || !ui->ctx || !value || w < 20u || h < 12u) return 0u;
    if (!text) text = "";

    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    if (enabled && hovered && ui->mouse_pressed) ui->active_id = id;
    int active = (ui->active_id == id);

    uint8_t changed = 0u;
    if (enabled && ui->mouse_released && active) {
        ui->active_id = 0u;
        if (hovered) {
            *value = *value ? 0u : 1u;
            changed = 1u;
        }
    }

    sl_ui_control_state_t state = SL_UI_STATE_NORMAL;
    if (!enabled) state = SL_UI_STATE_DISABLED;
    else if (active && ui->mouse_down) state = SL_UI_STATE_ACTIVE;
    else if (hovered) state = SL_UI_STATE_HOVER;
    uint32_t sw_h = (h > 6u) ? (h - 6u) : 6u;
    uint32_t sw_w = sw_h * 2u;
    if (sw_w < 20u) sw_w = 20u;
    if (sw_w + 8u > w) sw_w = (w > 8u) ? (w - 8u) : w;
    uint32_t sw_x = x + w - sw_w - 4u;
    uint32_t sw_y = y + ((h > sw_h) ? ((h - sw_h) / 2u) : 0u);

    // An inset pill; the knob raised when off, night lit with neon when on.
    // A skin may give the track and the knob of a switch that is on their own
    // look (switch-on, switch-knob-on: Acciaio's night track, its red knob).
    sl_ui_surface_as(ui, enabled && *value ? "switch-on" : NULL, SL_UI_SURF_INSET, sw_x, sw_y, sw_w, sw_h, sw_h / 2u);
    uint32_t knob = (sw_h > 6u) ? (sw_h - 6u) : sw_h;
    uint32_t knob_x = *value ? (sw_x + sw_w - knob - 3u) : (sw_x + 3u);
    sl_ui_surface_as(ui, enabled && *value ? "switch-knob-on" : NULL,
                     !enabled ? SL_UI_SURF_FLAT : (*value ? SL_UI_SURF_NIGHT_GLOW
                                                  : (state == SL_UI_STATE_HOVER ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED)),
                     knob_x, sw_y + 3u, knob, knob, knob / 2u);

    if (text[0]) {
        uint32_t text_x = x + 6u;
        uint32_t text_y = sl_ui_text_center_y(ui, y, h);
        if (text_x + sl_ui_font_w(ui) < sw_x) {
            sl_ui_text_tok(ui, text_x, text_y, text,
                           enabled ? SL_UI_COLOR_TEXT_PRIMARY : SL_UI_COLOR_TEXT_DISABLED);
        }
    }
    if (!enabled && active) ui->active_id = 0u;
    return changed;
}

uint8_t sl_ui_select_cycle(sl_ui_ctx_t *ui, uint32_t id,
                           uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                           uint32_t option_count, uint32_t *selected,
                           const char *current_text,
                           const char *options_pipe) {
    return sl_ui_select_cycle_state(ui, id, x, y, w, h, option_count, selected, current_text, options_pipe, 1u);
}

static void sl_ui_select_option_text(const char *options_pipe, uint32_t index,
                                     char *out, uint32_t out_cap) {
    uint32_t idx = 0u;
    uint32_t n = 0u;
    const char *start = options_pipe;
    const char *p = options_pipe;
    if (!out || out_cap == 0u) return;
    out[0] = '\0';
    if (!options_pipe || options_pipe[0] == '\0') return;

    while (1) {
        if (*p == '|' || *p == '\0') {
            if (idx == index) {
                const char *q = start;
                while (q < p && n + 1u < out_cap) {
                    out[n++] = *q++;
                }
                out[n] = '\0';
                return;
            }
            if (*p == '\0') break;
            idx++;
            start = p + 1;
        }
        p++;
    }
}

uint8_t sl_ui_select_cycle_state(sl_ui_ctx_t *ui, uint32_t id,
                                 uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                 uint32_t option_count, uint32_t *selected,
                                 const char *current_text, const char *options_pipe,
                                 uint8_t enabled) {
    return sl_ui_select_cycle_state_ex(ui, id,
                                       x, y, w, h,
                                       option_count, selected,
                                       current_text, options_pipe,
                                       NULL, 0u, enabled);
}

uint8_t sl_ui_select_cycle_state_ex(sl_ui_ctx_t *ui, uint32_t id,
                                    uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                    uint32_t option_count, uint32_t *selected,
                                    const char *current_text, const char *options_pipe,
                                    const peos_input_event_t *events, uint8_t event_count,
                                    uint8_t enabled) {
    if (!ui || !ui->ctx || !selected || !current_text || w < 16u || h < 12u) return 0u;
    if (option_count == 0u) return 0u;
    if (*selected >= option_count) *selected = 0u;

    uint32_t row_h = (h < 20u) ? 20u : h;
    uint32_t max_items = 6u;
    uint32_t desired_items = (option_count < max_items) ? option_count : max_items;

    uint32_t body_top = 0u;
    uint32_t body_bottom = ui->ctx->fb.height;
    if (ui->win) {
        uint32_t by, bh;
        sl_window_body_rect(ui->win, NULL, &by, NULL, &bh);
        if (bh > 0u) {
            body_top = by;
            body_bottom = by + bh;
        }
    }

    uint32_t trigger_bottom = y + h;
    uint32_t space_below = (body_bottom > trigger_bottom) ? (body_bottom - trigger_bottom) : 0u;
    uint32_t space_above = (y > body_top) ? (y - body_top) : 0u;
    uint32_t fit_below = (space_below > 2u) ? ((space_below - 2u) / row_h) : 0u;
    uint32_t fit_above = (space_above > 2u) ? ((space_above - 2u) / row_h) : 0u;

    uint8_t open_above = 0u;
    uint32_t fit_items = fit_below;
    if (fit_items == 0u && fit_above > 0u) {
        fit_items = fit_above;
        open_above = 1u;
    } else if (fit_above > fit_below && fit_above > 0u) {
        fit_items = fit_above;
        open_above = 1u;
    }
    if (fit_items == 0u) fit_items = 1u;

    uint32_t visible_items = desired_items;
    if (visible_items > fit_items) visible_items = fit_items;
    if (visible_items == 0u) visible_items = 1u;

    uint32_t popup_h = visible_items * row_h + 2u;
    uint32_t popup_y = open_above ? ((y >= popup_h) ? (y - popup_h) : body_top) : (y + h);
    if (!open_above && popup_y + popup_h > body_bottom) {
        popup_y = (y >= popup_h) ? (y - popup_h) : body_top;
    }
    if (popup_y < body_top) popup_y = body_top;
    if (popup_y + popup_h > body_bottom && body_bottom > popup_h) {
        popup_y = body_bottom - popup_h;
    }
    int was_open = (ui->select_open_id == id) ? 1 : 0;
    int open = was_open;
    uint32_t max_start = (option_count > visible_items) ? (option_count - visible_items) : 0u;
    uint8_t has_scrollbar = (option_count > visible_items && w > 20u) ? 1u : 0u;
    uint32_t scrollbar_w = has_scrollbar ? 8u : 0u;
    uint32_t list_w = (w > scrollbar_w) ? (w - scrollbar_w) : w;

    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    int popup_hovered = open ? sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, popup_y, w, popup_h) : 0;
    int popup_list_hovered = open ? sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, popup_y, list_w, popup_h) : 0;
    int popup_scroll_hovered = (open && has_scrollbar)
        ? sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x + list_w, popup_y, w - list_w, popup_h) : 0;
    if (enabled && hovered && ui->mouse_pressed) ui->active_id = id;
    int active = (ui->active_id == id);

    uint8_t changed = 0u;
    if (enabled && ui->mouse_released && active) {
        ui->active_id = 0u;
        if (hovered) {
            if (open) ui->select_open_id = 0u;
            else ui->select_open_id = id;
            open = (ui->select_open_id == id) ? 1 : 0;
        }
    }
    if (!enabled && open) {
        ui->select_open_id = 0u;
        open = 0;
    }
    if (open && !was_open) {
        uint32_t start = 0u;
        if (*selected >= visible_items) {
            start = *selected - (visible_items - 1u);
            if (start > max_start) start = max_start;
        }
        ui->select_scroll_idx = start;
    }
    if (ui->select_scroll_idx > max_start) ui->select_scroll_idx = max_start;

    sl_ui_control_state_t state = SL_UI_STATE_NORMAL;
    if (!enabled) state = SL_UI_STATE_DISABLED;
    else if (open || (active && ui->mouse_down)) state = SL_UI_STATE_ACTIVE;
    else if (hovered) state = SL_UI_STATE_HOVER;
    sl_ui_surface_as(ui, state == SL_UI_STATE_ACTIVE ? "pressed" : NULL,
                     state == SL_UI_STATE_DISABLED ? SL_UI_SURF_FLAT
                     : (state == SL_UI_STATE_ACTIVE ? SL_UI_SURF_INSET
                        : (state == SL_UI_STATE_HOVER ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED)),
                     x, y, w, h, sl_ui_pill_r(h, 14u));

    uint32_t text_y = sl_ui_text_center_y(ui, y, h);
    sl_ui_text_tok(ui, x + 12u, text_y, current_text,
                   enabled ? SL_UI_COLOR_TEXT_PRIMARY : SL_UI_COLOR_TEXT_DISABLED);
    sl_ui_text_tok(ui, x + w - 18u, text_y, open ? "v" : ">",
                   enabled ? SL_UI_COLOR_TEXT_SECONDARY : SL_UI_COLOR_TEXT_DISABLED);
    if (!enabled && active) ui->active_id = 0u;

    if (open) {
        if (enabled && popup_hovered && !ui->wheel_consumed && max_start > 0u) {
            int32_t wheel = (ui->wheel_y != 0) ? ui->wheel_y : ui->wheel_x;
            if (wheel != 0) {
                int64_t nv = (int64_t)ui->select_scroll_idx - (int64_t)wheel;
                if (nv < 0) nv = 0;
                if (nv > (int64_t)max_start) nv = (int64_t)max_start;
                ui->select_scroll_idx = (uint32_t)nv;
                ui->wheel_consumed = 1u;
            }
        }

        if (enabled && popup_scroll_hovered && has_scrollbar && ui->mouse_pressed) {
            uint32_t track_y = popup_y + 2u;
            uint32_t track_h = (popup_h > 4u) ? (popup_h - 4u) : 0u;
            if (track_h > 0u && max_start > 0u) {
                uint32_t thumb_h = (uint32_t)(((uint64_t)visible_items * (uint64_t)track_h) / (uint64_t)option_count);
                if (thumb_h < 8u) thumb_h = 8u;
                if (thumb_h > track_h) thumb_h = track_h;
                uint32_t travel = track_h - thumb_h;
                uint32_t cy = ui->cursor_y;
                if (cy < track_y) cy = track_y;
                if (cy > track_y + track_h) cy = track_y + track_h;
                uint32_t pos = (cy > (track_y + (thumb_h / 2u))) ? (cy - track_y - (thumb_h / 2u)) : 0u;
                if (pos > travel) pos = travel;
                ui->select_scroll_idx = (travel > 0u)
                    ? (uint32_t)(((uint64_t)pos * (uint64_t)max_start) / (uint64_t)travel)
                    : 0u;
            }
        }

        for (uint8_t i = 0u; i < event_count; i++) {
            uint16_t code = sl_ui_norm_keycode(events[i].code);
            if (code == PEOS_KEY_LSHIFT || code == PEOS_KEY_RSHIFT) {
                ui->shift_down = events[i].pressed ? 1u : 0u;
                continue;
            }
            if (code == PEOS_KEY_LCTRL || code == PEOS_KEY_RCTRL_NORM) {
                ui->ctrl_down = events[i].pressed ? 1u : 0u;
                continue;
            }
            if (code == PEOS_KEY_LALT || code == PEOS_KEY_RALT_NORM) {
                ui->alt_down = events[i].pressed ? 1u : 0u;
                continue;
            }
            if (code == PEOS_KEY_LSUPER_NORM || code == PEOS_KEY_RSUPER_NORM) {
                ui->super_down = events[i].pressed ? 1u : 0u;
                continue;
            }
            if (!enabled || !events[i].pressed) continue;

            if (code == PEOS_KEY_ESC) {
                ui->select_open_id = 0u;
                open = 0;
                break;
            }
            if (code == PEOS_KEY_ENTER) {
                ui->select_open_id = 0u;
                open = 0;
                break;
            }
            if (code == PEOS_KEY_UP_NORM) {
                if (*selected > 0u) {
                    (*selected)--;
                    changed = 1u;
                }
            } else if (code == PEOS_KEY_DOWN_NORM) {
                if ((*selected + 1u) < option_count) {
                    (*selected)++;
                    changed = 1u;
                }
            } else {
                continue;
            }

            if (*selected < ui->select_scroll_idx) {
                ui->select_scroll_idx = *selected;
            } else if (*selected >= ui->select_scroll_idx + visible_items) {
                ui->select_scroll_idx = *selected - visible_items + 1u;
            }
            if (ui->select_scroll_idx > max_start) ui->select_scroll_idx = max_start;
        }

        uint32_t start_idx = ui->select_scroll_idx;
        if (start_idx > max_start) start_idx = max_start;
        ui->select_scroll_idx = start_idx;

        ui->select_overlay_pending = 1u;
        ui->select_overlay_id = id;
        ui->select_overlay_x = x;
        ui->select_overlay_y = popup_y;
        ui->select_overlay_w = w;
        ui->select_overlay_row_h = row_h;
        ui->select_overlay_start_idx = start_idx;
        ui->select_overlay_visible_items = visible_items;
        ui->select_overlay_option_count = option_count;
        ui->select_overlay_selected = *selected;
        ui->select_overlay_options_pipe = options_pipe;

        if (enabled && ui->mouse_released && !active) {
            if (popup_list_hovered) {
                uint32_t rel = (ui->cursor_y >= popup_y + 1u) ? (ui->cursor_y - (popup_y + 1u)) : 0u;
                uint32_t item = rel / row_h;
                if (item < visible_items) {
                    uint32_t picked = start_idx + item;
                    if (picked < option_count && *selected != picked) {
                        *selected = picked;
                        changed = 1u;
                    }
                }
                ui->select_open_id = 0u;
            } else if (!hovered) {
                ui->select_open_id = 0u;
            }
        }
    }

    return changed;
}

void sl_ui_draw_overlays(sl_ui_ctx_t *ui) {
    if (!ui || !ui->ctx) return;
    sl_ui_field_menu_draw(ui);
    if (!ui->select_overlay_pending) return;

    uint32_t x = ui->select_overlay_x;
    uint32_t y = ui->select_overlay_y;
    uint32_t w = ui->select_overlay_w;
    uint32_t row_h = ui->select_overlay_row_h;
    uint32_t start_idx = ui->select_overlay_start_idx;
    uint32_t visible_items = ui->select_overlay_visible_items;
    uint32_t option_count = ui->select_overlay_option_count;
    uint32_t selected = ui->select_overlay_selected;
    const char *options_pipe = ui->select_overlay_options_pipe;
    uint32_t popup_h = visible_items * row_h + 2u;
    uint8_t has_scrollbar = (option_count > visible_items && w > 20u) ? 1u : 0u;
    uint32_t scrollbar_w = has_scrollbar ? 8u : 0u;
    uint32_t list_w = (w > scrollbar_w) ? (w - scrollbar_w) : w;
    uint32_t max_start = (option_count > visible_items) ? (option_count - visible_items) : 0u;
    if (start_idx > max_start) start_idx = max_start;

    sl_ui_surface(ui, SL_UI_SURF_RAISED_HI, x, y, w, popup_h, 12u);

    for (uint32_t i = 0u; i < visible_items; i++) {
        uint32_t opt_idx = start_idx + i;
        uint32_t iy = y + 1u + i * row_h;
        if (opt_idx >= option_count) break;

        int item_hover = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x + 1u, iy, list_w - 2u, row_h);
        if (item_hover) sl_ui_surface(ui, SL_UI_SURF_INSET, x + 4u, iy + 1u, list_w - 8u, row_h - 2u, sl_ui_pill_r(row_h - 2u, 10u));
        else if (opt_idx == selected) sl_ui_surface(ui, SL_UI_SURF_NIGHT, x + 4u, iy + 1u, list_w - 8u, row_h - 2u, sl_ui_pill_r(row_h - 2u, 10u));

        char opt_text[128];
        sl_ui_select_option_text(options_pipe, opt_idx, opt_text, (uint32_t)sizeof(opt_text));
        sl_ui_text_tok(ui, x + 14u, sl_ui_text_center_y(ui, iy, row_h), opt_text,
                       (opt_idx == selected && !item_hover) ? SL_UI_COLOR_NEON : SL_UI_COLOR_TEXT_PRIMARY);
    }

    if (has_scrollbar) {
        uint32_t sx = x + list_w;
        uint32_t sy = y + 1u;
        uint32_t sw = w - list_w;
        uint32_t sh = (popup_h > 2u) ? (popup_h - 2u) : 0u;
        if (sw > 0u && sh > 0u) {
            uint32_t track_x = sx + 2u;
            uint32_t track_y = sy + 1u;
            uint32_t track_w = (sw > 4u) ? (sw - 4u) : sw;
            uint32_t track_h = (sh > 2u) ? (sh - 2u) : sh;
            if (track_w > 0u && track_h > 0u) {
                sl_ui_surface(ui, SL_UI_SURF_INSET, track_x, track_y, track_w, track_h, track_w / 2u);
                uint32_t thumb_h = (uint32_t)(((uint64_t)visible_items * (uint64_t)track_h) / (uint64_t)option_count);
                if (thumb_h < 8u) thumb_h = 8u;
                if (thumb_h > track_h) thumb_h = track_h;
                uint32_t travel = track_h - thumb_h;
                uint32_t thumb_y = (max_start > 0u)
                    ? (track_y + (uint32_t)(((uint64_t)start_idx * (uint64_t)travel) / (uint64_t)max_start))
                    : track_y;
                sl_ui_surface(ui, SL_UI_SURF_NIGHT, track_x, thumb_y, track_w, thumb_h, track_w / 2u);
            }
        }
    }
}

uint8_t sl_ui_text_input(sl_ui_ctx_t *ui, uint32_t id,
                         uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                         char *text, uint32_t text_cap,
                         const peos_input_event_t *events, uint8_t event_count) {
    return sl_ui_text_input_state(ui, id, x, y, w, h, text, text_cap, events, event_count, 1u);
}

// ------------------------------------- a text field's menu and history (0.14.0, phase 3)
//
// The right button on a field opens a menu Starlight draws (as an app's
// context menu): undo, redo, cut, copy, paste, paste from the clipboard
// manager, delete, select all, then the app's own options for that field.
// Undo keeps the field with the caret's last states (peos/text_undo.h).

static const char *const k_fmenu_keys[SL_UI_FMENU_COUNT] = {
    "field.undo", "field.redo", "field.cut", "field.copy", "field.paste",
    "field.paste_from", "field.delete", "field.select_all",
};
// Each option's key, at the right of its row, so that it is learnt
// (docs/system-apps-ux-plan.md, Starlight big item 9); NULL: none.
static const peos_shortcut_t k_fmenu_shortcut[SL_UI_FMENU_COUNT] = {
    PEOS_SHORTCUT_UNDO, PEOS_SHORTCUT_REDO, PEOS_SHORTCUT_CUT, PEOS_SHORTCUT_COPY, PEOS_SHORTCUT_PASTE,
    PEOS_SHORTCUT_COUNT, PEOS_SHORTCUT_COUNT, PEOS_SHORTCUT_COUNT,
};
static const char *const k_fmenu_shortcut_key[SL_UI_FMENU_COUNT] = {   // the translated ones
    NULL, NULL, NULL, NULL, NULL, "field.key.caps_hold", "field.key.delete", NULL,
};

void sl_ui_free(sl_ui_ctx_t *ui) {
    if (!ui || !ui->undo) return;
    peos_undo_clear(ui->undo);
    free(ui->undo);
    ui->undo = NULL;
}

static void sl_ui_undo_sync(sl_ui_ctx_t *ui, uint32_t id, const char *text, uint32_t caret) {
    if (!ui->undo) ui->undo = (peos_text_undo_t *)calloc(1u, sizeof(*ui->undo));
    if (ui->undo) peos_undo_sync(ui->undo, id, text, caret);
}

static uint8_t g_ui_pasted;   // this pass pasted: a step of its own

static void sl_ui_undo_record(sl_ui_ctx_t *ui, uint32_t id, const char *text, uint32_t caret) {
    if (!ui->undo) return;
    if (g_ui_pasted) peos_undo_break(ui->undo);
    peos_undo_record(ui->undo, id, text, caret, sl_frame_time_ns());
    if (g_ui_pasted) peos_undo_break(ui->undo);
    g_ui_pasted = 0u;
}

static uint8_t sl_ui_undo_apply(sl_ui_ctx_t *ui, uint32_t id, char *text, uint32_t *len, uint32_t text_cap,
                                uint8_t redo) {
    if (!ui->undo || !peos_undo_apply(ui->undo, id, text, len, text_cap, &ui->text_caret_pos, redo)) return 0u;
    sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
    return 1u;
}

static uint32_t sl_ui_field_menu_count(const sl_ui_ctx_t *ui, const char **app) {
    *app = ui->field_menu_app && ui->field_menu_id ? ui->field_menu_app(ui->field_menu_app_user, ui->field_menu_id)
                                                   : NULL;
    uint32_t n = SL_UI_FMENU_COUNT;
    if (*app && **app) {
        n++;
        for (const char *c = *app; *c; c++) n += *c == '|';
    }
    return n;
}

// Option i's label ("~" first: there, but not now).
static void sl_ui_field_menu_label(uint32_t i, char *out, size_t cap, void *user) {
    const sl_ui_ctx_t *ui = (const sl_ui_ctx_t *)user;
    out[0] = '\0';
    if (i < SL_UI_FMENU_COUNT) {
        uint8_t off = (ui->field_menu_off >> i) & 1u;
        size_t o = 0u;
        // the groups: undo and redo, the clipboard's, all of the text
        if ((i == SL_UI_FMENU_CUT || i == SL_UI_FMENU_SELECT_ALL) && cap > 1u) out[o++] = SL_CONTEXT_MENU_GROUP;
        if (off && cap > o + 1u) out[o++] = '~';
        const char *t = sl_tr(k_fmenu_keys[i]);
        size_t n = strlen(t);
        if (n > cap - 1u - o) n = cap - 1u - o;
        memcpy(out + o, t, n);
        out[o + n] = '\0';
        // "label\tkey": the menu draws the key at the right (context_menu_renderer.c)
        const char *key = k_fmenu_shortcut[i] != PEOS_SHORTCUT_COUNT ? peos_shortcut_name(sl_input_classic(), k_fmenu_shortcut[i])
                          : k_fmenu_shortcut_key[i] ? sl_tr(k_fmenu_shortcut_key[i]) : NULL;
        if (key) {
            size_t used = o + n, kn = strlen(key);
            if (used + 1u + kn < cap) {
                out[used] = '\t';
                memcpy(out + used + 1u, key, kn + 1u);
            }
        }
        return;
    }
    const char *app = NULL;
    (void)sl_ui_field_menu_count(ui, &app);
    uint32_t k = i - SL_UI_FMENU_COUNT;
    for (const char *c = app; c && *c; c++) {   // the k-th piece of "a|b|c"
        if (k == 0u) {
            size_t n = 0u, o = 0u;
            // the app's options are a group of their own
            if (i == SL_UI_FMENU_COUNT && *c != SL_CONTEXT_MENU_GROUP && cap > 1u) out[o++] = SL_CONTEXT_MENU_GROUP;
            while (c[n] && c[n] != '|') n++;
            if (n > cap - 1u - o) n = cap - 1u - o;
            memcpy(out + o, c, n);
            out[o + n] = '\0';
            return;
        }
        if (*c == '|') k--;
    }
}

static void sl_ui_field_menu_close(sl_ui_ctx_t *ui) {
    ui->field_menu_id = 0u;
    ui->field_menu_press = 0u;
    ui->field_menu_w = ui->field_menu_h = 0u;
}

// Where the open menu goes: at the pointer where it opened, kept in the window.
static void sl_ui_field_menu_layout(sl_ui_ctx_t *ui) {
    const char *app = NULL;
    uint32_t count = sl_ui_field_menu_count(ui, &app);
    // as an app's context menu: the same measures (context_menu_renderer.c)
    uint32_t row_h = sl_context_menu_row_h(ui->ctx);
    uint32_t w = sl_context_menu_width(ui->ctx, sl_ui_field_menu_label, ui, count);
    uint32_t h = sl_context_menu_height(ui->ctx, sl_ui_field_menu_label, ui, count, count);
    if (w < 180u) w = 180u;
    uint32_t x = ui->field_menu_anchor_x, y = ui->field_menu_anchor_y;
    if (ui->win) {
        uint32_t right = ui->win->x + ui->win->width, bottom = ui->win->y + ui->win->height;
        if (x + w > right && right > w) x = right - w;
        // under the pointer, or over it, or (a low window) as far down as it
        // goes; never over the title, where its first rows were cut
        uint32_t top = ui->win->y, body_h = 0u;
        sl_window_body_rect(ui->win, NULL, &top, NULL, &body_h);
        if (body_h) bottom = top + body_h;
        if (y + h > bottom) y = y >= top + h ? y - h : bottom > top + h ? bottom - h : top;
        if (x < ui->win->x) x = ui->win->x;
        if (y < top) y = top;
    }
    ui->field_menu_x = x;
    ui->field_menu_y = y;
    ui->field_menu_w = w;
    ui->field_menu_h = h;
    ui->field_menu_row_h = row_h;
}

uint8_t sl_ui_field_menu_rect(const sl_ui_ctx_t *ui, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (!ui || !ui->field_menu_id || !ui->field_menu_w) return 0u;
    *x = ui->field_menu_x;
    *y = ui->field_menu_y;
    *w = ui->field_menu_w;
    *h = ui->field_menu_h;
    return 1u;
}

void sl_ui_field_menu_input(sl_ui_ctx_t *ui, const peos_input_event_t *events, uint8_t event_count) {
    if (!ui || !ui->field_menu_id) return;
    if (ui->mouse_r_pressed) {   // the right button again: the field under it opens a new one
        sl_ui_field_menu_close(ui);
        return;
    }
    for (uint8_t i = 0u; i < event_count; i++) {
        if (events[i].pressed && sl_ui_norm_keycode(events[i].code) == PEOS_KEY_ESC) {
            sl_ui_field_menu_close(ui);
            return;
        }
    }
    int inside = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, ui->field_menu_x, ui->field_menu_y,
                                     ui->field_menu_w, ui->field_menu_h);
    if (ui->mouse_pressed) {
        if (!inside) {   // a click elsewhere closes it, and does what it does
            sl_ui_field_menu_close(ui);
            return;
        }
        ui->field_menu_press = 1u;
        ui->mouse_pressed = 0u;   // the controls under the menu do not see it
    }
    if (ui->field_menu_press) ui->mouse_down = 0u;
    if (!ui->mouse_released || !ui->field_menu_press) return;
    ui->field_menu_press = 0u;
    ui->mouse_released = 0u;
    if (!inside || ui->field_menu_row_h == 0u) return;
    const char *app = NULL;
    uint32_t count = sl_ui_field_menu_count(ui, &app);
    int32_t at = sl_context_menu_row_at(ui->ctx, sl_ui_field_menu_label, ui, ui->field_menu_x, ui->field_menu_y,
                                        ui->field_menu_w, ui->field_menu_h, 0u, count, ui->cursor_x, ui->cursor_y);
    if (at < 0) return;   // the menu's margin, a line
    uint32_t row = (uint32_t)at;
    char label[128];
    sl_ui_field_menu_label(row, label, sizeof(label), ui);
    uint8_t off = 0u;
    (void)sl_context_menu_text(label, &off);
    if (off) return;   // the menu stays
    if (row < SL_UI_FMENU_COUNT) {
        ui->field_menu_pick = row + 1u;   // the field does it in its pass, then closes the menu
        return;
    }
    ui->field_menu_app_pick = row - SL_UI_FMENU_COUNT + 1u;
    ui->field_menu_app_id = ui->field_menu_id;
    sl_ui_field_menu_close(ui);
}

static void sl_ui_field_menu_draw(sl_ui_ctx_t *ui) {
    if (!ui->field_menu_id || !ui->field_menu_w) return;
    const char *app = NULL;
    uint32_t count = sl_ui_field_menu_count(ui, &app);
    int32_t hover = sl_context_menu_row_at(ui->ctx, sl_ui_field_menu_label, ui, ui->field_menu_x, ui->field_menu_y,
                                           ui->field_menu_w, ui->field_menu_h, 0u, count, ui->cursor_x, ui->cursor_y);
    sl_context_menu_draw(ui->ctx, ui->field_menu_x, ui->field_menu_y, ui->field_menu_w, ui->field_menu_h,
                         ui->field_menu_row_h, count, 0u, count, hover, 0u, sl_ui_field_menu_label, ui);
}

// A field's part, before its keys: the right button opens its menu (a
// press outside the selection moves the caret there first), what the menu
// chose and Caps+Z / Caps+Y are done. -> 1 when the text changed.
static uint8_t sl_ui_field_menu_pass(sl_ui_ctx_t *ui, uint32_t id, int hovered, uint32_t hit,
                                     char *text, uint32_t *len, uint32_t text_cap, uint8_t *restored) {
    uint8_t changed = 0u;
    *restored = 0u;
    if (hovered && ui->mouse_r_pressed) {
        uint32_t a = 0u, b = 0u;
        if (!sl_ui_selection_range(ui, id, &a, &b) || hit < a || hit > b) {
            ui->text_caret_pos = hit > *len ? *len : hit;
            sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
        }
        ui->field_menu_id = id;
        ui->field_menu_anchor_x = ui->cursor_x;
        ui->field_menu_anchor_y = ui->cursor_y;
        ui->field_menu_pick = 0u;
        ui->field_menu_press = 0u;
        ui->mouse_r_pressed = 0u;
    }
    uint32_t what = UINT32_MAX;
    if (ui->field_menu_pick && ui->field_menu_id == id) {
        what = ui->field_menu_pick - 1u;
        ui->field_menu_pick = 0u;
        sl_ui_field_menu_close(ui);
    }
    if (ui->clipboard_cmds & SL_CLIP_CMD_UNDO) what = SL_UI_FMENU_UNDO;
    if (ui->clipboard_cmds & SL_CLIP_CMD_REDO) what = SL_UI_FMENU_REDO;
    if (ui->clipboard_cmds & SL_CLIP_CMD_CUT) what = SL_UI_FMENU_CUT;   // Caps+D
    ui->clipboard_cmds &= ~(uint32_t)(SL_CLIP_CMD_UNDO | SL_CLIP_CMD_REDO | SL_CLIP_CMD_CUT);
    uint32_t a = 0u, b = 0u;
    uint8_t sel = sl_ui_selection_range(ui, id, &a, &b);
    switch (what) {
    case SL_UI_FMENU_UNDO:
    case SL_UI_FMENU_REDO:
        if (sl_ui_undo_apply(ui, id, text, len, text_cap, what == SL_UI_FMENU_REDO)) changed = *restored = 1u;
        break;
    case SL_UI_FMENU_CUT:
        if (sel && sl_ui_clipboard_copy_selection(ui, id, text) &&
            sl_ui_text_delete_selection(ui, id, text, len, &ui->text_caret_pos)) changed = 1u;
        break;
    case SL_UI_FMENU_COPY:
        // As Caps+A: the caller copies right after, with the copy's sign.
        if (sel) ui->clipboard_cmds |= SL_CLIP_CMD_COPY;
        break;
    case SL_UI_FMENU_PASTE:
        if (sl_ui_text_apply_paste(ui, id, text, len, text_cap, &ui->text_caret_pos)) changed = g_ui_pasted = 1u;
        break;
    case SL_UI_FMENU_PASTE_FROM:
        sl_clipboard_open_manager_then_paste();   // the one chosen comes back as Caps+S
        break;
    case SL_UI_FMENU_DELETE:
        if (sl_ui_text_delete_selection(ui, id, text, len, &ui->text_caret_pos)) changed = 1u;
        break;
    case SL_UI_FMENU_SELECT_ALL:
        ui->text_caret_pos = *len;
        ui->text_select_id = id;
        ui->text_select_anchor_pos = 0u;
        ui->text_select_focus_pos = *len;
        break;
    default:
        break;
    }
    if (ui->field_menu_id == id) {   // what can be chosen now, for the labels
        uint32_t off = 0u;
        sel = sl_ui_selection_range(ui, id, NULL, NULL);
        if (!peos_undo_can(ui->undo, id, 0u)) off |= 1u << SL_UI_FMENU_UNDO;
        if (!peos_undo_can(ui->undo, id, 1u)) off |= 1u << SL_UI_FMENU_REDO;
        if (!sel) off |= (1u << SL_UI_FMENU_CUT) | (1u << SL_UI_FMENU_COPY) | (1u << SL_UI_FMENU_DELETE);
        if (!sl_clipboard_has_text()) off |= 1u << SL_UI_FMENU_PASTE;
        if (!sl_clipboard_has_any()) off |= 1u << SL_UI_FMENU_PASTE_FROM;
        if (*len == 0u) off |= 1u << SL_UI_FMENU_SELECT_ALL;
        ui->field_menu_off = off;
        sl_ui_field_menu_layout(ui);
    }
    return changed;
}

static uint32_t sl_ui_ta_flags(const sl_ui_ctx_t *ui, uint32_t id);

// A byte's kind for a double click's word: 1 a letter, a digit, '_' or a
// byte of a multi-byte character; 2 a space; 0 anything else (an address's
// '/', '.', ':' end a word, as in a browser's address bar).
static uint8_t sl_ui_word_kind(char c) {
    unsigned char u = (unsigned char)c;
    if (u >= 0x80u || u == '_' || (u >= '0' && u <= '9') || ((u | 0x20u) >= 'a' && (u | 0x20u) <= 'z')) return 1u;
    if (u == ' ' || u == '	') return 2u;
    return 0u;
}

// The run of bytes of the same kind around pos (the character after it; at
// the end, the one before): [*a, *b).
static void sl_ui_word_at(const char *text, uint32_t len, uint32_t pos, uint32_t *a, uint32_t *b) {
    *a = *b = pos;
    if (len == 0u) return;
    if (pos >= len) pos = len - 1u;
    uint8_t kind = sl_ui_word_kind(text[pos]);
    uint32_t s = pos, e = pos + 1u;
    while (s > 0u && sl_ui_word_kind(text[s - 1u]) == kind) s--;
    while (e < len && sl_ui_word_kind(text[e]) == kind) e++;
    if (kind != 1u) {   // punctuation or spaces: one character (not "://" at once)
        s = pos;
        e = sl_ui_utf8_next_pos(text, pos, len);
    }
    *a = s;
    *b = e;
}

uint8_t sl_ui_text_input_state(sl_ui_ctx_t *ui, uint32_t id,
                               uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                               char *text, uint32_t text_cap,
                               const peos_input_event_t *events, uint8_t event_count,
                               uint8_t enabled) {
    if (!ui || !ui->ctx || !text || text_cap < 2u || w < 16u || h < 12u) return 0u;

    uint8_t app_selected = 0u;
    if (ui->text_area_select_id == id && enabled) {   // the app selects (TEXT_SELECT): a field too (Ctrl+L)
        uint32_t l = sl_ui_strlen(text), a = ui->text_area_select_start, b = ui->text_area_select_end;
        if (a > l) a = l;
        if (b > l) b = l;
        ui->focused_id = id;
        ui->text_caret_id = id;
        ui->text_caret_pos = b;
        ui->text_input_scroll_col = 0u;
        ui->text_select_id = id;
        ui->text_select_anchor_pos = a;
        ui->text_select_focus_pos = b;
        ui->text_area_select_id = 0u;
        app_selected = 1u;
    }

    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    if (enabled && ui->mouse_pressed && !app_selected) {
        if (hovered) {
            ui->focused_id = id;
            ui->active_id = id;
        }
        else if (ui->focused_id == id) ui->focused_id = 0u;
    }
    if (enabled && ui->mouse_r_pressed && hovered) ui->focused_id = id;   // its menu: the field first
    if (!enabled && ui->focused_id == id) ui->focused_id = 0u;
    if (!enabled && ui->active_id == id) ui->active_id = 0u;
    int focused = (ui->focused_id == id);

    uint32_t len = sl_ui_strlen(text);
    if (len >= text_cap) {
        len = text_cap - 1u;
        text[len] = '\0';
    }
    if (focused && ui->text_caret_id != id) {
        ui->text_caret_id = id;
        ui->text_caret_pos = len;
        ui->text_input_scroll_col = 0u;
        sl_ui_selection_collapse(ui, id, len);
    }
    if (ui->text_caret_id == id && ui->text_caret_pos > len) ui->text_caret_pos = len;
    if (ui->text_caret_id == id && ui->text_caret_pos > 0u &&
        sl_ui_utf8_is_cont(text[ui->text_caret_pos])) {
        ui->text_caret_pos = sl_ui_utf8_prev_pos(text, ui->text_caret_pos);
    }
    if (ui->text_select_id == id) {
        if (ui->text_select_anchor_pos > len) ui->text_select_anchor_pos = len;
        if (ui->text_select_focus_pos > len) ui->text_select_focus_pos = len;
    }

    // An address bar's clicks (SL_UI_TA_SELECT_ON_FOCUS): the first into it selects all.
    uint8_t select_on_focus = (sl_ui_ta_flags(ui, id) & SL_UI_TA_SELECT_ON_FOCUS) != 0u;
    if (enabled && ui->mouse_pressed && hovered && !app_selected) {
        ui->text_caret_pos = sl_ui_text_input_hit_pos(ui, id, x, w, text, len);
        if (ui->text_caret_pos > len) ui->text_caret_pos = len;
        sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
        ui->field_click_mode = 0u;
        if (select_on_focus) {
            uint64_t now = sl_frame_time_ns();
            uint64_t limit = (uint64_t)(ui->double_click_ms ? ui->double_click_ms : 400u) * 1000000ull;
            uint32_t dx = ui->cursor_x > ui->field_click_x ? ui->cursor_x - ui->field_click_x
                                                            : ui->field_click_x - ui->cursor_x;
            if (ui->field_click_id == id && now - ui->field_click_ns <= limit && dx <= 4u) {
                uint32_t a = 0u, b = 0u;   // a double click: the word under it
                sl_ui_word_at(text, len, ui->text_caret_pos, &a, &b);
                ui->text_caret_pos = b;
                ui->text_select_id = id;
                ui->text_select_anchor_pos = a;
                ui->text_select_focus_pos = b;
                ui->field_click_mode = 2u;
                ui->field_click_id = 0u;
            } else {
                ui->field_click_id = id;
                ui->field_click_ns = now;
                ui->field_click_x = ui->cursor_x;
                if (ui->field_focus_seen != id) ui->field_click_mode = 1u;   // not yet its keyboard: all, at the release
            }
        }
    }
    if (enabled && ui->active_id == id && ui->mouse_down && !(select_on_focus && ui->field_click_mode == 2u)) {
        uint32_t old_pos = ui->text_caret_pos;
        uint32_t new_pos = sl_ui_text_input_hit_pos(ui, id, x, w, text, len);
        if (new_pos > len) new_pos = len;
        if (new_pos != old_pos && ui->field_click_mode == 1u) ui->field_click_mode = 0u;   // dragged: that range
        sl_ui_move_caret(ui, id, old_pos, new_pos, 1u);
    }
    if (ui->mouse_released && ui->active_id == id) {
        if (select_on_focus && ui->field_click_mode == 1u && ui->focused_id == id) {
            ui->text_caret_pos = len;
            ui->text_select_id = id;
            ui->text_select_anchor_pos = 0u;
            ui->text_select_focus_pos = len;
        }
        ui->field_click_mode = 0u;
        ui->active_id = 0u;
    }

    uint8_t changed = 0u;
    uint8_t restored = 0u;
    if (enabled && focused) {
        sl_ui_undo_sync(ui, id, text, ui->text_caret_pos);
        uint32_t hit = (hovered && ui->mouse_r_pressed) ? sl_ui_text_input_hit_pos(ui, id, x, w, text, len) : ui->text_caret_pos;
        changed |= sl_ui_field_menu_pass(ui, id, hovered, hit, text, &len, text_cap, &restored);
    }
    (void)restored;
    if (enabled && focused) {
        if (ui->clipboard_cmds & SL_CLIP_CMD_COPY) {
            uint32_t sel_start = 0u, sel_end = 0u;
            int32_t fx = 0, fy = 0;
            if (sl_ui_selection_range(ui, id, &sel_start, &sel_end) &&
                sl_ui_clipboard_copy_selection(ui, id, text)) {
                sl_ui_text_input_copy_point(ui, id, x, y, w, h, text, len, &fx, &fy);
                sl_ui_clipboard_notify_copy_feedback(ui, text, sel_start, sel_end, fx, fy);
            }
            ui->clipboard_cmds &= ~SL_CLIP_CMD_COPY;
        }
        if (ui->clipboard_cmds & SL_CLIP_CMD_PASTE) {
            if (sl_ui_text_apply_paste(ui, id, text, &len, text_cap, &ui->text_caret_pos)) changed = g_ui_pasted = 1u;
            ui->clipboard_cmds &= ~SL_CLIP_CMD_PASTE;
        }
        if (ui->insert_len) {   // the dictation's text, as a paste
            if (sl_ui_text_apply_bytes(ui, id, text, &len, text_cap, &ui->text_caret_pos, ui->insert_text, ui->insert_len))
                changed = g_ui_pasted = 1u;
            ui->insert_len = 0u;
        }
    }
    for (uint8_t i = 0u; i < event_count; i++) {
        uint16_t code = sl_ui_norm_keycode(events[i].code);
        // The keypad writes in a field (its 4 is not the arrow left; Num Lock is on).
        if (code != PEOS_KEY_ENTER && sl_keyboard_code_is_keypad(events[i].code)) code = 0u;
        if (sl_keyboard_event_is_altgr(&events[i])) {
            ui->altgr_down = events[i].pressed ? 1u : 0u;
            continue;
        }
        if (code == PEOS_KEY_LSHIFT || code == PEOS_KEY_RSHIFT) {
            ui->shift_down = events[i].pressed ? 1u : 0u;
            continue;
        }
        if (code == PEOS_KEY_LCTRL) {
            ui->ctrl_down = events[i].pressed ? 1u : 0u;
            continue;
        }
        if (code == PEOS_KEY_LALT) {
            ui->alt_down = events[i].pressed ? 1u : 0u;
            continue;
        }
        if (code == PEOS_KEY_LSUPER_NORM || code == PEOS_KEY_RSUPER_NORM) {
            ui->super_down = events[i].pressed ? 1u : 0u;
            continue;
        }
        if (!enabled || !focused || !events[i].pressed) continue;
        if (ui->ctrl_down && code == PEOS_KEY_A) {
            ui->text_caret_pos = len;
            ui->text_select_id = id;
            ui->text_select_anchor_pos = 0u;
            ui->text_select_focus_pos = len;
            continue;
        }
        if (events[i].code == PEOS_KEY_DELETE) {   // Canc: the character at the right (E0 53: not the keypad's '.')
            if (sl_ui_text_delete_selection(ui, id, text, &len, &ui->text_caret_pos)) {
                changed = 1u;
            } else if (ui->text_caret_pos < len) {
                uint32_t next = sl_ui_utf8_next_pos(text, ui->text_caret_pos, len);
                uint32_t removed = next - ui->text_caret_pos;
                for (uint32_t j = ui->text_caret_pos; j + removed <= len; j++) {
                    text[j] = text[j + removed];
                }
                len -= removed;
                sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
                changed = 1u;
            }
            continue;
        }
        if (code == PEOS_KEY_BACKSPACE) {
            if (sl_ui_text_delete_selection(ui, id, text, &len, &ui->text_caret_pos)) {
                changed = 1u;
            } else if (ui->text_caret_pos > 0u && len > 0u) {
                uint32_t prev = sl_ui_utf8_prev_pos(text, ui->text_caret_pos);
                uint32_t removed = ui->text_caret_pos - prev;
                for (uint32_t j = prev; j + removed <= len; j++) {
                    text[j] = text[j + removed];
                }
                ui->text_caret_pos = prev;
                len -= removed;
                sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
                changed = 1u;
            }
            continue;
        }
        if (code == PEOS_KEY_LEFT_NORM) {
            uint32_t sel_start = 0u, sel_end = 0u;
            if (!ui->shift_down && sl_ui_selection_range(ui, id, &sel_start, &sel_end)) {
                sl_ui_move_caret(ui, id, ui->text_caret_pos, sel_start, 0u);
            } else {
                uint32_t old_pos = ui->text_caret_pos;
                uint32_t new_pos = old_pos;
                if (new_pos > 0u) new_pos = sl_ui_utf8_prev_pos(text, new_pos);
                sl_ui_move_caret(ui, id, old_pos, new_pos, ui->shift_down);
            }
            continue;
        }
        if (code == PEOS_KEY_RIGHT_NORM) {
            uint32_t sel_start = 0u, sel_end = 0u;
            if (!ui->shift_down && sl_ui_selection_range(ui, id, &sel_start, &sel_end)) {
                sl_ui_move_caret(ui, id, ui->text_caret_pos, sel_end, 0u);
            } else {
                uint32_t old_pos = ui->text_caret_pos;
                uint32_t new_pos = old_pos;
                if (new_pos < len) new_pos = sl_ui_utf8_next_pos(text, new_pos, len);
                sl_ui_move_caret(ui, id, old_pos, new_pos, ui->shift_down);
            }
            continue;
        }
        if (code == PEOS_KEY_HOME_NORM) {
            sl_ui_move_caret(ui, id, ui->text_caret_pos, 0u, ui->shift_down);
            continue;
        }
        if (code == PEOS_KEY_END_NORM) {
            sl_ui_move_caret(ui, id, ui->text_caret_pos, len, ui->shift_down);
            continue;
        }
        if (code == PEOS_KEY_ESC) {
            ui->focused_id = 0u;
            focused = 0;
            sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
            continue;
        }
        if (code == PEOS_KEY_ENTER) {
            ui->focused_id = 0u;
            focused = 0;
            sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
            continue;
        }
        if (ui->ctrl_down || ui->alt_down || ui->super_down) {
            continue;
        }

        char input[8];
        size_t input_len = sl_keyboard_translate_event(&events[i], ui->shift_down,
                                                       ui->caps_lock_on,
                                                       ui->altgr_down,
                                                       input, sizeof(input));
        if (input_len > 0u && sl_ui_selection_range(ui, id, NULL, NULL)) {
            if (sl_ui_text_delete_selection(ui, id, text, &len, &ui->text_caret_pos)) changed = 1u;
        }
        if (input_len > 0u && len + input_len < text_cap) {
            for (uint32_t j = len + 1u; j > ui->text_caret_pos; j--) {
                text[j + (uint32_t)input_len - 1u] = text[j - 1u];
            }
            for (uint32_t j = 0u; j < (uint32_t)input_len; j++) {
                text[ui->text_caret_pos + j] = input[j];
            }
            ui->text_caret_pos += (uint32_t)input_len;
            len += (uint32_t)input_len;
            sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
            changed = 1u;
        }
    }

    if (enabled && ui->focused_id == id) sl_ui_undo_record(ui, id, text, ui->text_caret_pos);
    if (enabled && ui->focused_id == id) sl_ui_field_line_note(ui, id, text);
    if (enabled && ui->focused_id == id) ui->field_focus_seen = id;   // the next click into it places the caret
    else if (ui->field_focus_seen == id) ui->field_focus_seen = 0u;

    sl_ui_control_state_t state = SL_UI_STATE_NORMAL;
    if (!enabled) state = SL_UI_STATE_DISABLED;
    else if (focused) state = SL_UI_STATE_FOCUSED;
    else if (hovered) state = SL_UI_STATE_HOVER;
    // Fields are sunk into the pearl; the focused one gets a neon underline.
    sl_ui_surface(ui, state == SL_UI_STATE_DISABLED ? SL_UI_SURF_FLAT : SL_UI_SURF_INSET, x, y, w, h,
                  sl_ui_pill_r(h, 12u));
    if (state == SL_UI_STATE_FOCUSED && w > 24u) {
        sl_ui_fill_tok(ui, x + 12u, y + h - 2u, w - 24u, 2u, SL_UI_COLOR_NEON);
    }

    // the text in the interface's face (phase 19, step 9): what fits in avail
    // pixels from the scroll, the caret kept in it
    sl_fld_t fd = sl_ui_fld(ui, id);
    uint32_t fh = sl_fld_h(ui, &fd);
    uint32_t avail = (w > 12u) ? (w - 12u) : 0u;
    if (avail >= 8u) {
        uint8_t caret_visible = (enabled && focused &&
                                 ((sl_frame_time_ns() / 500000000ull) & 1ull)) ? 1u : 0u;
        uint32_t input_caret_pos = (ui->text_caret_id == id) ? ui->text_caret_pos : len;
        if (input_caret_pos > len) input_caret_pos = len;
        ui->text_input_scroll_col = sl_ui_text_input_start(ui, text, len);
        if (focused) {
            if (input_caret_pos < ui->text_input_scroll_col) ui->text_input_scroll_col = input_caret_pos;
            while (sl_fld_w(ui, &fd, text, ui->text_input_scroll_col, input_caret_pos) + 2u > avail &&
                   ui->text_input_scroll_col < input_caret_pos) {
                ui->text_input_scroll_col = sl_ui_utf8_next_pos(text, ui->text_input_scroll_col, len);
            }
        }
        uint32_t start = focused ? ui->text_input_scroll_col : 0u;
        char draw_buf[192];
        uint32_t n = 0u;
        uint32_t pos = start;
        uint8_t secret = fd.secret;
        while (text[pos] && n + 5u < (uint32_t)sizeof(draw_buf)) {
            uint32_t next = sl_ui_utf8_next_pos(text, pos, len);
            if (sl_fld_w(ui, &fd, text, start, next) > avail) break;   // the next letter would not fit
            if (secret) {   // one asterisk per character
                draw_buf[n++] = '*';
                pos = next;
            }
            while (pos < next && n + 1u < (uint32_t)sizeof(draw_buf)) {
                draw_buf[n++] = text[pos++];
            }
        }
        uint32_t visible_end = pos;
        draw_buf[n] = '\0';
        uint32_t text_x = x + 6u;
        uint32_t text_y = sl_fld_center_y(ui, &fd, y, h);   // the line's top, its real ascent and descent
        {
            uint32_t sel_start = 0u, sel_end = 0u;
            if (sl_ui_selection_range(ui, id, &sel_start, &sel_end)) {
                uint32_t clip_start = (sel_start > start) ? sel_start : start;
                uint32_t clip_end = (sel_end < visible_end) ? sel_end : visible_end;
                if (clip_end > clip_start) {
                    uint32_t sx0 = sl_fld_w(ui, &fd, text, start, clip_start);
                    uint32_t sx1 = sl_fld_w(ui, &fd, text, start, clip_end);
                    if (sx1 > sx0) sl_ui_fill_selection(ui, text_x + sx0, text_y, sx1 - sx0, fh);
                }
            }
        }
        sl_fld_draw(ui, &fd, text_x, text_y, draw_buf,
                    enabled ? SL_UI_COLOR_TEXT_PRIMARY : SL_UI_COLOR_TEXT_DISABLED);
        if (len == 0u && !focused && ui->field_hint) {   // the app's hint in the empty field
            const char *hint = ui->field_hint(ui->field_menu_app_user, id);
            if (hint && hint[0])   // proportional: its capitals in the middle
                sl_ui_text_tok(ui, text_x, sl_ui_text_center_y(ui, y, h), hint, SL_UI_COLOR_TEXT_SECONDARY);
        }
        if (caret_visible) {
            uint32_t cpos = input_caret_pos < start ? start : input_caret_pos > visible_end ? visible_end : input_caret_pos;
            uint32_t caret_px = text_x + sl_fld_w(ui, &fd, text, start, cpos);
            uint32_t caret_max = text_x + avail;
            if (caret_px >= caret_max) caret_px = caret_max - 1u;
            sl_ui_fill_tok(ui, caret_px, text_y, 2u, fh, SL_UI_COLOR_NEON);
        }
    }
    return changed;
}

uint8_t sl_ui_text_area(sl_ui_ctx_t *ui, uint32_t id,
                        uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                        char *text, uint32_t text_cap,
                        const peos_input_event_t *events, uint8_t event_count) {
    return sl_ui_text_area_state(ui, id, x, y, w, h, text, text_cap, events, event_count, 1u);
}

static uint32_t sl_ui_text_line_start(const char *text, uint32_t pos) {
    while (pos > 0u && text[pos - 1u] != '\n') pos--;
    return pos;
}

static uint32_t sl_ui_text_line_end(const char *text, uint32_t start) {
    uint32_t i = start;
    while (text[i] && text[i] != '\n') i++;
    return i;
}

static uint32_t sl_ui_text_total_lines(const char *text) {
    uint32_t lines = 1u;
    for (uint32_t i = 0u; text[i]; i++) {
        if (text[i] == '\n') lines++;
    }
    return lines;
}

static uint32_t sl_ui_text_max_line_len(const char *text) {
    if (!text) return 0u;
    uint32_t max_len = 0u;
    uint32_t cur_len = 0u;
    uint32_t len = sl_ui_strlen(text);   // once: per character it made a long text quadratic
    for (uint32_t i = 0u;;) {
        char c = text[i];
        if (c == '\0' || c == '\n') {
            if (cur_len > max_len) max_len = cur_len;
            if (c == '\0') break;
            cur_len = 0u;
            i++;
            continue;
        }
        i = sl_ui_utf8_next_pos(text, i, len);
        cur_len++;
    }
    return max_len;
}

static uint32_t sl_ui_text_line_col_at(const char *text, uint32_t pos, uint32_t *col_out) {
    uint32_t line = 0u;
    uint32_t col = 0u;
    uint32_t len = sl_ui_strlen(text);
    for (uint32_t i = 0u; i < pos && text[i];) {
        if (text[i] == '\n') {
            line++;
            col = 0u;
            i++;
        } else {
            i = sl_ui_utf8_next_pos(text, i, len);
            col++;
        }
    }
    if (col_out) *col_out = col;
    return line;
}

static uint32_t sl_ui_text_pos_from_line_col(const char *text, uint32_t target_line, uint32_t target_col) {
    uint32_t line = 0u;
    uint32_t i = 0u;
    if (!text) return 0u;

    while (text[i] && line < target_line) {
        if (text[i] == '\n') line++;
        i++;
    }
    if (line < target_line) return i;

    uint32_t line_start = i;
    uint32_t line_end = sl_ui_text_line_end(text, line_start);
    uint32_t line_len = sl_ui_utf8_count_between(text, line_start, line_end);
    if (target_col > line_len) target_col = line_len;
    return sl_ui_utf8_advance_cols(text, line_start, line_end, target_col);
}

static uint32_t sl_ui_text_total_lines(const char *text);

// The flags the app gave this text area (SL_UI_TA_*), and the width of its
// column of line numbers (0 without): as many digits as the last line has,
// at least 3, and a cell on each side.
static uint32_t sl_ui_ta_flags(const sl_ui_ctx_t *ui, uint32_t id) {
    return ui->text_area_flags ? ui->text_area_flags(ui->field_menu_app_user, id) : 0u;
}

static uint32_t sl_ui_ta_gutter(const sl_ui_ctx_t *ui, uint32_t id, const char *text, uint32_t *digits_out) {
    if (!(sl_ui_ta_flags(ui, id) & SL_UI_TA_LINE_NUMBERS)) return 0u;
    uint32_t n = sl_ui_text_total_lines(text), d = 1u;
    while (n >= 10u) {
        n /= 10u;
        d++;
    }
    if (d < 3u) d = 3u;
    if (digits_out) *digits_out = d;
    return (d + 2u) * sl_ui_font_w(ui);
}

static uint32_t sl_ui_text_area_hit_pos(sl_ui_ctx_t *ui, uint32_t id,
                                        uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                        const char *text) {
    uint32_t content_x, content_y, content_w, content_h, fw, fh, vis_cols, vis_lines;
    uint32_t click_row = 0u, click_col = 0u, click_line;
    if (!ui || !text) return 0u;
    uint32_t gutter = sl_ui_ta_gutter(ui, id, text, NULL);
    content_x = x + 6u + gutter;
    content_y = y + 6u;
    content_w = (w > 12u + gutter) ? (w - 12u - gutter) : 0u;
    content_h = (h > 12u) ? (h - 12u) : 0u;
    sl_fld_t fd = sl_ui_fld(ui, id);
    fw = sl_ui_font_w(ui);
    fh = sl_fld_h(ui, &fd);
    vis_cols = content_w / fw;
    vis_lines = content_h / fh;
    if (vis_cols == 0u || vis_lines == 0u) return 0u;
    if (ui->cursor_y > content_y) click_row = (ui->cursor_y - content_y) / fh;
    if (click_row >= vis_lines) click_row = vis_lines - 1u;
    if (!fd.cells) {   // the letter nearest the click, from the line's scroll
        uint32_t ls = sl_ui_text_pos_from_line_col(text, ui->text_area_scroll_line + click_row, 0u);
        uint32_t le = sl_ui_text_line_end(text, ls);
        uint32_t sp = sl_ui_text_pos_from_line_col(text, ui->text_area_scroll_line + click_row, ui->text_area_scroll_col);
        if (sp > le) sp = le;
        uint32_t px = ui->cursor_x > content_x ? ui->cursor_x - content_x : 0u;
        if (px > content_w) px = content_w;
        return sl_fld_hit(ui, &fd, text, sp, le, px);
    }
    if (ui->cursor_x > content_x) click_col = (ui->cursor_x - content_x) / fw;
    if (click_col > vis_cols) click_col = vis_cols;
    click_col += ui->text_area_scroll_col;
    click_line = ui->text_area_scroll_line + click_row;
    return sl_ui_text_pos_from_line_col(text, click_line, click_col);
}

static void sl_ui_text_insert_bytes(char *text, uint32_t *len, uint32_t cap,
                                    uint32_t *caret, const char *bytes, uint32_t byte_len) {
    if (!text || !len || !caret || !bytes || byte_len == 0u || *len + byte_len >= cap) return;
    for (uint32_t i = *len + 1u; i > *caret; i--) {
        text[i + byte_len - 1u] = text[i - 1u];
    }
    for (uint32_t i = 0u; i < byte_len; i++) text[*caret + i] = bytes[i];
    *len += byte_len;
    *caret += byte_len;
}

static void sl_ui_text_insert_char(char *text, uint32_t *len, uint32_t cap, uint32_t *caret, char c) {
    sl_ui_text_insert_bytes(text, len, cap, caret, &c, 1u);
}

static uint8_t sl_ui_text_delete_range(char *text, uint32_t *len, uint32_t start, uint32_t end) {
    if (!text || !len || start >= end || end > *len) return 0u;
    uint32_t removed = end - start;
    for (uint32_t i = start; i + removed <= *len; i++) {
        text[i] = text[i + removed];
    }
    *len -= removed;
    return 1u;
}

static uint8_t sl_ui_text_delete_selection(sl_ui_ctx_t *ui, uint32_t id,
                                           char *text, uint32_t *len, uint32_t *caret) {
    uint32_t sel_start = 0u;
    uint32_t sel_end = 0u;
    if (!ui || !text || !len || !caret) return 0u;
    if (!sl_ui_selection_range(ui, id, &sel_start, &sel_end)) return 0u;
    if (!sl_ui_text_delete_range(text, len, sel_start, sel_end)) return 0u;
    *caret = sel_start;
    sl_ui_selection_collapse(ui, id, sel_start);
    return 1u;
}

static uint8_t sl_ui_text_apply_paste(sl_ui_ctx_t *ui, uint32_t id,
                                      char *text, uint32_t *len, uint32_t text_cap, uint32_t *caret) {
    uint32_t clip_len = 0u;
    if (!ui || !text || !len || !caret || text_cap < 2u) return 0u;
    if (sl_clipboard_kind() == SL_CLIPBOARD_IMAGE) {   // only text goes here
        sl_clipboard_notify_text_only(ui->ctx);
        return 0u;
    }
    const char *clip_text = sl_clipboard_current_text(&clip_len);
    return sl_ui_text_apply_bytes(ui, id, text, len, text_cap, caret, clip_text, clip_len);
}

// Bytes in at the caret, over the selection: a paste, or the dictation's text.
static uint8_t sl_ui_text_apply_bytes(sl_ui_ctx_t *ui, uint32_t id, char *text, uint32_t *len, uint32_t text_cap,
                                      uint32_t *caret, const char *clip_text, uint32_t clip_len) {
    uint32_t old_len = 0u;
    if (!ui || !text || !len || !caret || text_cap < 2u) return 0u;
    if (!clip_text || clip_len == 0u) return 0u;
    if (sl_ui_selection_range(ui, id, NULL, NULL)) {
        (void)sl_ui_text_delete_selection(ui, id, text, len, caret);
    }
    old_len = *len;
    sl_ui_text_insert_bytes(text, len, text_cap, caret, clip_text, clip_len);
    if (*len == old_len) return 0u;
    sl_ui_selection_collapse(ui, id, *caret);
    return 1u;
}

static void sl_ui_text_backspace(char *text, uint32_t *len, uint32_t *caret) {
    if (!text || !len || !caret || *caret == 0u || *len == 0u) return;
    uint32_t prev = sl_ui_utf8_prev_pos(text, *caret);
    uint32_t removed = *caret - prev;
    for (uint32_t i = prev; i + removed <= *len; i++) {
        text[i] = text[i + removed];
    }
    *caret = prev;
    *len -= removed;
}

uint8_t sl_ui_text_area_state(sl_ui_ctx_t *ui, uint32_t id,
                              uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                              char *text, uint32_t text_cap,
                              const peos_input_event_t *events, uint8_t event_count,
                              uint8_t enabled) {
    if (!ui || !ui->ctx || !text || text_cap < 2u || w < 24u || h < 24u) return 0u;

    if (ui->text_area_select_id == id && enabled) {   // the app selects (TEXT_SELECT): the keyboard here, it shown
        uint32_t l = sl_ui_strlen(text), a = ui->text_area_select_start, b = ui->text_area_select_end;
        if (a > l) a = l;
        if (b > l) b = l;
        ui->focused_id = id;
        ui->text_caret_id = id;
        ui->text_caret_pos = b;
        ui->text_select_id = id;
        ui->text_select_anchor_pos = a;
        ui->text_select_focus_pos = b;
        ui->text_area_scroll_owner = id;
        ui->text_area_select_id = 0u;
    }

    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    if (enabled && ui->mouse_pressed) {
        if (hovered) {
            ui->focused_id = id;
            ui->active_id = id;
        }
        else if (ui->focused_id == id) ui->focused_id = 0u;
    }
    if (enabled && ui->mouse_r_pressed && hovered) ui->focused_id = id;   // its menu: the field first
    if (!enabled && ui->focused_id == id) ui->focused_id = 0u;
    if (!enabled && ui->active_id == id) ui->active_id = 0u;
    int focused = (ui->focused_id == id);

    uint32_t len = sl_ui_strlen(text);
    if (len >= text_cap) {
        len = text_cap - 1u;
        text[len] = '\0';
    }

    if (focused && ui->text_caret_id != id) {
        ui->text_caret_id = id;
        ui->text_caret_pos = len;
        if (ui->text_area_scroll_owner != id) {   // the view of another field: start at the top
            ui->text_area_scroll_line = 0u;
            ui->text_area_scroll_col = 0u;
        }
        sl_ui_selection_collapse(ui, id, len);
    }
    if (ui->text_caret_id == id && ui->text_caret_pos > len) ui->text_caret_pos = len;
    if (ui->text_caret_id == id && ui->text_caret_pos > 0u &&
        sl_ui_utf8_is_cont(text[ui->text_caret_pos])) {
        ui->text_caret_pos = sl_ui_utf8_prev_pos(text, ui->text_caret_pos);
    }
    if (ui->text_select_id == id) {
        if (ui->text_select_anchor_pos > len) ui->text_select_anchor_pos = len;
        if (ui->text_select_focus_pos > len) ui->text_select_focus_pos = len;
    }

    uint8_t changed = 0u;
    uint8_t restored = 0u;
    if (enabled && focused) {
        sl_ui_undo_sync(ui, id, text, ui->text_caret_pos);
        uint32_t hit = (hovered && ui->mouse_r_pressed) ? sl_ui_text_area_hit_pos(ui, id, x, y, w, h, text) : ui->text_caret_pos;
        changed |= sl_ui_field_menu_pass(ui, id, hovered, hit, text, &len, text_cap, &restored);
    }
    (void)restored;
    if (enabled && focused) {
        if (ui->clipboard_cmds & SL_CLIP_CMD_COPY) {
            uint32_t sel_start = 0u, sel_end = 0u;
            int32_t fx = 0, fy = 0;
            if (sl_ui_selection_range(ui, id, &sel_start, &sel_end) &&
                sl_ui_clipboard_copy_selection(ui, id, text)) {
                sl_ui_text_area_copy_point(ui, id, x, y, text, &fx, &fy);
                sl_ui_clipboard_notify_copy_feedback(ui, text, sel_start, sel_end, fx, fy);
            }
            ui->clipboard_cmds &= ~SL_CLIP_CMD_COPY;
        }
        if (ui->clipboard_cmds & SL_CLIP_CMD_PASTE) {
            if (sl_ui_text_apply_paste(ui, id, text, &len, text_cap, &ui->text_caret_pos)) changed = g_ui_pasted = 1u;
            ui->clipboard_cmds &= ~SL_CLIP_CMD_PASTE;
        }
        if (ui->insert_len) {   // the dictation's text, as a paste
            if (sl_ui_text_apply_bytes(ui, id, text, &len, text_cap, &ui->text_caret_pos, ui->insert_text, ui->insert_len))
                changed = g_ui_pasted = 1u;
            ui->insert_len = 0u;
        }
    }
    for (uint8_t i = 0u; i < event_count; i++) {
        uint16_t code = sl_ui_norm_keycode(events[i].code);
        // The keypad writes in a field (its 4 is not the arrow left; Num Lock is on).
        if (code != PEOS_KEY_ENTER && sl_keyboard_code_is_keypad(events[i].code)) code = 0u;
        if (sl_keyboard_event_is_altgr(&events[i])) {
            ui->altgr_down = events[i].pressed ? 1u : 0u;
            continue;
        }
        if (code == PEOS_KEY_LSHIFT || code == PEOS_KEY_RSHIFT) {
            ui->shift_down = events[i].pressed ? 1u : 0u;
            continue;
        }
        if (code == PEOS_KEY_LCTRL) {
            ui->ctrl_down = events[i].pressed ? 1u : 0u;
            continue;
        }
        if (code == PEOS_KEY_LALT) {
            ui->alt_down = events[i].pressed ? 1u : 0u;
            continue;
        }
        if (code == PEOS_KEY_LSUPER_NORM || code == PEOS_KEY_RSUPER_NORM) {
            ui->super_down = events[i].pressed ? 1u : 0u;
            continue;
        }
        if (!enabled || !focused || !events[i].pressed) continue;
        if (ui->ctrl_down && code == PEOS_KEY_A) {
            ui->text_caret_pos = len;
            ui->text_select_id = id;
            ui->text_select_anchor_pos = 0u;
            ui->text_select_focus_pos = len;
            continue;
        }

        if (events[i].code == PEOS_KEY_DELETE) {   // Canc: the character at the right (E0 53: not the keypad's '.')
            if (sl_ui_text_delete_selection(ui, id, text, &len, &ui->text_caret_pos)) {
                changed = 1u;
            } else if (ui->text_caret_pos < len) {
                uint32_t next = sl_ui_utf8_next_pos(text, ui->text_caret_pos, len);
                uint32_t removed = next - ui->text_caret_pos;
                for (uint32_t j = ui->text_caret_pos; j + removed <= len; j++) {
                    text[j] = text[j + removed];
                }
                len -= removed;
                sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
                changed = 1u;
            }
            continue;
        }
        if (code == PEOS_KEY_BACKSPACE) {
            uint32_t old_len = len;
            if (!sl_ui_text_delete_selection(ui, id, text, &len, &ui->text_caret_pos)) {
                sl_ui_text_backspace(text, &len, &ui->text_caret_pos);
                if (len != old_len) sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
            }
            if (len != old_len) changed = 1u;
            continue;
        }
        if (code == PEOS_KEY_ESC) {
            ui->focused_id = 0u;
            focused = 0;
            sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
            continue;
        }
        if (code == PEOS_KEY_ENTER) {
            uint32_t old_len = len;
            if (sl_ui_selection_range(ui, id, NULL, NULL)) {
                if (sl_ui_text_delete_selection(ui, id, text, &len, &ui->text_caret_pos)) changed = 1u;
            }
            sl_ui_text_insert_char(text, &len, text_cap, &ui->text_caret_pos, '\n');
            if (len != old_len) {
                sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
                changed = 1u;
            }
            continue;
        }
        if (code == PEOS_KEY_LEFT_NORM) {
            uint32_t sel_start = 0u, sel_end = 0u;
            if (!ui->shift_down && sl_ui_selection_range(ui, id, &sel_start, &sel_end)) {
                sl_ui_move_caret(ui, id, ui->text_caret_pos, sel_start, 0u);
            } else {
                uint32_t old_pos = ui->text_caret_pos;
                uint32_t new_pos = old_pos;
                if (new_pos > 0u) new_pos = sl_ui_utf8_prev_pos(text, new_pos);
                sl_ui_move_caret(ui, id, old_pos, new_pos, ui->shift_down);
            }
            continue;
        }
        if (code == PEOS_KEY_RIGHT_NORM) {
            uint32_t sel_start = 0u, sel_end = 0u;
            if (!ui->shift_down && sl_ui_selection_range(ui, id, &sel_start, &sel_end)) {
                sl_ui_move_caret(ui, id, ui->text_caret_pos, sel_end, 0u);
            } else {
                uint32_t old_pos = ui->text_caret_pos;
                uint32_t new_pos = old_pos;
                if (new_pos < len) new_pos = sl_ui_utf8_next_pos(text, new_pos, len);
                sl_ui_move_caret(ui, id, old_pos, new_pos, ui->shift_down);
            }
            continue;
        }
        if (code == PEOS_KEY_UP_NORM || code == PEOS_KEY_DOWN_NORM) {
            uint32_t old_pos = ui->text_caret_pos;
            uint32_t new_pos = old_pos;
            uint32_t line_start = sl_ui_text_line_start(text, old_pos);
            uint32_t col = sl_ui_utf8_count_between(text, line_start, old_pos);
            if (code == PEOS_KEY_UP_NORM) {
                if (line_start > 0u) {
                    uint32_t prev_end = line_start - 1u;
                    uint32_t prev_start = sl_ui_text_line_start(text, prev_end);
                    uint32_t prev_len = sl_ui_utf8_count_between(text, prev_start, prev_end);
                    new_pos = sl_ui_utf8_advance_cols(text, prev_start, prev_end,
                                                      (col < prev_len) ? col : prev_len);
                }
            } else {
                uint32_t line_end = sl_ui_text_line_end(text, line_start);
                if (text[line_end] == '\n') {
                    uint32_t next_start = line_end + 1u;
                    uint32_t next_end = sl_ui_text_line_end(text, next_start);
                    uint32_t next_len = sl_ui_utf8_count_between(text, next_start, next_end);
                    new_pos = sl_ui_utf8_advance_cols(text, next_start, next_end,
                                                      (col < next_len) ? col : next_len);
                }
            }
            sl_ui_move_caret(ui, id, old_pos, new_pos, ui->shift_down);
            continue;
        }
        if (code == PEOS_KEY_TAB) {
            uint32_t old_len = len;
            if (sl_ui_selection_range(ui, id, NULL, NULL)) {
                if (sl_ui_text_delete_selection(ui, id, text, &len, &ui->text_caret_pos)) changed = 1u;
            }
            sl_ui_text_insert_char(text, &len, text_cap, &ui->text_caret_pos, '\t');
            if (len != old_len) {
                sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
                changed = 1u;
            }
            continue;
        }
        if (ui->ctrl_down || ui->alt_down || ui->super_down) {
            continue;
        }

        char input[8];
        size_t input_len = sl_keyboard_translate_event(&events[i], ui->shift_down,
                                                       ui->caps_lock_on,
                                                       ui->altgr_down,
                                                       input, sizeof(input));
        if (input_len > 0u) {
            uint32_t old_len = len;
            if (sl_ui_selection_range(ui, id, NULL, NULL)) {
                if (sl_ui_text_delete_selection(ui, id, text, &len, &ui->text_caret_pos)) changed = 1u;
            }
            sl_ui_text_insert_bytes(text, &len, text_cap, &ui->text_caret_pos,
                                    input, (uint32_t)input_len);
            if (len != old_len) {
                sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
                changed = 1u;
            }
        }
    }

    if (enabled && ui->focused_id == id) sl_ui_undo_record(ui, id, text, ui->text_caret_pos);
    if (enabled && ui->focused_id == id) sl_ui_field_line_note(ui, id, text);

    sl_ui_control_state_t state = SL_UI_STATE_NORMAL;
    if (!enabled) state = SL_UI_STATE_DISABLED;
    else if (focused) state = SL_UI_STATE_FOCUSED;
    else if (hovered) state = SL_UI_STATE_HOVER;
    sl_ui_surface(ui, state == SL_UI_STATE_DISABLED ? SL_UI_SURF_FLAT : SL_UI_SURF_INSET, x, y, w, h, 14u);

    uint32_t ta_flags = sl_ui_ta_flags(ui, id), digits = 0u;
    uint32_t gutter = sl_ui_ta_gutter(ui, id, text, &digits);
    uint32_t content_x = x + 6u + gutter;
    uint32_t content_y = y + 6u;
    uint32_t content_w = (w > 12u + gutter) ? (w - 12u - gutter) : 0u;
    uint32_t content_h = (h > 12u) ? (h - 12u) : 0u;
    // in the interface's face (phase 19, step 9), or the mono cells (SL_UI_TA_MONO)
    sl_fld_t fd = sl_ui_fld(ui, id);
    uint32_t fw = sl_ui_font_w(ui);
    uint32_t fh = sl_fld_h(ui, &fd);
    uint32_t cw = fw;   // a column's width: the cell, or a letter of the face (the wheel's steps)
    if (!fd.cells) {
        cw = sl_text_width(fd.f, "n");
        if (cw == 0u) cw = 1u;
    }
    uint32_t vis_cols = content_w / cw;
    uint32_t vis_lines = content_h / fh;
    if (vis_cols == 0u || vis_lines == 0u) return changed;
    if (gutter) {   // the column of the numbers, a hair darker than the well, a line at its edge
        const sl_ui_color_t *bd = sl_ui_theme_color(ui, SL_UI_COLOR_BORDER);
        sl_fill_rect_a(ui->ctx, x + 6u + gutter - fw / 2u, y + 8u, 1u, h > 16u ? h - 16u : h, bd->r, bd->g, bd->b, 160u);
    }

    if (ui->text_area_scroll_owner != id && (focused || hovered)) {   // the scroll was another field's
        ui->text_area_scroll_owner = id;
        ui->text_area_scroll_line = 0u;
        ui->text_area_scroll_col = 0u;
    }
    uint32_t total_lines = sl_ui_text_total_lines(text);
    uint32_t max_scroll = (total_lines > vis_lines) ? (total_lines - vis_lines) : 0u;
    if (ui->text_area_scroll_line > max_scroll) ui->text_area_scroll_line = max_scroll;
    uint32_t max_line_len = sl_ui_text_max_line_len(text);
    uint32_t max_scroll_col = (max_line_len > vis_cols) ? (max_line_len - vis_cols) : 0u;
    if (ui->text_area_scroll_col > max_scroll_col) ui->text_area_scroll_col = max_scroll_col;

    if (enabled && ui->mouse_pressed && hovered) {
        ui->text_caret_pos = sl_ui_text_area_hit_pos(ui, id, x, y, w, h, text);
        if (ui->text_caret_pos > len) ui->text_caret_pos = len;
        sl_ui_selection_collapse(ui, id, ui->text_caret_pos);
    }
    if (enabled && ui->active_id == id && ui->mouse_down) {
        uint32_t old_pos = ui->text_caret_pos;
        uint32_t new_pos = sl_ui_text_area_hit_pos(ui, id, x, y, w, h, text);
        if (new_pos > len) new_pos = len;
        sl_ui_move_caret(ui, id, old_pos, new_pos, 1u);
    }
    if (ui->mouse_released && ui->active_id == id) ui->active_id = 0u;

    // The wheel: up and down by lines, left and right by columns (a mouse
    // with a side wheel, a trackpad); Shift with the wheel goes sideways for
    // a mouse without one.
    if (enabled && hovered && !ui->wheel_consumed) {
        int32_t wy = ui->wheel_y, wx = ui->wheel_x;
        if (wy != 0 && ui->shift_down && wx == 0) { wx = -wy; wy = 0; }
        if (wy != 0 && max_scroll > 0u) {
            int64_t nv = (int64_t)ui->text_area_scroll_line - (int64_t)wy;
            if (nv < 0) nv = 0;
            if (nv > (int64_t)max_scroll) nv = (int64_t)max_scroll;
            ui->text_area_scroll_line = (uint32_t)nv;
            ui->wheel_consumed = 1u;
        }
        if (wx != 0 && max_scroll_col > 0u) {
            int64_t nv = (int64_t)ui->text_area_scroll_col + (int64_t)wx;
            if (nv < 0) nv = 0;
            if (nv > (int64_t)max_scroll_col) nv = (int64_t)max_scroll_col;
            ui->text_area_scroll_col = (uint32_t)nv;
            ui->wheel_consumed = 1u;
        }
    }

    uint32_t area_caret_pos = (ui->text_caret_id == id) ? ui->text_caret_pos : len;
    uint32_t caret_col = 0u;
    uint32_t caret_line = sl_ui_text_line_col_at(text, area_caret_pos, &caret_col);
    uint8_t caret_visible = (enabled && focused &&
                             (((sl_frame_time_ns() / 500000000ull) & 1ull) != 0ull)) ? 1u : 0u;
    // The view follows the caret when the caret moves (typing, arrows, a
    // click), not on every frame: otherwise the wheel would be pulled back
    // to the caret at once.
    if (focused && (changed || area_caret_pos != ui->text_area_caret_seen)) {
        if (caret_line < ui->text_area_scroll_line) ui->text_area_scroll_line = caret_line;
        if (caret_line >= ui->text_area_scroll_line + vis_lines) {
            ui->text_area_scroll_line = caret_line - vis_lines + 1u;
        }
        if (caret_col < ui->text_area_scroll_col) ui->text_area_scroll_col = caret_col;
        if (fd.cells) {
            if (caret_col >= ui->text_area_scroll_col + vis_cols) {
                ui->text_area_scroll_col = caret_col - vis_cols + 1u;
            }
        } else {   // the face: until the caret is inside, by the letters' widths
            while (ui->text_area_scroll_col < caret_col &&
                   sl_fld_w(ui, &fd, text,
                            sl_ui_text_pos_from_line_col(text, caret_line, ui->text_area_scroll_col),
                            area_caret_pos) + 2u > content_w) {
                ui->text_area_scroll_col++;
            }
        }
    }
    ui->text_area_caret_seen = area_caret_pos;
    // The marks (what a search found): the view goes to the current one when it changes.
    const uint32_t *marks = NULL;
    uint32_t nmarks = 0u, mark_cur = 0u;
    if (ui->text_area_marks) nmarks = ui->text_area_marks(ui->field_menu_app_user, id, &marks, &mark_cur);
    if (nmarks && mark_cur < nmarks && marks) {
        uint32_t ms = marks[2u * mark_cur];
        if (ms != ui->text_area_mark_seen) {
            uint32_t mcol = 0u, mline = sl_ui_text_line_col_at(text, ms > len ? len : ms, &mcol);
            if (mline < ui->text_area_scroll_line || mline >= ui->text_area_scroll_line + vis_lines)
                ui->text_area_scroll_line = mline > vis_lines / 2u ? mline - vis_lines / 2u : 0u;
            if (mcol < ui->text_area_scroll_col || mcol >= ui->text_area_scroll_col + vis_cols)
                ui->text_area_scroll_col = mcol > vis_cols / 2u ? mcol - vis_cols / 2u : 0u;
            if (ui->text_area_scroll_line > max_scroll) ui->text_area_scroll_line = max_scroll;
            ui->text_area_mark_seen = ms;
        }
    } else {
        ui->text_area_mark_seen = UINT32_MAX;
    }
    if (ui->text_area_scroll_col > max_scroll_col) ui->text_area_scroll_col = max_scroll_col;

    uint32_t line_idx = 0u;
    uint32_t start = 0u;
    while (line_idx < ui->text_area_scroll_line && text[start]) {
        if (text[start] == '\n') line_idx++;
        start++;
    }

    for (uint32_t row = 0u; row < vis_lines; row++) {
        uint32_t ly = content_y + (row * fh);
        if (!text[start] && !(line_idx == caret_line && caret_col == 0u)) {
            line_idx++;
            continue;
        }

        uint32_t end = sl_ui_text_line_end(text, start);
        char draw_buf[256];
        uint32_t dn = 0u;
        uint32_t i = start;
        uint32_t col = 0u;
        while (i < end && col < ui->text_area_scroll_col) {
            i = sl_ui_utf8_next_pos(text, i, end);
            col++;
        }
        uint32_t sp = i;   // where the line shows from
        while (i < end && dn + 5u < (uint32_t)sizeof(draw_buf) && col < ui->text_area_scroll_col + vis_cols * 4u) {
            uint32_t next = sl_ui_utf8_next_pos(text, i, end);
            if (fd.cells ? col >= ui->text_area_scroll_col + vis_cols : sl_fld_w(ui, &fd, text, sp, next) > content_w) break;
            if (text[i] == '\t') {
                draw_buf[dn++] = ' ';
            } else {
                while (i < next && dn + 1u < (uint32_t)sizeof(draw_buf)) {
                    draw_buf[dn++] = text[i++];
                }
            }
            i = next;
            col++;
        }

        draw_buf[dn] = '\0';

        if (gutter) {   // the line's number, right-aligned; the caret's line darker
            char num[12];
            uint32_t v = line_idx + 1u, k = 0u;
            char rev[12];
            while (v && k < sizeof(rev)) rev[k++] = (char)('0' + v % 10u), v /= 10u;
            for (uint32_t q = 0u; q < k; q++) num[q] = rev[k - 1u - q];
            num[k] = '\0';
            uint32_t nx = x + 6u + (digits > k ? digits - k : 0u) * fw;
            sl_ui_text_cells(ui, nx, ly, num, line_idx == caret_line && focused ? SL_UI_COLOR_TEXT_PRIMARY
                                                                                : SL_UI_COLOR_TEXT_SECONDARY);
        }
        if ((ta_flags & SL_UI_TA_CURRENT_LINE) && focused && line_idx == caret_line) {
            const sl_ui_color_t *nc = sl_ui_theme_color(ui, SL_UI_COLOR_NEON);
            sl_fill_rect_a(ui->ctx, content_x - 4u, ly, (fd.cells ? vis_cols * fw : content_w) + 4u, fh, nc->r, nc->g, nc->b, 30u);
        }
        for (uint32_t k = 0u; k < nmarks && marks; k++) {   // what was found: the current one stronger
            uint32_t ms = marks[2u * k], me = marks[2u * k + 1u];
            if (me <= start || ms >= end || me <= ms) continue;
            uint32_t a = ms > start ? ms : start, b = me < end ? me : end;
            if (!fd.cells) {   // in the face: from the line's scroll
                if (b <= sp) continue;
                uint32_t x0 = sl_fld_w(ui, &fd, text, sp, a > sp ? a : sp), x1 = sl_fld_w(ui, &fd, text, sp, b);
                if (x0 >= content_w) continue;
                if (x1 > content_w) x1 = content_w;
                const sl_ui_color_t *nc = sl_ui_theme_color(ui, SL_UI_COLOR_NEON);
                if (x1 > x0) sl_fill_rect_a(ui->ctx, content_x + x0, ly, x1 - x0, fh, nc->r, nc->g, nc->b, k == mark_cur ? 170u : 70u);
                continue;
            }
            uint32_t c0 = sl_ui_utf8_count_between(text, start, a), c1 = sl_ui_utf8_count_between(text, start, b);
            if (c1 <= ui->text_area_scroll_col) continue;
            c0 = c0 > ui->text_area_scroll_col ? c0 - ui->text_area_scroll_col : 0u;
            c1 -= ui->text_area_scroll_col;
            if (c0 >= vis_cols) continue;
            if (c1 > vis_cols) c1 = vis_cols;
            const sl_ui_color_t *nc = sl_ui_theme_color(ui, SL_UI_COLOR_NEON);
            sl_fill_rect_a(ui->ctx, content_x + c0 * fw, ly, (c1 - c0) * fw, fh, nc->r, nc->g, nc->b,
                           k == mark_cur ? 170u : 70u);
        }

        {
            uint32_t sel_start = 0u, sel_end = 0u;
            if (sl_ui_selection_range(ui, id, &sel_start, &sel_end)) {
                uint32_t clip_start = (sel_start > start) ? sel_start : start;
                uint32_t clip_end = (sel_end < end) ? sel_end : end;
                if (clip_end > clip_start && !fd.cells) {   // in the face: from the line's scroll
                    if (clip_end > sp) {
                        uint32_t x0 = sl_fld_w(ui, &fd, text, sp, clip_start > sp ? clip_start : sp);
                        uint32_t x1 = sl_fld_w(ui, &fd, text, sp, clip_end);
                        if (x1 > content_w) x1 = content_w;
                        if (x1 > x0) sl_ui_fill_selection(ui, content_x + x0, ly, x1 - x0, fh);
                    }
                } else if (clip_end > clip_start) {
                    uint32_t col0 = sl_ui_utf8_count_between(text, start, clip_start);
                    uint32_t col1 = sl_ui_utf8_count_between(text, start, clip_end);
                    if (col1 > col0) {
                        uint32_t draw_col0 = (col0 > ui->text_area_scroll_col) ? (col0 - ui->text_area_scroll_col) : 0u;
                        uint32_t draw_col1 = (col1 > ui->text_area_scroll_col) ? (col1 - ui->text_area_scroll_col) : 0u;
                        if (draw_col0 > vis_cols) draw_col0 = vis_cols;
                        if (draw_col1 > vis_cols) draw_col1 = vis_cols;
                        if (draw_col1 > draw_col0) {
                            sl_ui_fill_selection(ui, content_x + draw_col0 * fw, ly,
                                                 (draw_col1 - draw_col0) * fw, fh);
                        }
                    }
                }
            }
        }
        sl_fld_draw(ui, &fd, content_x, ly, draw_buf,
                    enabled ? SL_UI_COLOR_TEXT_PRIMARY : SL_UI_COLOR_TEXT_DISABLED);
        if (caret_visible && line_idx == caret_line) {
            uint32_t caret_x = 0u;
            if (caret_col > ui->text_area_scroll_col) {
                caret_x = caret_col - ui->text_area_scroll_col;
            }
            if (caret_x > vis_cols) caret_x = vis_cols;
            uint32_t caret_px = content_x + (caret_x * fw);
            uint32_t caret_max = content_x + (vis_cols * fw);
            if (!fd.cells) {   // in the face
                caret_px = content_x + sl_fld_w(ui, &fd, text, sp, area_caret_pos < sp ? sp : area_caret_pos);
                caret_max = content_x + content_w;
            }
            if (caret_px >= caret_max) caret_px = caret_max - 1u;
            sl_ui_fill_tok(ui, caret_px, ly, 2u, fh, SL_UI_COLOR_NEON);
        }

        if (text[end] == '\n') start = end + 1u;
        else start = end;
        line_idx++;
    }

    return changed;
}

int sl_ui_text_area_caret_row(const sl_ui_ctx_t *ui, uint32_t id,
                              uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                              const char *text, uint32_t typed, uint32_t erased,
                              uint32_t *row_y, uint32_t *row_h) {
    if (!ui || !ui->ctx || !text || !sl_ui_mono(ui) || w < 24u || h < 24u) return 0;   // cells of their own size
    sl_fld_t fd = sl_ui_fld(ui, id);
    if (!fd.cells) return 0;   // in the face (phase 19, step 9): no row of cells to redraw alone
    if (ui->focused_id != id || ui->text_caret_id != id || sl_ui_selection_range(ui, id, NULL, NULL)) return 0;
    // As sl_ui_text_area_state lays the field out.
    uint32_t fw = sl_ui_font_w(ui), fh = sl_ui_font_h(ui);
    uint32_t vis_cols = (w - 12u) / fw, vis_lines = (h - 12u) / fh;
    uint32_t len = sl_ui_strlen(text);
    uint32_t pos = ui->text_caret_pos > len ? len : ui->text_caret_pos;
    uint32_t col = 0u;
    uint32_t line = sl_ui_text_line_col_at(text, pos, &col);
    if (ui->text_area_scroll_col != 0u || line < ui->text_area_scroll_line ||
        line >= ui->text_area_scroll_line + vis_lines) {
        return 0;
    }
    if (erased > col || col + typed + 1u >= vis_cols) return 0;   // lines joined, or scrolled sideways
    *row_y = y + 6u + (line - ui->text_area_scroll_line) * fh;
    *row_h = fh;
    return 1;
}

uint8_t sl_ui_scroll_v(sl_ui_ctx_t *ui, uint32_t id,
                       uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                       uint32_t content_h, uint32_t *offset,
                       uint32_t hit_x, uint32_t hit_y, uint32_t hit_w, uint32_t hit_h) {
    return sl_ui_scroll_v_state(ui, id, x, y, w, h, content_h, offset, hit_x, hit_y, hit_w, hit_h, 1u);
}

uint8_t sl_ui_scroll_v_state(sl_ui_ctx_t *ui, uint32_t id,
                             uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                             uint32_t content_h, uint32_t *offset,
                             uint32_t hit_x, uint32_t hit_y, uint32_t hit_w, uint32_t hit_h,
                             uint8_t enabled) {
    if (!ui || !ui->ctx || !offset || w < 8u || h < 20u) return 0u;

    uint32_t max_off = 0u;
    if (content_h > h) max_off = content_h - h;
    if (*offset > max_off) *offset = max_off;

    uint32_t track_x = x + 2u;
    uint32_t track_y = y + 2u;
    uint32_t track_w = (w > 4u) ? (w - 4u) : w;
    uint32_t track_h = (h > 4u) ? (h - 4u) : h;
    if (track_w == 0u || track_h < 8u) return 0u;

    uint32_t knob_h = track_h;
    if (content_h > h && content_h > 0u) {
        knob_h = (uint32_t)(((uint64_t)track_h * (uint64_t)h) / (uint64_t)content_h);
        if (knob_h < 12u) knob_h = 12u;
        if (knob_h > track_h) knob_h = track_h;
    }
    uint32_t travel = (track_h > knob_h) ? (track_h - knob_h) : 0u;
    uint32_t knob_y = track_y;
    if (travel > 0u && max_off > 0u) {
        knob_y = track_y + (uint32_t)(((uint64_t)(*offset) * (uint64_t)travel) / (uint64_t)max_off);
    }

    if (hit_w == 0u || hit_h == 0u) {
        hit_x = x;
        hit_y = y;
        hit_w = w;
        hit_h = h;
    }

    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, hit_x, hit_y, hit_w, hit_h);
    int bar_hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    int knob_hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, track_x, knob_y, track_w, knob_h);
    if (enabled && bar_hovered && ui->mouse_pressed) {
        ui->active_id = id;
        if (!knob_hovered && travel > 0u && max_off > 0u) {
            uint32_t cy = ui->cursor_y;
            if (cy < track_y) cy = track_y;
            if (cy > track_y + track_h) cy = track_y + track_h;
            uint32_t knob_pos = (cy > (track_y + (knob_h / 2u))) ? (cy - track_y - (knob_h / 2u)) : 0u;
            if (knob_pos > travel) knob_pos = travel;
            *offset = (uint32_t)(((uint64_t)knob_pos * (uint64_t)max_off) / (uint64_t)travel);
        }
    }

    uint8_t changed = 0u;
    if (enabled && hovered && !ui->wheel_consumed && max_off > 0u) {
        int32_t wheel = (ui->wheel_y != 0) ? ui->wheel_y : ui->wheel_x;
        if (wheel != 0) {
            int32_t step = (int32_t)(h / 5u);
            if (step < 12) step = 12;
            if (step > 64) step = 64;

            int64_t nv = (int64_t)(*offset) - ((int64_t)wheel * (int64_t)step);
            if (nv < 0) nv = 0;
            if (nv > (int64_t)max_off) nv = (int64_t)max_off;
            if ((uint32_t)nv != *offset) {
                *offset = (uint32_t)nv;
                changed = 1u;
            }
            ui->wheel_consumed = 1u;
        }
    }

    if (enabled && ui->active_id == id && ui->mouse_down && travel > 0u && max_off > 0u) {
        uint32_t cy = ui->cursor_y;
        if (cy < track_y) cy = track_y;
        if (cy > track_y + track_h) cy = track_y + track_h;
        uint32_t knob_pos = (cy > (track_y + (knob_h / 2u))) ? (cy - track_y - (knob_h / 2u)) : 0u;
        if (knob_pos > travel) knob_pos = travel;
        uint32_t nv = (uint32_t)(((uint64_t)knob_pos * (uint64_t)max_off) / (uint64_t)travel);
        if (nv != *offset) {
            *offset = nv;
            changed = 1u;
        }
    }
    if (ui->mouse_released && ui->active_id == id) ui->active_id = 0u;

    (void)bar_hovered;
    // A thin inset track with a night thumb, lit under the mouse.
    sl_ui_surface(ui, SL_UI_SURF_INSET, track_x, track_y, track_w, track_h, track_w / 2u);
    sl_ui_surf_kind_t knob_k = SL_UI_SURF_NIGHT;
    if (!enabled) knob_k = SL_UI_SURF_FLAT;
    else if ((ui->active_id == id && ui->mouse_down) || knob_hovered) knob_k = SL_UI_SURF_NIGHT_GLOW;
    sl_ui_surface(ui, knob_k, track_x, knob_y, track_w, knob_h, track_w / 2u);
    if (!enabled && ui->active_id == id) ui->active_id = 0u;
    return changed;
}

void sl_ui_image_rgba(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                      const uint8_t *rgba, uint32_t src_w, uint32_t src_h, uint32_t src_stride) {
    if (!ui || !ui->ctx || !rgba || w == 0u || h == 0u || src_w == 0u || src_h == 0u) return;
    sl_blit_rgba_stretch(ui->ctx, x, y, w, h, rgba, src_w, src_h, src_stride);
}

void sl_ui_image(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                 const sl_image_t *image) {
    if (!ui || !ui->ctx || !image || !image->data || w == 0u || h == 0u) return;
    sl_blit_image_stretch(ui->ctx, x, y, w, h, image);
}

void sl_ui_rect(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                sl_ui_color_token_t token) {
    if (!ui || !ui->ctx || w == 0u || h == 0u) return;
    sl_ui_fill_tok(ui, x, y, w, h, token);
}

void sl_ui_rect_a(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                  sl_ui_color_token_t token, uint8_t a) {
    if (!ui || !ui->ctx || w == 0u || h == 0u) return;
    const sl_ui_color_t *c = sl_ui_theme_color(ui, token);
    uint32_t aa = ((uint32_t)c->a * (uint32_t)a) / 255u;
    sl_fill_rect_a(ui->ctx, x, y, w, h, c->r, c->g, c->b, (uint8_t)aa);
}

void sl_ui_rect_rgb(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                    uint8_t r, uint8_t g, uint8_t b) {
    if (!ui || !ui->ctx || w == 0u || h == 0u) return;
    sl_fill_rect(ui->ctx, x, y, w, h, r, g, b);
}

void sl_ui_rect_a_rgb(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (!ui || !ui->ctx || w == 0u || h == 0u) return;
    sl_fill_rect_a(ui->ctx, x, y, w, h, r, g, b, a);
}

void sl_ui_separator(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w) {
    if (!ui || !ui->ctx || w == 0u) return;
    // Engraved: a shadow line over a light one.
    sl_ui_fill_tok(ui, x, y, w, 1u, SL_UI_COLOR_BORDER);
    sl_ui_fill_tok(ui, x, y + 1u, w, 1u, SL_UI_COLOR_SHADOW_LIGHT);
}

uint8_t sl_ui_list_item(sl_ui_ctx_t *ui, uint32_t id,
                        uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                        const char *title, const char *subtitle, uint8_t enabled) {
    if (!title) title = "";
    if (!subtitle) subtitle = "";
    if (!ui || !ui->ctx || w < 16u || h < 16u) return 0u;

    int hovered = sl_ui_point_in_rect(ui->cursor_x, ui->cursor_y, x, y, w, h);
    if (enabled && hovered && ui->mouse_pressed) ui->active_id = id;
    int active = (ui->active_id == id);

    uint8_t changed = 0u;
    if (enabled && ui->mouse_released && active) {
        ui->active_id = 0u;
        if (hovered) changed = 1u;
    }

    sl_ui_control_state_t state = SL_UI_STATE_NORMAL;
    if (!enabled) state = SL_UI_STATE_DISABLED;
    else if (active && ui->mouse_down) state = SL_UI_STATE_ACTIVE;
    else if (hovered) state = SL_UI_STATE_HOVER;
    // Rows sit on the pearl; under the mouse or pressed they sink.
    if (state == SL_UI_STATE_HOVER || state == SL_UI_STATE_ACTIVE) {
        sl_ui_surface(ui, SL_UI_SURF_INSET, x, y, w, h, sl_ui_pill_r(h, 14u));
    }

    const slsk_font_t *face = sl_ui_face(ui);
    uint32_t fh = face ? sl_ui_cap(face) + 5u : sl_ui_font_h(ui);
    uint32_t title_y = subtitle[0] ? sl_ui_text_center_y(ui, y, h > fh ? h - fh : h) : sl_ui_text_center_y(ui, y, h);
    sl_ui_text_tok(ui, x + 14u, title_y, title,
                   enabled ? SL_UI_COLOR_TEXT_PRIMARY : SL_UI_COLOR_TEXT_DISABLED);
    if (subtitle[0]) {
        uint32_t sub_y = title_y + fh;
        sl_ui_text_tok(ui, x + 14u, sub_y, subtitle,
                       enabled ? SL_UI_COLOR_TEXT_SECONDARY : SL_UI_COLOR_TEXT_DISABLED);
    }
    // The arrow says "opens something": not on a row whose text the app
    // draws itself (no title: a file in a list, columns of its own).
    if (title[0])
        sl_ui_text_tok(ui, x + w - 18u, sl_ui_text_center_y(ui, y, h), ">",
                       enabled ? SL_UI_COLOR_TEXT_SECONDARY : SL_UI_COLOR_TEXT_DISABLED);

    if (!enabled && active) ui->active_id = 0u;
    return changed;
}

void sl_ui_stack_begin(sl_ui_stack_t *stack,
                       uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                       sl_ui_stack_axis_t axis, uint32_t spacing) {
    if (!stack) return;
    stack->x = x;
    stack->y = y;
    stack->w = w;
    stack->h = h;
    stack->spacing = spacing;
    stack->cursor = 0u;
    stack->axis = axis;
}

uint8_t sl_ui_stack_next(sl_ui_stack_t *stack, uint32_t primary_size,
                         uint32_t *out_x, uint32_t *out_y,
                         uint32_t *out_w, uint32_t *out_h) {
    if (!stack || !out_x || !out_y || !out_w || !out_h || primary_size == 0u) return 0u;

    if (stack->axis == SL_UI_STACK_VERTICAL) {
        if (stack->cursor > stack->h) return 0u;
        if (primary_size > (stack->h - stack->cursor)) return 0u;

        *out_x = stack->x;
        *out_y = stack->y + stack->cursor;
        *out_w = stack->w;
        *out_h = primary_size;
    } else {
        if (stack->cursor > stack->w) return 0u;
        if (primary_size > (stack->w - stack->cursor)) return 0u;

        *out_x = stack->x + stack->cursor;
        *out_y = stack->y;
        *out_w = primary_size;
        *out_h = stack->h;
    }

    uint32_t next_cursor = stack->cursor + primary_size;
    if (next_cursor < stack->cursor) return 0u;
    if (stack->spacing > 0u) {
        if (next_cursor > 0xFFFFFFFFu - stack->spacing) return 0u;
        next_cursor += stack->spacing;
    }
    stack->cursor = next_cursor;
    return 1u;
}

void sl_ui_grid_begin(sl_ui_grid_t *grid,
                      uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                      uint32_t cols, uint32_t rows,
                      uint32_t gap_x, uint32_t gap_y) {
    if (!grid) return;
    grid->x = x;
    grid->y = y;
    grid->w = w;
    grid->h = h;
    grid->cols = cols;
    grid->rows = rows;
    grid->gap_x = gap_x;
    grid->gap_y = gap_y;
    grid->cursor = 0u;
}

static uint8_t sl_ui_grid_metrics(const sl_ui_grid_t *grid,
                                  uint32_t *cell_w, uint32_t *cell_h) {
    if (!grid || !cell_w || !cell_h || grid->cols == 0u || grid->rows == 0u) return 0u;

    uint64_t gaps_x = (uint64_t)(grid->cols - 1u) * (uint64_t)grid->gap_x;
    uint64_t gaps_y = (uint64_t)(grid->rows - 1u) * (uint64_t)grid->gap_y;
    if (gaps_x >= (uint64_t)grid->w || gaps_y >= (uint64_t)grid->h) return 0u;

    *cell_w = (uint32_t)(((uint64_t)grid->w - gaps_x) / (uint64_t)grid->cols);
    *cell_h = (uint32_t)(((uint64_t)grid->h - gaps_y) / (uint64_t)grid->rows);
    return (*cell_w > 0u && *cell_h > 0u) ? 1u : 0u;
}

uint8_t sl_ui_grid_cell(const sl_ui_grid_t *grid, uint32_t col, uint32_t row,
                        uint32_t *out_x, uint32_t *out_y,
                        uint32_t *out_w, uint32_t *out_h) {
    if (!grid || !out_x || !out_y || !out_w || !out_h) return 0u;
    if (col >= grid->cols || row >= grid->rows) return 0u;

    uint32_t cell_w = 0u;
    uint32_t cell_h = 0u;
    if (!sl_ui_grid_metrics(grid, &cell_w, &cell_h)) return 0u;

    uint64_t step_x = (uint64_t)cell_w + (uint64_t)grid->gap_x;
    uint64_t step_y = (uint64_t)cell_h + (uint64_t)grid->gap_y;
    uint64_t px = (uint64_t)grid->x + ((uint64_t)col * step_x);
    uint64_t py = (uint64_t)grid->y + ((uint64_t)row * step_y);
    if (px > 0xFFFFFFFFu || py > 0xFFFFFFFFu) return 0u;

    *out_x = (uint32_t)px;
    *out_y = (uint32_t)py;
    *out_w = cell_w;
    *out_h = cell_h;
    return 1u;
}

uint8_t sl_ui_grid_next(sl_ui_grid_t *grid,
                        uint32_t *out_x, uint32_t *out_y,
                        uint32_t *out_w, uint32_t *out_h) {
    if (!grid || !out_x || !out_y || !out_w || !out_h) return 0u;
    if (grid->cols == 0u || grid->rows == 0u) return 0u;

    uint64_t total = (uint64_t)grid->cols * (uint64_t)grid->rows;
    if ((uint64_t)grid->cursor >= total) return 0u;

    uint32_t col = grid->cursor % grid->cols;
    uint32_t row = grid->cursor / grid->cols;
    if (!sl_ui_grid_cell(grid, col, row, out_x, out_y, out_w, out_h)) return 0u;

    grid->cursor++;
    return 1u;
}

// ------------------------------------------------- what the apps draw freely

void sl_ui_soft_surface(sl_ui_ctx_t *ui, uint32_t kind, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t r) {
    if (!ui || kind > SL_UI_SURF_DARK) return;
    // past the 13 kinds, SLUI SDK 1.0.31's menu panel and a group in it:
    // the skin's control-panel and control-panel-well too (phase 10)
    sl_ui_surface(ui, (sl_ui_surf_kind_t)kind, x, y, w, h, r);
}

void sl_ui_set_label_face(sl_ui_ctx_t *ui, const char *name) {
    if (!ui) return;
    ui->label_face = NULL;
    if (!name || !name[0] || !ui->ctx || !ui->ctx->skin_loaded) return;
    const slsk_entry_t *e = sl_skin_find(&ui->ctx->skin, name);
    ui->label_face = e ? sl_skin_font(&ui->ctx->skin, e) : NULL;
}

uint32_t sl_ui_label_width(sl_ui_ctx_t *ui, const char *text) {
    if (!ui || !text) return 0u;
    const slsk_font_t *f = ui->label_face ? ui->label_face : sl_ui_face(ui);
    return f ? sl_text_width(f, text) : sl_text_measure_width_px(text, ui->font_px);
}

void sl_ui_label_box(sl_ui_ctx_t *ui, const char *text, uint32_t *w, int32_t *top, uint32_t *h) {
    *w = 0u;
    *top = 0;
    *h = 0u;
    if (!ui || !text) return;
    *w = sl_ui_label_width(ui, text);
    const slsk_font_t *f = ui->label_face ? ui->label_face : sl_ui_face(ui);
    if (f) {   // the baseline at y + cap (sl_ui_label_rgb)
        *top = (int32_t)sl_ui_cap(f) - f->ascent;
        *h = (uint32_t)(f->ascent + f->descent);
    } else {
        *h = sl_text_cell_h_px(ui->font_px);
    }
}

// sin and cos of a (radians, 0..2pi) for the ring's round ends: a short
// series around the nearest quarter turn is plenty for a few pixels.
static void sl_ui_sincos(float a, float *s, float *c) {
    const float q = 1.5707963f;
    int k = (int)(a / q + 0.5f);
    float x = a - (float)k * q, x2 = x * x;
    float sx = x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f)));
    float cx = 1.0f - x2 / 2.0f * (1.0f - x2 / 12.0f * (1.0f - x2 / 30.0f));
    switch (k & 3) {
    case 0: *s = sx; *c = cx; break;
    case 1: *s = cx; *c = -sx; break;
    case 2: *s = -sx; *c = -cx; break;
    default: *s = -cx; *c = sx; break;
    }
}

// A ring of outer diameter size and width thick: the track all round, the
// fill clockwise from the top to permille, with round ends. 4x4 samples a
// pixel, in quarters of a pixel, all in integers but the end's position.
void sl_ui_ring(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t size, uint32_t thick, uint32_t permille,
                const uint8_t track[3], const uint8_t fill[3]) {
    if (ui) sl_ui_ctx_ring(ui->ctx, x, y, size, thick, permille, track, fill);
}

void sl_ui_ctx_ring(sl_ctx_t *ctx, uint32_t x, uint32_t y, uint32_t size, uint32_t thick, uint32_t permille,
                    const uint8_t track[3], const uint8_t fill[3]) {
    if (!ctx || size < 4u || size > 512u || thick == 0u || thick * 2u > size) return;
    if (permille > 1000u) permille = 1000u;
    int64_t c4 = (int64_t)size * 2;                       // the centre, in quarter pixels
    int64_t ro = (int64_t)size * 2, ri = ro - (int64_t)thick * 4;
    int64_t rm = (ro + ri) / 2, half = (int64_t)thick * 2;   // mid radius, half the width
    float sa = 0.0f, ca = 1.0f;
    sl_ui_sincos((float)permille / 1000.0f * 6.2831853f, &sa, &ca);
    int64_t ex = (int64_t)(sa * 4096.0f), ey = (int64_t)(-ca * 4096.0f);   // where the fill ends
    int64_t cap_x = c4 + (int64_t)(sa * (float)rm), cap_y = c4 - (int64_t)(ca * (float)rm);
    uint8_t cov_t[512], cov_f[512];
    for (uint32_t py = 0u; py < size; py++) {
        uint8_t any = 0u;
        for (uint32_t px = 0u; px < size; px++) {
            uint32_t nt = 0u, nf = 0u;
            for (int sy = 0; sy < 4; sy++) {
                int64_t qy = (int64_t)py * 4 + sy - c4;
                for (int sx = 0; sx < 4; sx++) {
                    int64_t qx = (int64_t)px * 4 + sx - c4;
                    int64_t d2 = qx * 2 + 1, e2 = qy * 2 + 1;   // sample centres, in eighths
                    int64_t r2 = d2 * d2 + e2 * e2;
                    uint8_t on_ring = r2 <= 4 * ro * ro && r2 >= 4 * ri * ri;
                    uint8_t filled = 0u;
                    if (permille > 0u) {
                        if (permille >= 1000u) filled = on_ring;
                        else if (on_ring) {
                            uint8_t right = d2 > 0;                       // the first half turn
                            int64_t cross = d2 * ey - e2 * ex;            // > 0: the end is clockwise from it
                            filled = permille <= 500u ? (right && cross > 0) : (right || cross > 0);
                        }
                        // the round ends: the start at the top, and where the fill stops
                        int64_t tx = d2, ty = e2 + 2 * rm;               // from the top end's centre
                        int64_t ux = d2 - 2 * (cap_x - c4), uy = e2 - 2 * (cap_y - c4);
                        if (tx * tx + ty * ty <= 4 * half * half || ux * ux + uy * uy <= 4 * half * half) filled = 1u;
                    }
                    if (filled) nf++;
                    else if (on_ring) nt++;
                }
            }
            cov_t[px] = (uint8_t)((nt + nf) * 255u / 16u);
            cov_f[px] = (uint8_t)(nf * 255u / 16u);
            any |= (uint8_t)(nt | nf);
        }
        if (!any) continue;
        sl_blend_coverage_row(ctx, (int32_t)x, (int32_t)(y + py), cov_t, size, track[0], track[1], track[2]);
        if (permille > 0u) sl_blend_coverage_row(ctx, (int32_t)x, (int32_t)(y + py), cov_f, size, fill[0], fill[1], fill[2]);
    }
}

// A graph: values 0..1000 spread over the width, the area under them in
// fill (with its alpha), and a line about 2.5 px wide on top.
void sl_ui_graph(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                 const uint16_t *values, uint32_t count, const uint8_t line[3], const uint8_t fill[4]) {
    if (!ui || !ui->ctx || !values || count < 2u || w < 2u || h < 4u) return;
    if (w > ui->ctx->fb.width || h > ui->ctx->fb.height) return;   // an app's arithmetic gone wrong
    // y of the line at column px, in 1/256 of a pixel
    #define SL_GRAPH_Y(px) ({ \
        uint64_t pos_ = (uint64_t)(px) * (count - 1u) * 256u / (w - 1u); \
        uint32_t i_ = (uint32_t)(pos_ >> 8), f_ = (uint32_t)(pos_ & 255u); \
        uint32_t a_ = values[i_] > 1000u ? 1000u : values[i_]; \
        uint32_t b_ = i_ + 1u < count ? (values[i_ + 1u] > 1000u ? 1000u : values[i_ + 1u]) : a_; \
        uint32_t v_ = (a_ * (256u - f_) + b_ * f_) >> 8; \
        (int64_t)(h - 2u) * 256 - (int64_t)v_ * (h - 4u) * 256 / 1000; })
    for (uint32_t px = 0u; px < w; px++) {
        int64_t y0 = SL_GRAPH_Y(px);
        int64_t y1 = SL_GRAPH_Y(px + 1u < w ? px + 1u : px);
        int64_t top = y0 < y1 ? y0 : y1, bot = y0 < y1 ? y1 : y0;
        int64_t ft = y0 >> 8;
        if (ft < (int64_t)h) sl_fill_rect_a(ui->ctx, x + px, y + (uint32_t)ft, 1u, h - (uint32_t)ft, fill[0], fill[1], fill[2], fill[3]);
        // the line: from top - 1.25 px to bot + 1.25 px, its ends anti-aliased
        int64_t lt = top - 320, lb = bot + 320;
        if (lt < 0) lt = 0;
        int64_t r0 = lt >> 8, r1 = lb >> 8;
        for (int64_t ry = r0; ry <= r1 && ry < (int64_t)h; ry++) {
            int64_t a = ry * 256 > lt ? ry * 256 : lt, b = (ry + 1) * 256 < lb ? (ry + 1) * 256 : lb;
            if (b <= a) continue;
            uint32_t alpha = (uint32_t)((b - a) * 255 / 256);
            if (alpha >= 250u) sl_fill_rect(ui->ctx, x + px, y + (uint32_t)ry, 1u, 1u, line[0], line[1], line[2]);
            else sl_fill_rect_a(ui->ctx, x + px, y + (uint32_t)ry, 1u, 1u, line[0], line[1], line[2], (uint8_t)alpha);
        }
    }
    #undef SL_GRAPH_Y
}
