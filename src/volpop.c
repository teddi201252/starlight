#include "volpop.h"

#include "desktop.h"
#include "render/blit.h"
#include "render/pixels.h"
#include "render/skin.h"
#include "ui_sdk.h"
#include "window.h"

#include <stdio.h>

// The card: the level, the slider, mute (the sun's menu is the model: a
// raised card, 56 px from the top).
#define VP_W 76u
#define VP_H 262u
#define VP_TOP 56u
#define VP_R 24u
#define VP_REACH 24u      // its shadow
#define VP_NUM_Y 14u      // the level's line, 20 px high
#define VP_TRACK_Y 52u
#define VP_TRACK_H 140u
#define VP_TRACK_W 8u     // as SLUI's slider, upright
#define VP_KNOB 20u
#define VP_MUTE_Y 208u
#define VP_MUTE 40u

static struct {
    uint8_t open, held, hot;   // hot: mute under the mouse
    int32_t shown;             // the level as last drawn
} g_vp;

static uint32_t vp_x(const sl_ctx_t *ctx) {
    int32_t x0 = 0, x1 = 0;
    (void)sl_desk_volume_place(&x0, &x1);
    int32_t x = (x0 + x1) / 2 - (int32_t)VP_W / 2, most = (int32_t)ctx->fb.width - (int32_t)VP_W - 12;
    if (x > most) x = most;
    return x > 12 ? (uint32_t)x : 12u;
}

static int vp_on_symbol(uint32_t x, uint32_t y) {
    int32_t x0, x1;
    return y < SL_DESK_BAR_HEIGHT && sl_desk_volume_place(&x0, &x1) && (int32_t)x >= x0 - 10 && (int32_t)x < x1 + 10;
}

static int vp_in(uint32_t x, uint32_t y, uint32_t rx, uint32_t ry, uint32_t rw, uint32_t rh) {
    return x >= rx && y >= ry && x < rx + rw && y < ry + rh;
}

static int vp_on_mute(uint32_t cx, uint32_t x, uint32_t y) {
    return vp_in(x, y, cx + (VP_W - VP_MUTE) / 2u, VP_TOP + VP_MUTE_Y, VP_MUTE, VP_MUTE);
}

static void vp_dirty(sl_ctx_t *ctx) {
    uint32_t x = vp_x(ctx);
    x = x > VP_REACH ? x - VP_REACH : 0u;
    sl_dirty_add(ctx, x, VP_TOP - VP_REACH, VP_W + 2u * VP_REACH, VP_H + 2u * VP_REACH);
}

static void vp_set_open(sl_ctx_t *ctx, uint8_t open) {
    if (g_vp.open == open) return;
    g_vp.open = open;
    g_vp.held = g_vp.hot = 0u;
    vp_dirty(ctx);
    printf("starlight: volume card %s\n", open ? "open" : "closed");
}

int sl_volpop_open(void) {
    return g_vp.open;
}

uint8_t sl_volpop_held(void) {
    return g_vp.held;
}

static void vp_level_at(sl_ctx_t *ctx, uint32_t y, uint8_t save) {
    int32_t up = (int32_t)(VP_TOP + VP_TRACK_Y + VP_TRACK_H) - (int32_t)y;
    if (up < 0) up = 0;
    if (up > (int32_t)VP_TRACK_H) up = (int32_t)VP_TRACK_H;
    sl_desk_volume_set_level(ctx, (up * 100 + (int32_t)VP_TRACK_H / 2) / (int32_t)VP_TRACK_H, save);
    vp_dirty(ctx);
}

int sl_volpop_handle_click(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (!ctx) return 0;
    if (vp_on_symbol(x, y)) {
        vp_set_open(ctx, (uint8_t)!g_vp.open);
        return 1;
    }
    if (!g_vp.open) return 0;
    uint32_t cx = vp_x(ctx);
    if (!vp_in(x, y, cx, VP_TOP, VP_W, VP_H)) {
        vp_set_open(ctx, 0u);   // a click elsewhere closes it, and does nothing else
        return 1;
    }
    if (vp_on_mute(cx, x, y)) {
        sl_desk_volume_mute(ctx);
        vp_dirty(ctx);
    } else if (y >= VP_TOP + VP_TRACK_Y - VP_KNOB / 2u && y < VP_TOP + VP_TRACK_Y + VP_TRACK_H + VP_KNOB / 2u) {
        g_vp.held = 1u;   // until it is let go
        vp_level_at(ctx, y, 0u);
    }
    return 1;
}

void sl_volpop_drag(sl_ctx_t *ctx, uint32_t y) {
    if (ctx && g_vp.held) vp_level_at(ctx, y, 0u);
}

void sl_volpop_release(sl_ctx_t *ctx, uint32_t y) {
    if (!ctx || !g_vp.held) return;
    g_vp.held = 0u;
    vp_level_at(ctx, y, 1u);   // kept for the next start
    printf("starlight: volume card: %d\n", (int)sl_desk_volume_level());
}

int sl_volpop_wheel(sl_ctx_t *ctx, uint32_t x, uint32_t y, int32_t delta) {
    if (!ctx || !delta || !(vp_on_symbol(x, y) || (g_vp.open && vp_in(x, y, vp_x(ctx), VP_TOP, VP_W, VP_H)))) return 0;
    sl_desk_volume_set_level(ctx, sl_desk_volume_level() + delta * 5, 1u);
    return 1;
}

int sl_volpop_handle_key(sl_ctx_t *ctx, const peos_input_event_t *ev) {
    if (!ctx || !ev || !g_vp.open) return 0;
    int32_t step = ev->code == PEOS_KEY_UP ? 5 : ev->code == PEOS_KEY_DOWN ? -5 : 0;
    if (!step && ev->code != PEOS_KEY_ESC) return 0;
    if (!ev->pressed) return 1;
    if (step) sl_desk_volume_set_level(ctx, sl_desk_volume_level() + step, 1u);
    else vp_set_open(ctx, 0u);
    return 1;
}

int sl_volpop_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (vp_on_symbol(x, y)) return SL_CUR_HAND;
    if (!g_vp.open) return -1;
    uint32_t cx = vp_x(ctx);
    uint8_t hot = (uint8_t)vp_on_mute(cx, x, y);
    if (hot != g_vp.hot) {
        g_vp.hot = hot;
        vp_dirty(ctx);
    }
    if (!vp_in(x, y, cx, VP_TOP, VP_W, VP_H)) return -1;
    return hot || (y >= VP_TOP + VP_TRACK_Y && y < VP_TOP + VP_TRACK_Y + VP_TRACK_H) ? SL_CUR_HAND : SL_CUR_ARROW;
}

void sl_volpop_changed(sl_ctx_t *ctx) {
    if (g_vp.open && sl_desk_volume_level() != g_vp.shown) vp_dirty(ctx);
}

static void vp_draw_rect(uint32_t rx, uint32_t ry, uint32_t rw, uint32_t rh, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    uint32_t x = vp_x(ctx), y = VP_TOP, mid = x + VP_W / 2u;
    int32_t level = sl_desk_volume_level();
    const sl_ui_color_t *ink = sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY), *soft = sl_ui_runtime_color(SL_UI_COLOR_TEXT_SECONDARY);
    sl_clip_set(ctx, rx, ry, rw, rh);
    sl_target_t t = sl_target_from_ctx(ctx);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, x, y, VP_W, VP_H, VP_R);
    const slsk_entry_t *fe = sl_skin_find(&ctx->skin, "ui-15-mid");
    const slsk_font_t *f = fe ? sl_skin_font(&ctx->skin, fe) : sl_ui_ctx_face(ctx);
    if (f) {   // its digits in the middle of their line
        char s[8];
        snprintf(s, sizeof(s), "%d%%", (int)level);
        sl_text_draw(&t, f, (int32_t)mid - (int32_t)sl_text_width(f, s) / 2,
                     (int32_t)(y + VP_NUM_Y + 10u) + (f->ascent - f->descent) / 2, s, ink->r, ink->g, ink->b);
    }
    // the slider: SLUI's, upright, full from the bottom
    uint32_t ty = y + VP_TRACK_Y, up = (uint32_t)level * VP_TRACK_H / 100u, ky = ty + VP_TRACK_H - up;
    sl_ui_ctx_surface(ctx, SL_UI_SURF_INSET, mid - VP_TRACK_W / 2u, ty, VP_TRACK_W, VP_TRACK_H, VP_TRACK_W / 2u);
    if (up > VP_TRACK_W) sl_ui_ctx_surface(ctx, SL_UI_SURF_NIGHT, mid - VP_TRACK_W / 2u + 1u, ky, VP_TRACK_W - 2u, up - 1u, VP_TRACK_W / 2u - 1u);
    sl_ui_ctx_surface(ctx, g_vp.held ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED, mid - VP_KNOB / 2u, ky - VP_KNOB / 2u, VP_KNOB, VP_KNOB,
                      VP_KNOB / 2u);
    // mute: on the accent while it is
    uint8_t mute = sl_desk_volume_muted();
    uint32_t bx = mid - VP_MUTE / 2u, by = y + VP_MUTE_Y;
    sl_ui_ctx_surface(ctx, mute ? SL_UI_SURF_NIGHT : g_vp.hot ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED, bx, by, VP_MUTE, VP_MUTE, VP_MUTE / 2u);
    const slsk_entry_t *icon = sl_skin_find(&ctx->skin, "bar-volume");
    if (icon) {
        const sl_ui_color_t *c = mute ? sl_ui_runtime_color(SL_UI_COLOR_NEON) : g_vp.hot ? ink : soft;
        sl_blit_mask(&t, sl_skin_data(&ctx->skin, icon), icon->width, icon->height, icon->width, (int32_t)mid - (int32_t)icon->width / 2,
                     (int32_t)(by + VP_MUTE / 2u) - (int32_t)icon->height / 2, c->r, c->g, c->b, 255u);
    }
    sl_clip_clear(ctx);
    g_vp.shown = level;
}

void sl_volpop_render(sl_ctx_t *ctx) {
    if (!ctx || !g_vp.open) return;
    uint32_t x = vp_x(ctx);
    x = x > VP_REACH ? x - VP_REACH : 0u;
    sl_dirty_for_each_intersection(x, VP_TOP - VP_REACH, VP_W + 2u * VP_REACH, VP_H + 2u * VP_REACH, vp_draw_rect, ctx);
}
