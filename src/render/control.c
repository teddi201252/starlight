// A control's surface from the skin: see control.h.
#include "render/control.h"

#include <string.h>

_Static_assert(SLSK_CS_OUTLINE == SL_SURF_OUTLINE && SLSK_CS_OUTLINE_IN == SL_SURF_OUTLINE_IN &&
                   SLSK_CS_CLEAR == SL_SURF_CLEAR && SLSK_CS_INSET == 1u && SLSK_CS_SHADOW == 0u,
               "a control's shadow types are the surfaces'");
_Static_assert(SLSK_CONTROL_SHADOWS <= SL_SURF_MAX_SHADOWS, "a control's shadows fit a surface");

uint8_t sl_ctl_outline_alpha(const sl_ctl_color_t *outline, const sl_ctl_color_t *dark, const sl_ctl_color_t *light) {
    uint32_t sh = dark->a > light->a ? dark->a : light->a;
    return (uint8_t)(((255u - sh) * outline->a + 127u) / 255u);
}

static sl_ctl_color_t one(uint8_t kind, uint8_t token, uint8_t r, uint8_t g, uint8_t b, const sl_ctl_color_t *theme) {
    if (kind == SLSK_CC_TOKEN && token < SLSK_TOK_COUNT) return theme[token];
    sl_ctl_color_t c = { r, g, b, 255u };
    return c;
}

sl_ctl_color_t sl_ctl_color(const slsk_ccolor_t *c, const sl_ctl_color_t *theme) {
    sl_ctl_color_t v = one(c->kind, c->token, c->r, c->g, c->b, theme);
    if (!c->to_kind) return v;
    sl_ctl_color_t t = one(c->to_kind, c->to_token, c->to_r, c->to_g, c->to_b, theme);
    uint32_t p = c->pct <= 100u ? c->pct : 100u, q = 100u - p;
    v.r = (uint8_t)((v.r * q + t.r * p) / 100u);
    v.g = (uint8_t)((v.g * q + t.g * p) / 100u);
    v.b = (uint8_t)((v.b * q + t.b * p) / 100u);
    return v;
}

void sl_ctl_style(const slsk_control_t *c, const sl_ctl_color_t *theme, sl_surf_style_t *out) {
    memset(out, 0, sizeof(*out));
    sl_ctl_color_t fill = sl_ctl_color(&c->fill, theme);
    out->fill_r = fill.r;
    out->fill_g = fill.g;
    out->fill_b = fill.b;
    for (uint32_t i = 0; i < c->count && i < SLSK_CONTROL_SHADOWS; i++) {
        const slsk_cshadow_t *in = &c->shadows[i];
        sl_surf_shadow_t sh = { in->dx, in->dy, in->blur, in->type, 0, 0, 0, in->alpha };
        if (in->type == SLSK_CS_OUTLINE_AUTO) {
            // the pearl ones: without shadows they would vanish
            const sl_ctl_color_t *o = &theme[SLSK_TOK_OUTLINE];
            uint8_t a = sl_ctl_outline_alpha(o, &theme[SLSK_TOK_SHADOW_DARK], &theme[SLSK_TOK_SHADOW_LIGHT]);
            if (!a) continue;
            sh = (sl_surf_shadow_t){ 0, 0, 0, SL_SURF_OUTLINE, o->r, o->g, o->b, a };
        } else if (in->type != SLSK_CS_CLEAR) {
            // the colour's own alpha too: a transparent shadow_dark or
            // shadow_light takes the shadow away (docs/skin-colors-plan.md)
            sl_ctl_color_t col = sl_ctl_color(&in->color, theme);
            sh.r = col.r, sh.g = col.g, sh.b = col.b;
            sh.a = (uint8_t)(((uint32_t)in->alpha * col.a + 127u) / 255u);
        }
        out->shadows[out->shadow_count++] = sh;
    }
}
