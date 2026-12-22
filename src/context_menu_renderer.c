#include "render/skin_metrics.h"
#include "context_menu_renderer.h"

#include "render/pixels.h"
#include "ui_sdk.h"

#include <string.h>

#include "render/blit.h"

// The menu of design/curiosity/ (Menu.dc.html, "il tasto destro"): a card
// with 6 px inside it, rows 38 px tall with 14 px of margin, the key at the
// right in JetBrains Mono 12, the secondary colour (release 0.18.0 plan,
// points 1 and 2). Without the skin: the old 8x8 menu.
// The menu's measures (docs/skin-colors-plan.md, phase 14): soft's, or the
// skin's "metrics menu" when it has them (sl_skin_metrics_menu).
static struct {
    uint32_t pad;
    uint32_t row_h;
    uint32_t text_x;
    uint32_t key_gap;
    uint32_t radius;
    uint32_t row_radius;
    uint32_t sep_gap;   // above and below the line between two groups (1 px)
    uint32_t sep_x;     // the line's margin inside the padding
} g_m_menu = { 6u, 38u, 14u, 32u, 18u, 12u, 4u, 10u };
void sl_skin_metrics_menu(const sl_skin_t *skin) {
    static const sl_mbind_t b[] = {
        { "pad", &g_m_menu.pad, 6, 0 },
        { "row_h", &g_m_menu.row_h, 38, 0 },
        { "text_x", &g_m_menu.text_x, 14, 0 },
        { "key_gap", &g_m_menu.key_gap, 32, 0 },
        { "radius", &g_m_menu.radius, 18, 0 },
        { "row_radius", &g_m_menu.row_radius, 12, 0 },
        { "sep_gap", &g_m_menu.sep_gap, 4, 0 },
        { "sep_x", &g_m_menu.sep_x, 10, 0 },
    };
    sl_metrics_bind(skin, "menu", b, sizeof(b) / sizeof(b[0]));
}

#define SL_MENU_PAD g_m_menu.pad
#define SL_MENU_ROW_H g_m_menu.row_h
#define SL_MENU_TEXT_X g_m_menu.text_x
#define SL_MENU_KEY_GAP g_m_menu.key_gap
#define SL_MENU_RADIUS g_m_menu.radius
#define SL_MENU_ROW_RADIUS g_m_menu.row_radius

static const slsk_font_t *sl_menu_key_face(sl_ctx_t *ctx) {
    if (!ctx || !ctx->skin_loaded) return NULL;
    const slsk_entry_t *e = sl_skin_find(&ctx->skin, "mono-12");
    return e ? sl_skin_font(&ctx->skin, e) : NULL;
}

static uint32_t sl_menu_key_width(sl_ctx_t *ctx, const char *key) {
    const slsk_font_t *k = sl_menu_key_face(ctx);
    return k ? sl_text_width(k, key) : sl_ui_ctx_text_width(ctx, key);
}

uint32_t sl_context_menu_pad(sl_ctx_t *ctx) { return sl_ui_ctx_face(ctx) ? SL_MENU_PAD : 1u; }

uint32_t sl_context_menu_row_h(sl_ctx_t *ctx) { return sl_ui_ctx_face(ctx) ? SL_MENU_ROW_H : 20u; }

const char *sl_context_menu_text(const char *label, uint8_t *off) {
    if (label[0] == SL_CONTEXT_MENU_GROUP) label++;
    uint8_t o = label[0] == '~';
    if (off) *off = o;
    return o ? label + 1 : label;
}

static uint8_t sl_menu_group(sl_context_menu_label_fn label_fn, void *ud, uint32_t option) {
    char label[128];
    label[0] = '\0';
    if (label_fn) label_fn(option, label, sizeof(label), ud);
    return label[0] == SL_CONTEXT_MENU_GROUP;
}

static uint32_t sl_menu_sep_h(void) { return 2u * g_m_menu.sep_gap + 1u; }

uint32_t sl_context_menu_row_top(sl_ctx_t *ctx, sl_context_menu_label_fn label_fn, void *label_userdata, uint32_t start,
                                 uint32_t row) {
    uint32_t top = sl_context_menu_pad(ctx) + row * sl_context_menu_row_h(ctx);
    for (uint32_t i = 1u; i <= row; i++) {
        if (sl_menu_group(label_fn, label_userdata, start + i)) top += sl_menu_sep_h();
    }
    return top;
}

uint32_t sl_context_menu_height(sl_ctx_t *ctx, sl_context_menu_label_fn label_fn, void *label_userdata,
                                uint32_t option_count, uint32_t visible) {
    if (visible > option_count) visible = option_count;
    uint32_t most = 0u;   // a scrolled menu keeps its height: the most lines any part of it shows
    for (uint32_t s = 0u; visible && s + visible <= option_count; s++) {
        uint32_t n = 0u;
        for (uint32_t i = 1u; i < visible; i++) n += sl_menu_group(label_fn, label_userdata, s + i);
        if (n > most) most = n;
    }
    return visible * sl_context_menu_row_h(ctx) + most * sl_menu_sep_h() + 2u * sl_context_menu_pad(ctx);
}

// The line between two groups: the border's colour; on a dark ground, where
// the border is made to vanish, a step towards the secondary text's.
static void sl_menu_sep_color(uint8_t out[3]) {
    const sl_ui_color_t *b = sl_ui_runtime_color(SL_UI_COLOR_BORDER);
    const sl_ui_color_t *t = sl_ui_runtime_color(SL_UI_COLOR_TEXT_SECONDARY);
    const sl_ui_color_t *g = sl_ui_runtime_color(SL_UI_COLOR_BG_PANEL);
    int k = ((int)g->r * 2 + (int)g->g * 5 + (int)g->b) / 8 < 96 ? 34 : 0;
    out[0] = (uint8_t)((int)b->r + (((int)t->r - (int)b->r) * k + 128) / 256);
    out[1] = (uint8_t)((int)b->g + (((int)t->g - (int)b->g) * k + 128) / 256);
    out[2] = (uint8_t)((int)b->b + (((int)t->b - (int)b->b) * k + 128) / 256);
}

uint32_t sl_context_menu_width(sl_ctx_t *ctx, sl_context_menu_label_fn label_fn, void *label_userdata,
                               uint32_t option_count) {
    uint32_t widest = 0u;
    for (uint32_t i = 0u; i < option_count && label_fn; i++) {
        char label[128];
        label[0] = '\0';
        label_fn(i, label, sizeof(label), label_userdata);
        char *text = label + (sl_context_menu_text(label, NULL) - label);
        char *tab = strchr(text, '\t');
        uint32_t w;
        if (tab) {
            *tab = '\0';
            w = sl_ui_ctx_text_width(ctx, text) + (tab[1] ? SL_MENU_KEY_GAP + sl_menu_key_width(ctx, tab + 1) : 0u);
        } else {
            w = sl_ui_ctx_text_width(ctx, text);
        }
        if (w > widest) widest = w;
    }
    uint32_t pad = sl_context_menu_pad(ctx);
    return 2u * pad + 2u * SL_MENU_TEXT_X + widest;
}

int32_t sl_context_menu_row_at(sl_ctx_t *ctx, sl_context_menu_label_fn label_fn, void *label_userdata, uint32_t x,
                               uint32_t y, uint32_t list_w, uint32_t h, uint32_t start, uint32_t rows, uint32_t cx,
                               uint32_t cy) {
    uint32_t pad = sl_context_menu_pad(ctx), row_h = sl_context_menu_row_h(ctx);
    if (cx < x + pad || cx >= x + list_w - pad || cy < y + pad || cy >= y + h - pad) return -1;
    uint32_t top = y + pad;
    for (uint32_t i = 0u; i < rows; i++) {
        if (i && sl_menu_group(label_fn, label_userdata, start + i)) top += sl_menu_sep_h();
        if (cy < top) return -1;   // on the line
        if (cy < top + row_h) return (int32_t)i;
        top += row_h;
    }
    return -1;
}

void sl_context_menu_draw(sl_ctx_t *ctx,
                          uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                          uint32_t row_h,
                          uint32_t option_count,
                          uint32_t start_idx,
                          uint32_t visible_items,
                          int32_t hover_row,
                          uint8_t has_scrollbar,
                          sl_context_menu_label_fn label_fn,
                          void *label_userdata) {
    if (!ctx || w == 0u || h == 0u || row_h == 0u || option_count == 0u) return;
    if (visible_items == 0u) return;
    if (visible_items > option_count) visible_items = option_count;

    uint32_t max_start = (option_count > visible_items) ? (option_count - visible_items) : 0u;
    if (start_idx > max_start) start_idx = max_start;
    if (has_scrollbar && !(option_count > visible_items && w > 20u)) has_scrollbar = 0u;

    uint32_t scrollbar_w = has_scrollbar ? 8u : 0u;
    uint32_t list_w = (w > scrollbar_w) ? (w - scrollbar_w) : w;

    const slsk_font_t *face = sl_ui_ctx_face(ctx);
    if (face) {
        // Soft UI: a raised card, the row under the mouse sunk, Outfit ink.
        sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED_HI, x, y, w, h, SL_MENU_RADIUS);
    } else {
        sl_fill_rect_a(ctx, x + 1u, y + h, w, 2u, 0u, 0u, 0u, 72u);
        sl_fill_rect_a(ctx, x + w, y + 1u, 2u, h + 1u, 0u, 0u, 0u, 72u);
        sl_fill_rect(ctx, x, y, w, h, 26u, 31u, 39u);
        sl_fill_rect(ctx, x, y, w, 1u, 92u, 108u, 126u);
        sl_fill_rect(ctx, x, y + h - 1u, w, 1u, 92u, 108u, 126u);
        sl_fill_rect(ctx, x, y, 1u, h, 92u, 108u, 126u);
        sl_fill_rect(ctx, x + w - 1u, y, 1u, h, 92u, 108u, 126u);
    }

    uint32_t cell_h = face ? ((uint32_t)face->px * 72u + 50u) / 100u : sl_text_cell_h();
    if (cell_h == 0u) cell_h = 8u;
    uint32_t pad = sl_context_menu_pad(ctx);
    const slsk_font_t *key_face = face ? sl_menu_key_face(ctx) : NULL;
    if (!key_face) key_face = face;
    uint32_t key_cell = key_face ? ((uint32_t)key_face->px * 72u + 50u) / 100u : cell_h;
    uint32_t iy = y + pad;
    for (uint32_t i = 0u; i < visible_items; i++, iy += row_h) {
        uint32_t opt_idx = start_idx + i;
        if (opt_idx >= option_count) break;
        char label[128];
        label[0] = '\0';
        if (label_fn) label_fn(opt_idx, label, sizeof(label), label_userdata);
        // "~" first: an option that is there but cannot be chosen now (SLUI SDK 1.0.13)
        uint8_t off = 0u;
        const char *text = sl_context_menu_text(label, &off);
        if (i && label[0] == SL_CONTEXT_MENU_GROUP) {   // the line above a group
            uint8_t c[3];
            sl_menu_sep_color(c);
            uint32_t in = pad + (face ? g_m_menu.sep_x : 0u);
            if (list_w > 2u * in) sl_fill_rect(ctx, x + in, iy + g_m_menu.sep_gap, list_w - 2u * in, 1u, c[0], c[1], c[2]);
            iy += sl_menu_sep_h();
        }
        uint8_t hover = (!off && (hover_row >= 0) && ((uint32_t)hover_row == i)) ? 1u : 0u;
        if (hover && list_w > 8u) {
            if (face) sl_ui_ctx_surface(ctx, SL_UI_SURF_INSET, x + pad, iy, list_w - 2u * pad, row_h, SL_MENU_ROW_RADIUS);
            else sl_fill_rect(ctx, x + 1u, iy, list_w - 2u, row_h, 62u, 74u, 92u);
        }
        if (label_fn) {
            uint32_t ty = iy + ((row_h > cell_h) ? ((row_h - cell_h) / 2u) : 0u);
            // "label\tkey": the key at the right of the row, quieter.
            char *tab = strchr(label, '\t');
            if (tab) {
                *tab = '\0';
                const char *key = tab + 1;
                if (face && key[0]) {
                    uint32_t kw = sl_text_width(key_face, key);
                    const sl_ui_color_t *kc = sl_ui_runtime_color(off ? SL_UI_COLOR_TEXT_DISABLED : SL_UI_COLOR_TEXT_SECONDARY);
                    uint32_t ky = iy + ((row_h > key_cell) ? ((row_h - key_cell) / 2u) : 0u);
                    if (list_w > kw + pad + SL_MENU_TEXT_X) {
                        (void)sl_draw_text_face(ctx, key_face, (int32_t)(x + list_w - pad - SL_MENU_TEXT_X - kw),
                                                (int32_t)(ky + key_cell), key, kc->r, kc->g, kc->b);
                    }
                }
            }
            const sl_ui_color_t *ink = sl_ui_runtime_color(off ? SL_UI_COLOR_TEXT_DISABLED : SL_UI_COLOR_TEXT_PRIMARY);
            if (face) (void)sl_draw_text_face(ctx, face, (int32_t)(x + pad + SL_MENU_TEXT_X), (int32_t)(ty + cell_h), text,
                                              ink->r, ink->g, ink->b);
            else if (off) sl_draw_text(ctx, x + 8u, ty, text, 120u, 128u, 140u);
            else sl_draw_text(ctx, x + 8u, ty, text, 236u, 240u, 244u);
        }
    }

    if (has_scrollbar) {
        uint32_t sx = x + list_w;
        uint32_t sy = y + pad;
        uint32_t sw = w - list_w;
        uint32_t sh = (h > 2u * pad) ? (h - 2u * pad) : 0u;
        if (sw > 0u && sh > 0u) {
            if (!face) sl_fill_rect(ctx, sx, sy, sw, sh, 16u, 20u, 26u);
            uint32_t track_x = sx + 2u;
            uint32_t track_y = sy + 1u;
            uint32_t track_w = (sw > 4u) ? (sw - 4u) : sw;
            uint32_t track_h = (sh > 2u) ? (sh - 2u) : sh;
            if (track_w > 0u && track_h > 0u && max_start > 0u) {
                uint32_t thumb_h = (uint32_t)(((uint64_t)visible_items * (uint64_t)track_h) / (uint64_t)option_count);
                if (thumb_h < 8u) thumb_h = 8u;
                if (thumb_h > track_h) thumb_h = track_h;
                uint32_t travel = track_h - thumb_h;
                uint32_t thumb_y = track_y;
                if (travel > 0u) {
                    thumb_y += (uint32_t)(((uint64_t)start_idx * (uint64_t)travel) / (uint64_t)max_start);
                }
                if (face) {
                    sl_ui_ctx_surface(ctx, SL_UI_SURF_INSET, track_x, track_y, track_w, track_h, track_w / 2u);
                    sl_ui_ctx_surface(ctx, SL_UI_SURF_NIGHT, track_x, thumb_y, track_w, thumb_h, track_w / 2u);
                } else {
                    sl_fill_rect(ctx, track_x, track_y, track_w, track_h, 38u, 44u, 54u);
                    sl_fill_rect(ctx, track_x, thumb_y, track_w, thumb_h, 100u, 112u, 130u);
                }
            }
        }
    }
}
