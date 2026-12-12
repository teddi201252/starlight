// Starlight's start (docs/boot-animation-plan.md, phase 3): the sun rises,
// shrinks next to PeOS, the horizon rises, Starlight comes, and everything
// fades to the desktop, which gets ready under it meanwhile. A layer on top
// of the others, drawing only where it changes; nothing once it is over.
// No key skips it: Settings turns it off (start_animation=0), and then only
// the fade from the loading's ground is left. When the desktop is not ready
// at the fade, the row stays and the sun turns slowly until it is.
#include "intro.h"

#include <math.h>
#include <stdio.h>

#include "intro_art.h"
#include "intro_draw.h"
#include "starlight_internal.h"
#include "ui_sdk.h"

#define INTRO_TURN_NS 12000000000ull   // waiting: a turn in 12 s
// The most the start moves on from one frame to the next. A frame that comes
// later (Starlight busy: loading the apps took 1.8 s right after the first
// frame, 2026-12-11) takes it up from there instead of skipping ahead: the
// sun used to be past its rise before the second frame. Slow machines (QEMU
// without KVM, a frame in 176 ms) keep their pace.
#define INTRO_STEP_MAX_NS 120000000ull

static struct {
    int active;
    int pieces;            // 0: turned off, only the fade
    int full;              // the next frame redraws the whole screen
    uint64_t t0;           // the start's time 0 (moved on while it waited)
    uint64_t wait_since;   // waiting for the desktop: since when (0 not)
    uint64_t last_tick;    // the last frame's time
    uint64_t held_ns;      // how much later than planned, frames that came late
    intro_pics_t pics;
    intro_frame_t frame;
    intro_box_t last;      // what the last frame drew
    uint32_t frames;
    uint64_t work_ns, worst_ns, waited_ns;
    int32_t hold_ms;       // --intro-at=MS (tests): that frame, and it stays
} g_in = { .hold_ms = -1 };

static float intro_t(uint64_t now)
{
    if (g_in.hold_ms >= 0)
        return (float)g_in.hold_ms;
    return (float)((double)(now - g_in.t0) / 1e6);
}

void sl_intro_hold(int32_t ms) { g_in.hold_ms = ms; }

static void frame_now(sl_ctx_t *ctx, uint64_t now)
{
    float t = intro_t(now), turn = 0.0f;
    if (g_in.wait_since) {
        t = (float)INTRO_T_DESK_0;
        turn = (float)((double)((now - g_in.wait_since) % INTRO_TURN_NS) / (double)INTRO_TURN_NS * 2.0 * M_PI);
    }
    intro_frame_at(&g_in.frame, &g_in.pics, ctx->fb.width, ctx->fb.height, sl_ui_runtime_night(), t, turn,
                   g_in.pieces);
}

void sl_intro_init(sl_ctx_t *ctx)
{
    g_in.active = 0;
    if (!ctx || !ctx->frame || ctx->bytespp != 4u) {
        printf("starlight: start animation: not on this screen (%u bytes a pixel)\n", ctx ? ctx->bytespp : 0u);
        return;
    }
    if (g_in.hold_ms == -2) {   // --no-intro
        g_in.hold_ms = -1;
        printf("starlight: start animation: not with --no-intro (splash=0)\n");
        return;
    }
    g_in.pieces = ctx->start_animation ? 1 : 0;
    if (g_in.pieces) {
        uint64_t t = peos_time_ns();
        if (intro_pics_load(&g_in.pics)) {
            printf("starlight: start animation: its pictures do not decode, the fade alone\n");
            g_in.pieces = 0;
        } else {
            printf("starlight: start animation: pictures ready in %u ms\n",
                   (unsigned)((peos_time_ns() - t) / 1000000u));
        }
    }
    g_in.active = 1;
    g_in.full = 1;
    g_in.frames = 0;
    g_in.work_ns = g_in.worst_ns = g_in.waited_ns = g_in.held_ns = 0;
    g_in.wait_since = 0;
    // turned off: straight to the fade
    g_in.t0 = peos_time_ns() - (g_in.pieces ? 0ull : (uint64_t)INTRO_T_DESK_0 * 1000000ull);
    if (ctx->hw_cursor) (void)peos_cursor_set_visible(0);
    g_in.last_tick = peos_time_ns();
    frame_now(ctx, g_in.last_tick);
    printf("starlight: start animation %s, %s, %ux%u\n", g_in.pieces ? "on" : "off (the fade alone)",
           sl_ui_runtime_night() ? "night" : "day", (unsigned)ctx->fb.width, (unsigned)ctx->fb.height);
    if (g_in.hold_ms >= 0)
        printf("starlight: start animation held at %d ms (--intro-at)\n", (int)g_in.hold_ms);
}

int sl_intro_active(void) { return g_in.active; }

void sl_intro_paint_first(sl_ctx_t *ctx)
{
    if (!g_in.active)
        return;
    intro_draw_rect(&g_in.frame, (uint32_t *)(void *)ctx->frame, ctx->row_stride, 0, 0, ctx->fb.width,
                    ctx->fb.height);
    g_in.last = intro_frame_box(&g_in.frame);
    g_in.full = 0;
}

static void finish(sl_ctx_t *ctx, uint64_t now)
{
    g_in.active = 0;
    intro_pics_free(&g_in.pics);
    sl_dirty_mark_full();
    if (ctx->hw_cursor) (void)peos_cursor_set_visible(ctx->cursor_hidden ? 0 : 1);   // hidden by the controller's cross: stays so
    printf("starlight: start animation done: %u frames in %u ms (waited %u ms for the desktop, %u ms for late frames), "
           "a frame %u us on average, the slowest %u us\n",
           g_in.frames, (unsigned)((now - g_in.t0) / 1000000u), (unsigned)(g_in.waited_ns / 1000000u),
           (unsigned)(g_in.held_ns / 1000000u),
           g_in.frames ? (unsigned)(g_in.work_ns / g_in.frames / 1000u) : 0u, (unsigned)(g_in.worst_ns / 1000u));
}

void sl_intro_tick(sl_ctx_t *ctx)
{
    if (!g_in.active)
        return;
    uint64_t now = peos_time_ns();
    if (now - g_in.last_tick > INTRO_STEP_MAX_NS) {   // a late frame: on from where it was
        uint64_t lost = now - g_in.last_tick - INTRO_STEP_MAX_NS;
        g_in.t0 += lost;
        g_in.held_ns += lost;
        if (g_in.wait_since) g_in.wait_since += lost;
    }
    g_in.last_tick = now;
    float t = intro_t(now);
    if (g_in.wait_since) {
        if (!sl_skin_colors_busy()) {   // ready: on with the fade, from where it stopped
            g_in.waited_ns += now - g_in.wait_since;
            g_in.t0 += now - g_in.wait_since;
            g_in.wait_since = 0;
            printf("starlight: start animation: the desktop is ready, on to it\n");
        }
    } else if (t >= (float)INTRO_T_DESK_0 && g_in.pieces && sl_skin_colors_busy()) {
        g_in.wait_since = now;
        g_in.t0 = now - (uint64_t)INTRO_T_DESK_0 * 1000000ull;
        printf("starlight: start animation: waiting for the desktop\n");
    }
    if (!g_in.wait_since && intro_t(now) >= (float)INTRO_T_DESK_1) {
        finish(ctx, now);
        return;
    }
    if (g_in.hold_ms >= 0 && !g_in.full)
        return;   // a test's frame: drawn once, then nothing
    uint32_t bg = g_in.frame.bg, ink = g_in.frame.ink;
    frame_now(ctx, now);
    intro_box_t b = intro_frame_box(&g_in.frame);
    // the fade, or by day the colours going from the night's: everything changes
    if (g_in.full || g_in.frame.layer < 1.0f || g_in.frame.bg != bg || g_in.frame.ink != ink) {
        sl_dirty_mark_full();   // the fade: everything under it changes
    } else {
        intro_box_t u = b;
        if (g_in.last.x1 > g_in.last.x0) {
            if (u.x1 <= u.x0) {
                u = g_in.last;
            } else {
                if (g_in.last.x0 < u.x0) u.x0 = g_in.last.x0;
                if (g_in.last.y0 < u.y0) u.y0 = g_in.last.y0;
                if (g_in.last.x1 > u.x1) u.x1 = g_in.last.x1;
                if (g_in.last.y1 > u.y1) u.y1 = g_in.last.y1;
            }
        }
        if (u.x1 > u.x0)
            sl_dirty_add(ctx, (uint32_t)u.x0, (uint32_t)u.y0, (uint32_t)(u.x1 - u.x0), (uint32_t)(u.y1 - u.y0));
    }
    g_in.full = 0;
    g_in.last = b;
}

void sl_intro_wake(void)
{
    if (g_in.active && g_in.hold_ms < 0)
        sl_wake_at(peos_time_ns() + SL_WAKE_FRAME_NS);
}

static void draw_part(uint32_t x, uint32_t y, uint32_t w, uint32_t h, void *userdata)
{
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    intro_draw_rect(&g_in.frame, (uint32_t *)(void *)ctx->frame, ctx->row_stride, x, y, w, h);
}

void sl_intro_render(sl_ctx_t *ctx)
{
    if (!g_in.active || !ctx)
        return;
    uint64_t t = peos_time_ns();
    sl_dirty_for_each_intersection(0u, 0u, ctx->fb.width, ctx->fb.height, draw_part, ctx);
    uint64_t took = peos_time_ns() - t;
    g_in.work_ns += took;
    if (took > g_in.worst_ns)
        g_in.worst_ns = took;
    g_in.frames++;
}
