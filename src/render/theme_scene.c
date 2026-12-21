// A theme seen at its real size: see theme_scene.h. What Starlight draws
// (window.c, starlight_windows.c's dock, desktop.c's bar, ui_sdk.c's controls,
// context_menu_renderer.c), the same pieces and rules, at fixed places.
#include "render/theme_scene.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "render/blit.h"
#include "render/surface.h"
#include "render/win_bar.h"

typedef struct {
    sl_target_t t;
    const sl_skin_t *skin;          // the system's (the theme's lies over it)
    const sl_ctl_color_t *pal;
    int night;
    int32_t radius;                 // the controls' own corners ("controls radius"), or -1
} scene_t;

// ---- pieces, surfaces, text -------------------------------------------------------------------

static const slsk_entry_t *piece(const scene_t *s, const char *day, const char *night) {
    const slsk_entry_t *e = s->night && night ? sl_skin_find(s->skin, night) : NULL;
    return e ? e : sl_skin_find(s->skin, day);
}

static int is_sprite(const slsk_entry_t *e) {
    return e && (e->kind == SLSK_KIND_OPAQUE || e->kind == SLSK_KIND_PREMUL);
}

// A piece in the box x, y, w, h (its shadow's margins around it).
static void sprite(const scene_t *s, const slsk_entry_t *e, int32_t x, int32_t y, uint32_t w, uint32_t h) {
    if (!is_sprite(e)) return;
    sl_blit_sprite(&s->t, e, sl_skin_data(s->skin, e), x - e->pad_l, y - e->pad_t, w + e->pad_l + e->pad_r,
                   h + e->pad_t + e->pad_b);
}

static void mask(const scene_t *s, const slsk_entry_t *e, int32_t cx, int32_t cy, const sl_ctl_color_t *c) {
    if (!e || e->kind != SLSK_KIND_MASK) return;
    sl_blit_mask(&s->t, sl_skin_data(s->skin, e), e->width, e->height, e->width, cx - (int32_t)e->width / 2,
                 cy - (int32_t)e->height / 2, c->r, c->g, c->b, 255u);
}

static void surf_style(const scene_t *s, const sl_surf_style_t *st, int32_t x, int32_t y, uint32_t w, uint32_t h,
                       uint32_t r) {
    sl_surf_t out;
    if (!w || !h || !sl_surf_render(st, w, h, r, &out)) return;
    slsk_entry_t e;
    memset(&e, 0, sizeof(e));
    e.kind = SLSK_KIND_PREMUL;
    e.width = (uint16_t)out.w;
    e.height = (uint16_t)out.h;
    sl_blit_sprite(&s->t, &e, out.px, x - (int32_t)out.pad_l, y - (int32_t)out.pad_t, out.w, out.h);
    sl_surf_free(&out);
}

// The control of kind ("raised", "inset", "night"...): the skin's picture
// ("ctl-KIND-a") in nine slices, else its "control KIND" line with the
// theme's colours, else a plain fill; the night's own first. As ui_sdk.c.
static int control_line(const scene_t *s, const char *kind, sl_surf_style_t *st) {
    char name[SLSK_NAME_MAX];
    const slsk_entry_t *e = NULL;
    if (s->night) {
        snprintf(name, sizeof(name), SLSK_CONTROL_PREFIX "%s-n", kind);
        e = sl_skin_find(s->skin, name);
    }
    if (!e) {
        snprintf(name, sizeof(name), SLSK_CONTROL_PREFIX "%s", kind);
        e = sl_skin_find(s->skin, name);
    }
    if (!e || e->kind != SLSK_KIND_CONTROL || e->size != sizeof(slsk_control_t)) return 0;
    slsk_control_t c;
    memcpy(&c, sl_skin_data(s->skin, e), sizeof(c));
    sl_ctl_style(&c, s->pal, st);
    return 1;
}

static void control(const scene_t *s, const char *kind, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t r) {
    char name[SLSK_NAME_MAX];
    const slsk_entry_t *pic = NULL;
    if (s->night) {
        snprintf(name, sizeof(name), "ctl-%s-n-a", kind);
        pic = sl_skin_find(s->skin, name);
    }
    if (!is_sprite(pic)) {
        snprintf(name, sizeof(name), "ctl-%s-a", kind);
        pic = sl_skin_find(s->skin, name);
    }
    if (is_sprite(pic)) {
        sprite(s, pic, x, y, w, h);
        return;
    }
    if (s->radius >= 0) {
        uint32_t m = (w < h ? w : h) / 2u;
        r = (uint32_t)s->radius < m ? (uint32_t)s->radius : m;
    }
    sl_surf_style_t st;
    if (!control_line(s, kind, &st)) {   // no skin line: a fill of the control's colour
        memset(&st, 0, sizeof(st));
        const sl_ctl_color_t *c = &s->pal[strstr(kind, "night") ? SLSK_TOK_ACCENT : SLSK_TOK_BG_CONTROL];
        st.fill_r = c->r, st.fill_g = c->g, st.fill_b = c->b;
    }
    surf_style(s, &st, x, y, w, h, r);
}

// A surface the skin may name ("switch-on", "pressed"), else the kind.
static void control_as(const scene_t *s, const char *name, const char *kind, int32_t x, int32_t y, uint32_t w,
                       uint32_t h, uint32_t r) {
    sl_surf_style_t st;
    if (!control_line(s, name, &st)) {
        control(s, kind, x, y, w, h, r);
        return;
    }
    if (s->radius >= 0) {
        uint32_t m = (w < h ? w : h) / 2u;
        r = (uint32_t)s->radius < m ? (uint32_t)s->radius : m;
    }
    surf_style(s, &st, x, y, w, h, r);
}

static uint32_t pill(uint32_t h, uint32_t max_r) { return h / 2u < max_r ? h / 2u : max_r; }

static const slsk_font_t *font(const scene_t *s, const char *name, const char *other) {
    const slsk_entry_t *e = sl_skin_find(s->skin, name);
    if ((!e || e->kind != SLSK_KIND_FONT) && other) e = sl_skin_find(s->skin, other);
    return e && e->kind == SLSK_KIND_FONT ? sl_skin_font(s->skin, e) : NULL;
}

// Text whose capitals sit in the middle of y .. y + h (the SLUI controls'
// rule: the capitals are px * 0.72), on the left of x, centred on the box
// x .. x + w (align 1) or ending at x + w (align 2).
static void text_in(const scene_t *s, const slsk_font_t *f, int32_t x, int32_t y, uint32_t w, uint32_t h, int align,
                    const char *str, const sl_ctl_color_t *c) {
    if (!f || !str || !str[0]) return;
    int32_t cap = (int32_t)(((uint32_t)f->px * 72u + 50u) / 100u);
    int32_t base = y + ((int32_t)h - cap) / 2 + cap;
    int32_t tw = (int32_t)sl_text_width(f, str);
    int32_t tx = align == 1 ? x + ((int32_t)w - tw) / 2 : align == 2 ? x + (int32_t)w - tw : x;
    sl_text_draw(&s->t, f, tx, base, str, c->r, c->g, c->b);
}

static const sl_ctl_color_t *tok(const scene_t *s, int t) { return &s->pal[t]; }

// The colour on a night surface: the neon, or the skin's "night-text".
static sl_ctl_color_t night_ink(const scene_t *s) {
    sl_ctl_color_t c = s->pal[SLSK_TOK_NEON];
    sl_surf_style_t st;
    if (control_line(s, "night-text", &st)) c.r = st.fill_r, c.g = st.fill_g, c.b = st.fill_b;
    return c;
}

// ---- the desktop ------------------------------------------------------------------------------

// The wallpaper, scaled to cover; without one a wash of the theme's colours.
static void wallpaper(const scene_t *s, const sl_scene_job_t *j, uint32_t W, uint32_t H) {
    uint8_t *px = s->t.px;
    if (j->bg && j->bg_w && j->bg_h) {
        // cover: the larger scale, centred
        uint64_t sx = (uint64_t)j->bg_w * 65536u / W, sy = (uint64_t)j->bg_h * 65536u / H;
        uint64_t k = sx < sy ? sx : sy;
        uint64_t ox = ((uint64_t)j->bg_w * 65536u - k * W) / 2u, oy = ((uint64_t)j->bg_h * 65536u - k * H) / 2u;
        for (uint32_t y = 0; y < H; y++) {
            uint32_t by = (uint32_t)((oy + k * y) >> 16);
            if (by >= j->bg_h) by = j->bg_h - 1u;
            for (uint32_t x = 0; x < W; x++) {
                uint32_t bx = (uint32_t)((ox + k * x) >> 16);
                if (bx >= j->bg_w) bx = j->bg_w - 1u;
                const uint8_t *b = j->bg + ((size_t)by * j->bg_w + bx) * 4u;
                uint8_t *o = px + ((size_t)y * W + x) * 4u;
                o[0] = b[2], o[1] = b[1], o[2] = b[0], o[3] = 255u;
            }
        }
        return;
    }
    const sl_ctl_color_t *a = tok(s, SLSK_TOK_BG_PANEL), *b = tok(s, SLSK_TOK_BG_CANVAS);
    for (uint32_t y = 0; y < H; y++) {
        uint32_t f = H > 1u ? y * 255u / (H - 1u) : 0u;
        uint8_t r = (uint8_t)((a->r * (255u - f) + b->r * f) / 255u), g = (uint8_t)((a->g * (255u - f) + b->g * f) / 255u),
                bl = (uint8_t)((a->b * (255u - f) + b->b * f) / 255u);
        uint8_t *o = px + (size_t)y * W * 4u;
        for (uint32_t x = 0; x < W; x++, o += 4) o[0] = bl, o[1] = g, o[2] = r, o[3] = 255u;
    }
}

// The top bar (desktop.c): the skin's bar over the wallpaper, the logo,
// STARLIGHT, the app in front; the time on the right.
static uint32_t top_bar(const scene_t *s, const sl_scene_job_t *j, uint32_t W) {
    uint32_t bh = (uint32_t)sl_skin_metric_int(s->skin, "bar", "h", 44);
    if (bh < 20u || bh > 96u) bh = 44u;
    const slsk_entry_t *tb = piece(s, "topbar-a", "topbar-n-a");
    sprite(s, tb, 0, 0, W, bh);
    sl_ctl_color_t ink = *tok(s, SLSK_TOK_TEXT_PRIMARY), muted = *tok(s, SLSK_TOK_TEXT_SECONDARY);
    sl_surf_style_t st;
    if (control_line(s, "bar-ink", &st)) ink.r = st.fill_r, ink.g = st.fill_g, ink.b = st.fill_b;
    if (control_line(s, "bar-muted", &st)) muted.r = st.fill_r, muted.g = st.fill_g, muted.b = st.fill_b;
    const slsk_font_t *bold = font(s, "bar-text-bold", "ui-15-mid"), *thin = font(s, "bar-text", "ui-14");
    int caps = !strcmp(sl_skin_metric_word(s->skin, "bar", "caps", "no"), "yes");
    int32_t track = sl_skin_metric_int(s->skin, "bar", "track", 0);
    if (track < 0 || track > 8) track = 0;
    int32_t cy = (int32_t)bh / 2, base = cy + 5, x = 24;
    const slsk_entry_t *logo = sl_skin_find(s->skin, "bar-logo");
    if (logo && logo->kind == SLSK_KIND_MASK) {
        mask(s, logo, x + logo->width / 2, cy, &ink);
        x += logo->width + 14;
    }
    if (bold) x = sl_text_draw_ex(&s->t, bold, x, base, "STARLIGHT", ink.r, ink.g, ink.b, caps, track) + 14;
    if (thin && j->words.app) sl_text_draw_ex(&s->t, thin, x, base, j->words.app, muted.r, muted.g, muted.b, caps, track);
    if (bold && j->words.clock) {
        int32_t r = (int32_t)W - 24 - (int32_t)sl_text_width_ex(bold, j->words.clock, caps, track);
        sl_text_draw_ex(&s->t, bold, r, base, j->words.clock, ink.r, ink.g, ink.b, caps, track);
    }
    return bh;
}

// The dock (starlight_windows.c): its panel, four tiles, the second under
// the mouse (larger, with the accent's ring).
static uint32_t dock(const scene_t *s, uint32_t top, uint32_t H) {
    int32_t dx = sl_skin_metric_int(s->skin, "dock", "x", 28), dw = sl_skin_metric_int(s->skin, "dock", "w", 92);
    int32_t pad = sl_skin_metric_int(s->skin, "dock", "pad", 22), gap = sl_skin_metric_int(s->skin, "dock", "gap", 18);
    const slsk_entry_t *tile = piece(s, "dock-blank", "dock-n-blank");
    const slsk_entry_t *hi = piece(s, "dock-hi-blank", "dock-hi-n-blank");
    int32_t ts = is_sprite(tile) ? (int32_t)(tile->width - tile->pad_l - tile->pad_r) : 60;
    int32_t hs = is_sprite(hi) ? (int32_t)(hi->width - hi->pad_l - hi->pad_r) : ts;
    int32_t n = 4, dh = 2 * pad + n * ts + (n - 1) * gap;
    int32_t dy = (int32_t)top + ((int32_t)H - (int32_t)top - dh) / 2;
    if (dy < (int32_t)top + 8) dy = (int32_t)top + 8;
    sprite(s, piece(s, "dock-a", "dock-n-a"), dx, dy, (uint32_t)dw, (uint32_t)dh);
    int32_t tx = dx + (dw - ts) / 2;
    for (int32_t i = 0; i < n; i++) {
        int32_t ty = dy + pad + i * (ts + gap);
        if (i == 1 && is_sprite(hi)) {
            int32_t hx = tx + (ts - hs) / 2, hy = ty + (ts - hs) / 2;
            sprite(s, hi, hx, hy, (uint32_t)hs, (uint32_t)hs);
            mask(s, sl_skin_find(s->skin, "ring-66"), hx + hs / 2, hy + hs / 2, tok(s, SLSK_TOK_NEON));
        } else {
            sprite(s, tile, tx, ty, (uint32_t)ts, (uint32_t)ts);
        }
    }
    return (uint32_t)(dx + dw);
}

// The window's bar (window.c): its piece, the buttons and the dot where the
// layout puts them, the title in its room.
static void win_bar(const scene_t *s, const sl_scene_job_t *j, int32_t wx, int32_t wy, int32_t ww, int32_t padt,
                    int32_t barh) {
    const sl_skin_t *b = s->skin;
    int32_t padx = sl_skin_metric_int(b, "window", "pad_x", 22), barx = sl_skin_metric_int(b, "window", "bar_x", 0);
    int32_t btn = sl_skin_metric_int(b, "window", "btn", 28), gap = sl_skin_metric_int(b, "window", "btn_gap", 10);
    sprite(s, piece(s, "titlebar-a", "titlebar-n-a"), wx + barx, wy + padt, (uint32_t)(ww - 2 * barx), (uint32_t)barh);
    int32_t btnh = strcmp(sl_skin_metric_word(b, "window", "btn_shape", "circle"), "box")
                       ? btn
                       : sl_skin_metric_int(b, "window", "btn_h", btn);
    if (btnh < 8 || btnh > barh) btnh = btn;
    sl_bar_layout_t lay;
    const char *lw = sl_skin_metric_word(b, "window", "layout", NULL);
    if (!lw || !sl_bar_layout_parse(lw, &lay, NULL)) {
        int8_t order[3];
        uint8_t nb = 0u;
        for (const char *p = sl_skin_metric_word(b, "window", "order", "close,min,max"); *p && nb < 3u;) {
            int g = !strncmp(p, "close", 5) ? SL_BAR_CLOSE : !strncmp(p, "min", 3) ? SL_BAR_MIN
                    : !strncmp(p, "max", 3) ? SL_BAR_MAX : -1;
            int dup = 0;
            for (uint8_t k = 0u; k < nb; k++) dup |= order[k] == g;
            if (g >= 0 && !dup) order[nb++] = (int8_t)g;
            const char *c = strchr(p, ',');
            if (!c) break;
            p = c + 1;
        }
        sl_bar_layout_keys(&lay, !strcmp(sl_skin_metric_word(b, "window", "buttons", "left"), "right"),
                           !strcmp(sl_skin_metric_word(b, "window", "title", "center"), "left"),
                           strcmp(sl_skin_metric_word(b, "window", "accent_dot", "yes"), "no") != 0, order, nb);
    }
    sl_bar_sizes_t z = { (uint32_t)padx, (uint32_t)btn, (uint32_t)gap,
                         (uint32_t)sl_skin_metric_int(b, "window", "btn_x", padx),
                         (uint32_t)sl_skin_metric_int(b, "window", "title_x", padx) };
    sl_bar_place_t pl;
    sl_bar_place(&lay, &z, (uint32_t)ww, &pl);
    const slsk_entry_t *bp = piece(s, "win-btn-a", "win-btn-n-a"), *bc = piece(s, "win-btn-close-a", "win-btn-close-n-a");
    static const char *const glyphs[3] = { "win-close", "win-min", "win-max" };
    int32_t by = wy + padt + (barh - btnh) / 2;
    for (int g = SL_BAR_CLOSE; g <= SL_BAR_MAX; g++) {
        if (!pl.on[g]) continue;
        int32_t bx = wx + pl.x[g];
        sprite(s, g == SL_BAR_CLOSE && is_sprite(bc) ? bc : bp, bx, by, (uint32_t)btn, (uint32_t)btnh);
        mask(s, sl_skin_find(b, glyphs[g]), bx + btn / 2, by + btnh / 2, tok(s, SLSK_TOK_TEXT_PRIMARY));
    }
    if (pl.on[SL_BAR_DOT]) control(s, "neon-dot", wx + pl.x[SL_BAR_DOT], wy + padt + (barh - 10) / 2, 10u, 10u, 5u);
    if (pl.title && j->words.title) {
        const slsk_font_t *f = font(s, "win-title", "ui-16-mid");
        if (f) {
            int32_t tw = (int32_t)sl_text_width(f, j->words.title), room = pl.tr - pl.tl;
            int32_t tx = pl.title == 1 ? pl.tl : pl.title == 3 ? pl.tr - tw : pl.tl + (room - tw) / 2;
            int32_t base = wy + padt + barh / 2 + (f->ascent - f->descent) / 2;
            sl_text_draw(&s->t, f, wx + tx, base, j->words.title, s->pal[SLSK_TOK_TEXT_PRIMARY].r,
                         s->pal[SLSK_TOK_TEXT_PRIMARY].g, s->pal[SLSK_TOK_TEXT_PRIMARY].b);
        }
    }
}

// What an app shows (ui_sdk.c's controls): three buttons, a field, a
// switch, segments, a bar.
static void body(const scene_t *s, const sl_scene_job_t *j, int32_t x, int32_t y, int32_t w, int32_t bottom) {
    const slsk_font_t *f = font(s, "ui-14", NULL);
    const sl_ctl_color_t *ink = tok(s, SLSK_TOK_TEXT_PRIMARY), *muted = tok(s, SLSK_TOK_TEXT_SECONDARY);
    sl_ctl_color_t neon = night_ink(s);
    const uint32_t h = 36u;
    // the buttons: as wide as their words and 32 px
    const char *words[3] = { j->words.cancel, j->words.save, j->words.off };
    int32_t bx = x;
    for (int i = 0; i < 3; i++) {
        if (!words[i] || !f) continue;
        uint32_t bw = sl_text_width(f, words[i]) + 32u;
        if (i == 0) control(s, "raised", bx, y, bw, h, pill(h, 14u));
        else if (i == 1) control(s, "night", bx, y, bw, h, pill(h, 24u));
        else control(s, "flat", bx, y, bw, h, pill(h, 24u));
        text_in(s, f, bx, y, bw, h, 1, words[i], i == 0 ? ink : i == 1 ? &neon : tok(s, SLSK_TOK_TEXT_DISABLED));
        bx += (int32_t)bw + 12;
    }
    y += (int32_t)h + 16;
    // the field, its hint
    if (y + (int32_t)h > bottom) return;
    control(s, "inset", x, y, (uint32_t)w, h, pill(h, 18u));
    text_in(s, f, x + 14, y, (uint32_t)w - 28u, h, 0, j->words.field, muted);
    y += (int32_t)h + 16;
    // the switch, on
    if (y + (int32_t)h > bottom) return;
    text_in(s, f, x, y, (uint32_t)w, h, 0, j->words.toggle, ink);
    uint32_t sh = h - 10u, sw = sh * 2u;
    int32_t sx = x + w - (int32_t)sw, sy = y + 5;
    control_as(s, "switch-on", "inset", sx, sy, sw, sh, sh / 2u);
    uint32_t knob = sh - 6u;
    control_as(s, "switch-knob-on", "night-glow", sx + (int32_t)(sw - knob - 3u), sy + 3, knob, knob, knob / 2u);
    y += (int32_t)h + 16;
    // the segments, the first chosen
    if (y + (int32_t)h > bottom) return;
    uint32_t segw = (uint32_t)w < 300u ? (uint32_t)w : 300u, pad = 4u, cell = (segw - 2u * pad) / 3u, ch = h - 2u * pad;
    control(s, "raised", x, y, segw, h, pill(h, 26u));
    for (uint32_t i = 0; i < 3u; i++) {
        int32_t cx = x + (int32_t)(pad + i * cell);
        if (i == 0u) control(s, "night-flat", cx, y + (int32_t)pad, cell, ch, pill(ch, 20u));
        text_in(s, f, cx, y + (int32_t)pad, cell, ch, 1, j->words.seg[i], i == 0u ? &neon : muted);
    }
    y += (int32_t)h + 16;
    // a bar, two thirds along
    if (y + 12 > bottom) return;
    control(s, "inset", x, y, (uint32_t)w, 12u, 6u);
    control(s, "night", x, y, (uint32_t)w * 62u / 100u, 12u, 6u);
}

// A menu (context_menu_renderer.c): raised, the second row under the mouse.
static void menu(const scene_t *s, const sl_scene_job_t *j, int32_t x, int32_t y, uint32_t w) {
    uint32_t pad = (uint32_t)sl_skin_metric_int(s->skin, "menu", "pad", 6);
    uint32_t rh = (uint32_t)sl_skin_metric_int(s->skin, "menu", "row_h", 38);
    uint32_t tx = (uint32_t)sl_skin_metric_int(s->skin, "menu", "text_x", 14);
    uint32_t r = (uint32_t)sl_skin_metric_int(s->skin, "menu", "radius", 18);
    uint32_t rr = (uint32_t)sl_skin_metric_int(s->skin, "menu", "row_radius", 12);
    const slsk_font_t *f = font(s, "ui-14", NULL);
    control(s, "raised-hi", x, y, w, 2u * pad + 3u * rh, r);
    for (uint32_t i = 0; i < 3u; i++) {
        int32_t ry = y + (int32_t)(pad + i * rh);
        if (i == 1u) control(s, "inset", x + (int32_t)pad, ry, w - 2u * pad, rh, rr);
        text_in(s, f, x + (int32_t)(pad + tx), ry, w, rh, 0, j->words.menu[i], tok(s, SLSK_TOK_TEXT_PRIMARY));
    }
}

static void draw(const scene_t *s, const sl_scene_job_t *j, uint32_t W, uint32_t H) {
    wallpaper(s, j, W, H);
    uint32_t top = top_bar(s, j, W);
    uint32_t right = dock(s, top, H);
    // the window: beside the dock, a menu beside it when there is room
    const sl_skin_t *b = s->skin;
    int32_t padx = sl_skin_metric_int(b, "window", "pad_x", 22), padt = sl_skin_metric_int(b, "window", "pad_top", 18);
    int32_t padb = sl_skin_metric_int(b, "window", "pad_bottom", 22), gapb = sl_skin_metric_int(b, "window", "body_gap", 18);
    int32_t barh = sl_skin_metric_int(b, "window", "bar", 40);
    const uint32_t menu_w = 170u;
    int32_t wx = (int32_t)right + 36, wy = (int32_t)top + 26;
    int32_t room = (int32_t)W - wx - 24;
    int with_menu = room >= 420 + 24 + (int32_t)menu_w;
    int32_t ww = with_menu ? room - 24 - (int32_t)menu_w : room;
    if (ww > 560) ww = 560;
    int32_t wh = (int32_t)H - wy - 30;
    if (wh > 420) wh = 420;
    if (ww < 200 || wh < 160) return;
    sprite(s, piece(s, "window-a", "window-n-a"), wx, wy, (uint32_t)ww, (uint32_t)wh);
    win_bar(s, j, wx, wy, ww, padt, barh);
    body(s, j, wx + padx, wy + padt + barh + gapb, ww - 2 * padx, wy + wh - padb);
    if (with_menu) menu(s, j, wx + ww + 24, wy + 84, menu_w);
}

// The theme's skin baked over the system's and laid over it (sl_skin_find
// looks there first): 1 with *over to free, 0 with nothing to lay, -1 (err).
static int lay_over(const sl_preview_job_t *job, sl_skin_t *over, char *err, size_t err_cap) {
    memset(over, 0, sizeof(*over));
    if (!job->base_recipe) return 0;
    size_t len = 0;
    uint8_t *aligned = sl_theme_bake(job, &len, NULL, err, err_cap);
    if (!aligned && err && err[0]) return -1;
    int has = aligned && sl_skin_parse(over, aligned, len);
    if (!has) free(aligned);
    if (has) sl_skin_set_overlay(over, NULL);
    return has;
}

static void scene_init(scene_t *s, const sl_scene_job_t *j, uint8_t *bgra, uint32_t w, uint32_t h) {
    memset(s, 0, sizeof(*s));
    s->t = (sl_target_t){ bgra, (size_t)w * 4u, 4u, 0, 0, (int32_t)w, (int32_t)h };
    s->skin = j->job->base;
    s->pal = j->theme;
    s->night = j->job->night;
    const char *rw = sl_skin_metric_word(j->job->base, "controls", "radius", NULL);
    int32_t rn = sl_skin_metric_int(j->job->base, "controls", "radius", -1);
    s->radius = (rw || rn < 0) ? -1 : rn;
}

// The piece into bgra, filled first with ground (b, g, r): 0, or -1 (err).
static int piece_on(scene_t *s, const char *entry, const char *control_kind, uint32_t w, uint32_t h, uint32_t r,
                    uint8_t *bgra, uint32_t W, uint32_t H, const uint8_t ground[3], int32_t at[2], char *err,
                    size_t err_cap) {
    for (size_t i = 0; i < (size_t)W * H; i++)
        bgra[i * 4u] = ground[0], bgra[i * 4u + 1u] = ground[1], bgra[i * 4u + 2u] = ground[2], bgra[i * 4u + 3u] = 255u;
    int32_t x = ((int32_t)W - (int32_t)w) / 2, y = ((int32_t)H - (int32_t)h) / 2;
    if (control_kind) {
        control(s, control_kind, x, y, w, h, r);
        if (at) at[0] = x, at[1] = y;
        return 0;
    }
    const slsk_entry_t *e = sl_skin_find(s->skin, entry);
    if (!is_sprite(e)) {
        if (err && err_cap) snprintf(err, err_cap, "%s: not in the skin", entry);
        return -1;
    }
    // a piece that does not stretch (a shape, a cursor) at its own size, in the middle
    if (w == 0u || h == 0u) {
        w = (uint32_t)(e->width - e->pad_l - e->pad_r), h = (uint32_t)(e->height - e->pad_t - e->pad_b);
        x = ((int32_t)W - (int32_t)e->width) / 2 + e->pad_l, y = ((int32_t)H - (int32_t)e->height) / 2 + e->pad_t;
    }
    sprite(s, e, x, y, w, h);
    if (at) at[0] = x, at[1] = y;   // a cursor's pad_l, pad_t are its hot spot: here
    return 0;
}

int sl_theme_piece(const sl_scene_job_t *j, const char *entry, const char *control_kind, uint32_t w, uint32_t h,
                   uint32_t r, uint8_t *rgba, uint32_t W, uint32_t H, int clear, int32_t at[2], char *err,
                   size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    if (!j || !j->job || !j->job->base || !j->theme || !rgba || !W || !H || (!entry && !control_kind)) return -1;
    const sl_skin_t *was = g_sl_skin_overlay;
    sl_skin_t over;
    int has = lay_over(j->job, &over, err, err_cap);
    if (has < 0) return -1;
    uint8_t *a = malloc((size_t)W * H * 4u), *b = clear ? malloc((size_t)W * H * 4u) : NULL;
    int rc = -1;
    if (a && (b || !clear)) {
        scene_t s;
        scene_init(&s, j, a, W, H);
        if (!clear) {   // on the theme's ground, as Starlight draws its pieces (soft shadows are light and dark on it)
            const sl_ctl_color_t *gr = &j->theme[SLSK_TOK_BG_CANVAS];
            const uint8_t g3[3] = { gr->b, gr->g, gr->r };
            rc = piece_on(&s, entry, control_kind, w, h, r, a, W, H, g3, at, err, err_cap);
            for (size_t i = 0; rc == 0 && i < (size_t)W * H; i++) {   // BGRA -> RGBA, opaque
                const uint8_t *p = a + i * 4u;
                uint8_t *o = rgba + i * 4u;
                o[0] = p[2], o[1] = p[1], o[2] = p[0], o[3] = 255u;
            }
        } else {
            // see-through: drawn on black and on white, the alpha from the difference
            static const uint8_t black[3] = { 0, 0, 0 }, white[3] = { 255, 255, 255 };
            rc = piece_on(&s, entry, control_kind, w, h, r, a, W, H, black, at, err, err_cap);
            scene_init(&s, j, b, W, H);
            if (rc == 0) rc = piece_on(&s, entry, control_kind, w, h, r, b, W, H, white, NULL, err, err_cap);
            for (size_t i = 0; rc == 0 && i < (size_t)W * H; i++) {
                const uint8_t *k = a + i * 4u, *wt = b + i * 4u;
                uint8_t *o = rgba + i * 4u;
                int d = ((int)wt[0] - k[0] + (int)wt[1] - k[1] + (int)wt[2] - k[2]) / 3;
                int al = 255 - (d < 0 ? 0 : d > 255 ? 255 : d);
                o[3] = (uint8_t)al;
                for (int c = 0; c < 3; c++) {
                    int v = al ? (k[2 - c] * 255 + al / 2) / al : 0;
                    o[c] = (uint8_t)(v > 255 ? 255 : v);
                }
            }
        }
    }
    free(a);
    free(b);
    sl_skin_set_overlay(was, NULL);
    if (has) sl_skin_free(&over);
    return rc;
}

int sl_theme_text(const sl_scene_job_t *j, const char *font, const char *text, const uint8_t ink[3],
                  const uint8_t ground[3], uint8_t *rgba, uint32_t W, uint32_t H, uint32_t *used, char *err,
                  size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    if (used) *used = 0;
    if (!j || !j->job || !j->job->base || !rgba || !W || !H || !font || !text) return -1;
    const sl_skin_t *was = g_sl_skin_overlay;
    sl_skin_t over;
    int has = lay_over(j->job, &over, err, err_cap);
    if (has < 0) return -1;
    uint8_t *bgra = malloc((size_t)W * H * 4u);
    int rc = -1;
    if (bgra) {
        for (size_t i = 0; i < (size_t)W * H; i++)
            bgra[i * 4u] = ground[2], bgra[i * 4u + 1u] = ground[1], bgra[i * 4u + 2u] = ground[0], bgra[i * 4u + 3u] = 255u;
        scene_t s;
        scene_init(&s, j, bgra, W, H);
        const slsk_entry_t *e = sl_skin_find(s.skin, font);
        if (e && e->kind == SLSK_KIND_FONT) {
            const slsk_font_t *f = sl_skin_font(s.skin, e);
            // the line's ascent and descent in the middle of the height
            int32_t base = ((int32_t)H + f->ascent - f->descent) / 2;
            int32_t end = sl_text_draw(&s.t, f, 0, base, text, ink[0], ink[1], ink[2]);
            if (used) *used = end > 0 ? (uint32_t)end : 0u;
            rc = 0;
        } else if (err && err_cap) {
            snprintf(err, err_cap, "%s: not in the skin", font);
        }
        for (size_t i = 0; rc == 0 && i < (size_t)W * H; i++) {
            const uint8_t *p = bgra + i * 4u;
            uint8_t *o = rgba + i * 4u;
            o[0] = p[2], o[1] = p[1], o[2] = p[0], o[3] = 255u;
        }
        free(bgra);
    }
    sl_skin_set_overlay(was, NULL);
    if (has) sl_skin_free(&over);
    return rc;
}

// The window's top only: the wallpaper, the window from side in and top
// down (its bottom past the picture), its bar.
static uint32_t g_top_side, g_top_top;

static void draw_top(const scene_t *s, const sl_scene_job_t *j, uint32_t W, uint32_t H) {
    wallpaper(s, j, W, H);
    const sl_skin_t *b = s->skin;
    int32_t padt = sl_skin_metric_int(b, "window", "pad_top", 18), barh = sl_skin_metric_int(b, "window", "bar", 40);
    int32_t wx = (int32_t)g_top_side, wy = (int32_t)g_top_top, ww = (int32_t)W - 2 * (int32_t)g_top_side;
    if (ww < 120) return;
    sprite(s, piece(s, "window-a", "window-n-a"), wx, wy, (uint32_t)ww, H + 80u);
    win_bar(s, j, wx, wy, ww, padt, barh);
}

static int scene_into(const sl_scene_job_t *j, uint8_t *rgba, uint32_t w, uint32_t h, uint32_t radius, char *err,
                      size_t err_cap, void (*paint)(const scene_t *, const sl_scene_job_t *, uint32_t, uint32_t));

int sl_theme_window_top(const sl_scene_job_t *j, uint8_t *rgba, uint32_t w, uint32_t h, uint32_t radius,
                        uint32_t side, uint32_t top, char *err, size_t err_cap) {
    g_top_side = side;
    g_top_top = top;
    return scene_into(j, rgba, w, h, radius, err, err_cap, draw_top);
}

int sl_theme_scene(const sl_scene_job_t *j, uint8_t *rgba, uint32_t w, uint32_t h, uint32_t radius, char *err,
                   size_t err_cap) {
    return scene_into(j, rgba, w, h, radius, err, err_cap, draw);
}

static int scene_into(const sl_scene_job_t *j, uint8_t *rgba, uint32_t w, uint32_t h, uint32_t radius, char *err,
                      size_t err_cap, void (*paint)(const scene_t *, const sl_scene_job_t *, uint32_t, uint32_t)) {
    if (err && err_cap) err[0] = '\0';
    if (!j || !j->job || !j->job->base || !j->theme || !rgba || !w || !h) return -1;
    const sl_skin_t *was = g_sl_skin_overlay;
    sl_skin_t over;
    int has_over = lay_over(j->job, &over, err, err_cap);
    if (has_over < 0) return -1;
    uint8_t *bgra = malloc((size_t)w * h * 4u);
    int rc = -1;
    if (bgra) {
        scene_t s;
        scene_init(&s, j, bgra, w, h);
        paint(&s, j, w, h);
        // BGRA -> RGBA, the corners round (4 x 4 samples of a circle)
        float R = (float)radius;
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                const uint8_t *p = bgra + ((size_t)y * w + x) * 4u;
                uint8_t *o = rgba + ((size_t)y * w + x) * 4u;
                o[0] = p[2], o[1] = p[1], o[2] = p[0];
                float cx = x < radius ? R : x >= w - radius ? (float)(w - radius) : -1.0f;
                float cy = y < radius ? R : y >= h - radius ? (float)(h - radius) : -1.0f;
                uint32_t in = 16u;
                if (cx >= 0.0f && cy >= 0.0f) {
                    in = 0;
                    for (int sy = 0; sy < 4; sy++) {
                        for (int sx = 0; sx < 4; sx++) {
                            float px = (float)x + (sx + 0.5f) / 4.0f - cx, py = (float)y + (sy + 0.5f) / 4.0f - cy;
                            if (px * px + py * py <= R * R) in++;
                        }
                    }
                }
                o[3] = (uint8_t)(in * 255u / 16u);
            }
        }
        free(bgra);
        rc = 0;
    }
    sl_skin_set_overlay(was, NULL);
    if (has_over) sl_skin_free(&over);
    return rc;
}
