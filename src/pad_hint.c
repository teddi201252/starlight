// The controller's keys in Starlight's hints: see pad_hint.h.
#include "pad_hint.h"

#include "gamepad.h"
#include "render/skin.h"
#include "ui_sdk.h"

static const char *const k_mask[] = {
    NULL, NULL, "pad-face-w", "pad-face-n", NULL, NULL, NULL, NULL, "pad-menu", "pad-view", "pad-guide",
};
static const char *const k_words[] = { NULL, NULL, NULL, NULL, "L1", "R1", "L2", "R2", NULL, NULL, NULL };

uint32_t sl_pad_hint_width(sl_pad_hint_t k) {
    return (k >= SL_PAD_HINT_L1 && k <= SL_PAD_HINT_R2) ? 40u : 30u;
}

uint32_t sl_pad_hint_draw(sl_ctx_t *ctx, const sl_target_t *t, sl_pad_hint_t k, int32_t x, int32_t cy) {
    uint32_t w = sl_pad_hint_width(k);
    if (!ctx || !t || (uint32_t)k > (uint32_t)SL_PAD_HINT_GUIDE) return w;
    sl_ui_ctx_surface(ctx, (sl_ui_surf_kind_t)SL_UI_SURF_DARK, (uint32_t)x, (uint32_t)(cy - (int32_t)SL_PAD_HINT_H / 2), w,
                      SL_PAD_HINT_H, SL_PAD_HINT_H / 2u);
    const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    int32_t cx = x + (int32_t)w / 2;
    if (k_words[k]) {
        const slsk_entry_t *fe = sl_skin_find(&ctx->skin, "ui-13-semi");
        if (!fe) return w;
        const slsk_font_t *f = sl_skin_font(&ctx->skin, fe);
        int32_t tw = (int32_t)sl_text_width(f, k_words[k]);
        sl_text_draw(t, f, cx - tw / 2, cy + (f->ascent - f->descent) / 2, k_words[k], n->r, n->g, n->b);
        return w;
    }
    const char *name = k_mask[k];
    if (k == SL_PAD_HINT_CONFIRM) name = sl_gamepad_swapped() ? "pad-face-e" : "pad-face-s";
    if (k == SL_PAD_HINT_BACK) name = sl_gamepad_swapped() ? "pad-face-s" : "pad-face-e";
    const slsk_entry_t *e = sl_skin_find(&ctx->skin, name);
    if (e)
        sl_blit_mask(t, sl_skin_data(&ctx->skin, e), e->width, e->height, e->width, cx - (int32_t)e->width / 2,
                     cy - (int32_t)e->height / 2, n->r, n->g, n->b, 255u);
    return w;
}
