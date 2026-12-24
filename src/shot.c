// The screenshot tool (docs/release-1.0.0-plan.md, phase 15; design/schermate):
// see shot.h.
//
// At Caps+F the screen is frozen: the frame composed before the tool shows
// is copied (sl_shot_frame, before the pointer is drawn on it) and from then
// on the tool draws that copy, so what is saved is what was on the screen
// when the keys were pressed. The box starts in the middle; a corner dragged
// moves its two sides, a press inside moves the box. Each corner has a cord
// to its screen corner: a quadratic curve whose middle is pushed sideways
// by a damped spring (d'' = -K d - C d'), kicked by the corner's motion
// across the cord. While a cord swings the next frame is asked for
// (sl_shot_wake); at rest nothing is drawn again.
//
// The bar chooses Photo or Video (phase 17; it opens on Photo). With Video
// it has the two sounds, and Enter starts a recording of the box (rec.c).
#include "shot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_host.h"
#include "desktop.h"
#include "i18n.h"
#include "clipboard.h"
#include "notify.h"
#include "peos/peos.h"
#include "peos/png.h"
#include "rec.h"
#include "render/blit.h"
#include "render/pixels.h"
#include "starlight_internal.h"
#include "ui_sdk.h"

#define SHOT_DIR "/pictures"
#define SHOT_VIEWER "/system/apps/orion.app"
#define HANDLE 22u        // a corner's handle (the design's 22 px)
#define DOT 10u           // its dot in the accent
#define GRAB 16           // how near a corner a press takes it
#define MIN_SIDE 16       // the smallest box
#define BAR_W_PHOTO 506u
#define BAR_W_VIDEO 622u
#define BAR_PAD 8u
#define BAR_STEP 10u      // between its things
#define SEG_W 160u        // Photo | Video
#define HALF_W 78u
#define HALF_H 32u
#define BAR_H 52u
#define BAR_GAP 18u
#define BTN_H 36u
#define CORD_SEGS 24      // a cord drawn as this many pieces
#define SPRING_K 90.0f    // the cord's spring back to how it hangs (about 1.5 swings a second)
#define SPRING_C 5.0f     // its damping
#define SAG 0.12f         // a cord at rest hangs slack: its middle this much of its length lower
#define SAG_MAX 110.0f    // at most this many pixels
#define LAG 0.45f         // the middle lags behind the corner's move (it swings after)
#define TAUT 0.9f         // a cord pulled longer goes taut: its sag taken up by the growth

enum { OFF = 0, FREEZE = 1, OPEN = 2 };
enum { DRAG_NONE = -1, DRAG_MOVE = 4 };   // 0..3: a corner (TL, TR, BL, BR)
enum { BTN_NONE = 0, BTN_CANCEL, BTN_TAKE, BTN_PHOTO, BTN_VIDEO, BTN_SYSTEM, BTN_MIC };

static struct {
    int state;
    int whole;
    int video;                // the bar on Video
    uint32_t sound;           // SL_REC_*: what the video hears
    uint8_t *frozen;          // the screen as it was (the frame's bytes and stride)
    size_t stride;
    uint32_t w, h;
    int32_t x0, y0, x1, y1;   // the box, x1 and y1 past it
    int drag;
    int32_t grab_dx, grab_dy;
    int hover;                // BTN_*
    uint8_t repaint;          // the whole screen again at the next frame (asked after one was composed)
    float ox[4], oy[4];       // each cord's middle, off the straight line between its ends
    float vx[4], vy[4];       // and its speed
    float len[4];             // its length when it last moved
    int32_t hx[4], hy[4];     // the corners when the cords last moved
    uint64_t last_ns;
    const slsk_font_t *ui, *mono, *small;
} g = { .drag = DRAG_NONE };

static float sqrt_f(float v);

int sl_shot_active(void) { return g.state != OFF; }

static void corner(int i, int32_t *x, int32_t *y) {
    *x = (i & 1) ? g.x1 : g.x0;
    *y = (i & 2) ? g.y1 : g.y0;
}

static void screen_corner(int i, int32_t *x, int32_t *y) {
    *x = (i & 1) ? (int32_t)g.w : 0;
    *y = (i & 2) ? (int32_t)g.h : 0;
}

static int fonts(sl_ctx_t *ctx) {
    static uint32_t seen;
    if (sl_skin_stale(&seen)) g.ui = NULL;
    if (g.ui) return 1;
    if (!ctx->skin_loaded) return 0;
    const slsk_entry_t *a = sl_skin_find(&ctx->skin, "ui-14"), *b = sl_skin_find(&ctx->skin, "mono-13"),
                       *c = sl_skin_find(&ctx->skin, "mono-11");
    if (!a || !b || !c) return 0;
    g.ui = sl_skin_font(&ctx->skin, a);
    g.mono = sl_skin_font(&ctx->skin, b);
    g.small = sl_skin_font(&ctx->skin, c);
    return 1;
}

static void close_tool(void) {
    free(g.frozen);
    g.frozen = NULL;
    g.state = OFF;
    g.drag = DRAG_NONE;
    g.hover = BTN_NONE;
    g.repaint = 1u;   // the live screen again
    sl_dirty_mark_full();
    sl_wake_at(peos_time_ns());
}

void sl_shot_start(sl_ctx_t *ctx, int whole) {
    if (!ctx || g.state != OFF || !ctx->frame || ctx->bytespp != 4u) return;
    g.state = FREEZE;   // the next composed frame, without the tool, is the picture
    g.whole = whole;
    g.video = 0;              // always on Photo: Caps+F and Enter take a picture
    g.sound = SL_REC_SYSTEM;  // the microphone only when asked
    printf("starlight: screenshot: %s\n", whole ? "the whole screen" : "choose a box");
    sl_dirty_mark_full();
}

// ---- saving -------------------------------------------------------------------------------

static void save(sl_ctx_t *ctx, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    uint32_t w = (uint32_t)(x1 - x0), h = (uint32_t)(y1 - y0);
    uint8_t *rgba = malloc((size_t)w * h * 4u);
    char path[96], name[48], text[160];
    int ok = 0;
    uint64_t fnv = 1469598103934665603ull;   // the pixels' print, R G B row by row (make test-screenshot checks it)
    if (rgba) {
        for (uint32_t y = 0; y < h; y++) {   // B G R X -> R G B A
            const uint8_t *s = g.frozen + (size_t)(y0 + (int32_t)y) * g.stride + (size_t)x0 * 4u;
            uint8_t *o = rgba + (size_t)y * w * 4u;
            for (uint32_t x = 0; x < w; x++, s += 4, o += 4) {
                o[0] = s[2], o[1] = s[1], o[2] = s[0], o[3] = 255u;
                for (int k = 0; k < 3; k++) fnv = (fnv ^ o[k]) * 1099511628211ull;
            }
        }
        struct tm tm;
        sl_desk_local_tm(ctx, &tm);
        snprintf(name, sizeof(name), "%04d-%02d-%02d %02d-%02d-%02d.png", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                 tm.tm_hour, tm.tm_min, tm.tm_sec);
        snprintf(path, sizeof(path), SHOT_DIR "/%s", name);
        uint8_t *png = NULL;
        size_t len = 0;
        (void)peos_mkdir_p(SHOT_DIR, strlen(SHOT_DIR));
        if (peos_png_encode(rgba, w, h, &png, &len) == PEOS_PNG_OK &&
            peos_write_file(path, strlen(path), png, len, PEOS_O_CREAT | PEOS_O_TRUNC | PEOS_O_WRITE) >= 0)
            ok = 1;
        free(png);
        // On the clipboard too, ready for Caps+S (phase 16): R G B A -> 0xAARRGGBB
        uint32_t *px = (uint32_t *)(void *)rgba;
        for (size_t i = 0; i < (size_t)w * h; i++) {
            uint32_t v = px[i];
            px[i] = (v & 0xFF00FF00u) | (v & 0xFFu) << 16 | ((v >> 16) & 0xFFu);
        }
        (void)sl_clipboard_set_image(px, w, h, sl_tr("clip.screenshot"));
        free(rgba);
    }
    if (ok) {
        printf("starlight: screenshot saved %s, %ux%u at %d,%d, rgb %016llx\n", path, (unsigned)w, (unsigned)h, (int)x0,
               (int)y0, (unsigned long long)fnv);
        snprintf(text, sizeof(text), sl_tr("shot.saved_text"), path);
        sl_notify_post_open(ctx, sl_tr("shot.saved"), text, path, SHOT_VIEWER);
    } else {
        printf("starlight: screenshot not saved (%ux%u)\n", (unsigned)w, (unsigned)h);
        sl_notify_post(ctx, sl_tr("shot.saved"), sl_tr("shot.failed"));
    }
}

void sl_shot_frame(sl_ctx_t *ctx) {
    if (g.state != FREEZE || !ctx || !ctx->frame) return;
    g.w = ctx->fb.width;
    g.h = ctx->fb.height;
    g.stride = ctx->row_stride;
    g.frozen = malloc(g.stride * g.h);
    if (!g.frozen) {
        g.state = OFF;
        return;
    }
    memcpy(g.frozen, ctx->frame, g.stride * g.h);
    if (g.whole) {
        save(ctx, 0, 0, (int32_t)g.w, (int32_t)g.h);
        close_tool();
        return;
    }
    // the box in the middle, as the design's (7/16 of the screen)
    uint32_t bw = g.w * 7u / 16u, bh = g.h * 7u / 16u;
    g.x0 = (int32_t)((g.w - bw) / 2u);
    g.y0 = (int32_t)((g.h - bh) / 2u) - (int32_t)(BAR_H / 2u);
    g.x1 = g.x0 + (int32_t)bw;
    g.y1 = g.y0 + (int32_t)bh;
    for (int i = 0; i < 4; i++) {   // hanging slack, at rest
        int32_t cx, cy, sx, sy;
        corner(i, &cx, &cy);
        screen_corner(i, &sx, &sy);
        float dx = (float)(sx - cx), dy = (float)(sy - cy);
        g.len[i] = sqrt_f(dx * dx + dy * dy);
        g.ox[i] = 0.0f;
        g.oy[i] = g.len[i] * SAG < SAG_MAX ? g.len[i] * SAG : SAG_MAX;
        g.vx[i] = g.vy[i] = 0.0f;
        g.hx[i] = cx;
        g.hy[i] = cy;
    }
    g.last_ns = peos_time_ns();
    g.state = OPEN;
    g.repaint = 1u;          // the frame is composed: the next one draws it all
    sl_wake_at(g.last_ns);   // the tool on the screen at once, not at the next input
}

// ---- the cords ---------------------------------------------------------------------------------

static float sqrt_f(float v) {
    if (v <= 0.0f) return 0.0f;
    float x = v > 1.0f ? v * 0.5f : 1.0f;
    for (int i = 0; i < 12; i++) x = 0.5f * (x + v / x);
    return x;
}

static float abs_f(float v) { return v < 0.0f ? -v : v; }

// The cords, by the time since the last frame: 1 while any moves. At rest a
// cord hangs slack, its middle SAG of its length below the straight line;
// a corner that moves leaves the middle behind (it swings after it), and a
// cord pulled longer goes taut for a moment; a damped spring brings each
// back to hanging.
static int springs(void) {
    uint64_t now = peos_time_ns();
    float dt = (float)(now - g.last_ns) / 1e9f;
    g.last_ns = now;
    if (dt > 0.05f) dt = 0.05f;   // after a pause: one step, not a jump
    int moving = 0;
    for (int i = 0; i < 4; i++) {
        int32_t cx, cy, sx, sy;
        corner(i, &cx, &cy);
        screen_corner(i, &sx, &sy);
        float dx = (float)(sx - cx), dy = (float)(sy - cy), len = sqrt_f(dx * dx + dy * dy);
        float rest = len * SAG < SAG_MAX ? len * SAG : SAG_MAX;
        // the corner's move: the middle (half way) stays behind
        float mx = (float)(cx - g.hx[i]), my = (float)(cy - g.hy[i]);
        g.hx[i] = cx;
        g.hy[i] = cy;
        g.ox[i] -= mx * 0.5f * LAG;
        g.oy[i] -= my * 0.5f * LAG;
        // longer: taut, the sag taken up
        float grew = len - g.len[i];
        g.len[i] = len;
        if (grew > 0.0f) g.oy[i] -= grew * TAUT;
        if (g.oy[i] < 0.0f && grew > 0.0f) g.oy[i] *= 0.5f;   // taut is straight, not bent up
        float lim = len * 0.3f;
        if (g.ox[i] > lim) g.ox[i] = lim;
        if (g.ox[i] < -lim) g.ox[i] = -lim;
        if (g.oy[i] > rest + lim) g.oy[i] = rest + lim;
        if (g.oy[i] < -lim) g.oy[i] = -lim;
        // a few small steps: steady at any frame rate
        for (int s = 0; s < 4; s++) {
            float h = dt / 4.0f;
            g.vx[i] += (-SPRING_K * g.ox[i] - SPRING_C * g.vx[i]) * h;
            g.vy[i] += (-SPRING_K * (g.oy[i] - rest) - SPRING_C * g.vy[i]) * h;
            g.ox[i] += g.vx[i] * h;
            g.oy[i] += g.vy[i] * h;
        }
        if (abs_f(g.ox[i]) < 0.3f && abs_f(g.oy[i] - rest) < 0.3f && abs_f(g.vx[i]) < 3.0f && abs_f(g.vy[i]) < 3.0f) {
            g.ox[i] = 0.0f, g.oy[i] = rest, g.vx[i] = g.vy[i] = 0.0f;
        } else {
            moving = 1;
        }
    }
    return moving;
}

// Before the frame is laid out: the springs move on; while one swings, the
// screen is drawn again (the cords cross it) and the next frame is asked for.
void sl_shot_wake(void) {
    if (g.repaint) {   // asked after a frame was composed: this one
        g.repaint = 0u;
        sl_dirty_mark_full();
    }
    if (g.state == FREEZE) sl_wake_at(peos_time_ns());   // the frame that freezes the screen
    if (g.state != OPEN) return;
    if (springs()) {
        sl_dirty_mark_full();
        sl_wake_at(peos_time_ns() + SL_WAKE_FRAME_NS);
    }
}

// A piece of a cord, `r` px around it, antialiased, in the clip.
static void segment(sl_ctx_t *ctx, int32_t cx, int32_t cy, int32_t cw, int32_t ch, float x1, float y1, float x2,
                    float y2, float r, const uint8_t rgb[3]) {
    static uint8_t cov[512];
    float reach = r + 1.0f;
    int32_t bx0 = (int32_t)((x1 < x2 ? x1 : x2) - reach), bx1 = (int32_t)((x1 > x2 ? x1 : x2) + reach) + 1;
    int32_t by0 = (int32_t)((y1 < y2 ? y1 : y2) - reach), by1 = (int32_t)((y1 > y2 ? y1 : y2) + reach) + 1;
    if (bx0 < cx) bx0 = cx;
    if (by0 < cy) by0 = cy;
    if (bx1 > cx + cw) bx1 = cx + cw;
    if (by1 > cy + ch) by1 = cy + ch;
    if (bx1 <= bx0 || by1 <= by0 || bx1 - bx0 > (int32_t)sizeof(cov)) return;
    float dx = x2 - x1, dy = y2 - y1, len2 = dx * dx + dy * dy;
    for (int32_t y = by0; y < by1; y++) {
        float py = (float)y + 0.5f;
        int any = 0;
        for (int32_t x = bx0; x < bx1; x++) {
            float px = (float)x + 0.5f;
            float t = len2 > 0.0f ? ((px - x1) * dx + (py - y1) * dy) / len2 : 0.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            float qx = x1 + t * dx - px, qy = y1 + t * dy - py;
            float c = r + 0.5f - sqrt_f(qx * qx + qy * qy);
            if (c > 1.0f) c = 1.0f;
            cov[x - bx0] = c <= 0.0f ? 0u : (uint8_t)(c * 255.0f + 0.5f);
            any |= cov[x - bx0] != 0u;
        }
        if (any) sl_blend_coverage_row(ctx, bx0, y, cov, (uint32_t)(bx1 - bx0), rgb[0], rgb[1], rgb[2]);
    }
}

static void cord(sl_ctx_t *ctx, int32_t cx, int32_t cy, int32_t cw, int32_t ch, int i, const uint8_t rgb[3]) {
    int32_t ax, ay, bx, by;
    corner(i, &ax, &ay);
    screen_corner(i, &bx, &by);
    float dx = (float)(bx - ax), dy = (float)(by - ay), len = sqrt_f(dx * dx + dy * dy);
    if (len < 2.0f) return;
    // the control point twice the offset from the middle: the curve's middle is the offset
    float qx = ((float)ax + (float)bx) * 0.5f + 2.0f * g.ox[i], qy = ((float)ay + (float)by) * 0.5f + 2.0f * g.oy[i];
    float px = (float)ax, py = (float)ay;
    for (int s = 1; s <= CORD_SEGS; s++) {
        float t = (float)s / CORD_SEGS, u = 1.0f - t;
        float x = u * u * (float)ax + 2.0f * u * t * qx + t * t * (float)bx;
        float y = u * u * (float)ay + 2.0f * u * t * qy + t * t * (float)by;
        segment(ctx, cx, cy, cw, ch, px, py, x, y, 0.9f, rgb);
        px = x;
        py = y;
    }
}

// ---- the layout -------------------------------------------------------------------------------

typedef struct {
    uint32_t x, y;                        // the bar
    uint32_t w;
    uint32_t seg_x, sys_x, mic_x;         // the two sounds: with Video
    uint32_t size_x0, size_x1;            // the size is written in the middle of this
    uint32_t cancel_x, take_x, cancel_w, take_w, btn_y;
} bar_t;

static void bar_layout(bar_t *b) {
    b->w = g.video ? BAR_W_VIDEO : BAR_W_PHOTO;
    int32_t bx = (g.x0 + g.x1) / 2 - (int32_t)b->w / 2;
    int32_t by = g.y1 + (int32_t)BAR_GAP;
    if (by + (int32_t)BAR_H > (int32_t)g.h - 8) by = g.y0 - (int32_t)BAR_GAP - (int32_t)BAR_H;   // no room under: over it
    if (by < 8) by = g.y1 - (int32_t)BAR_GAP - (int32_t)BAR_H;                                     // nor over: inside
    if (bx < 8) bx = 8;
    if (bx + (int32_t)b->w > (int32_t)g.w - 8) bx = (int32_t)g.w - 8 - (int32_t)b->w;
    b->x = (uint32_t)bx;
    b->y = (uint32_t)by;
    b->take_w = g.video ? 134u : 104u;
    b->cancel_w = 110u;
    b->take_x = b->x + b->w - BAR_PAD - b->take_w;
    b->cancel_x = b->take_x - BAR_STEP - b->cancel_w;
    b->mic_x = b->cancel_x - BAR_STEP - BTN_H;
    b->sys_x = b->mic_x - BAR_STEP - BTN_H;
    b->seg_x = b->x + BAR_PAD;
    b->size_x0 = b->seg_x + SEG_W + BAR_STEP;
    b->size_x1 = (g.video ? b->sys_x : b->cancel_x) - BAR_STEP;
    b->btn_y = b->y + (BAR_H - BTN_H) / 2u;
}

static int in(uint32_t px, uint32_t py, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    return px >= x && px < x + w && py >= y && py < y + h;
}

static int button_at(uint32_t x, uint32_t y) {
    bar_t b;
    bar_layout(&b);
    if (in(x, y, b.take_x, b.btn_y, b.take_w, BTN_H)) return BTN_TAKE;
    if (in(x, y, b.cancel_x, b.btn_y, b.cancel_w, BTN_H)) return BTN_CANCEL;
    if (in(x, y, b.seg_x, b.btn_y, SEG_W / 2u, BTN_H)) return BTN_PHOTO;
    if (in(x, y, b.seg_x + SEG_W / 2u, b.btn_y, SEG_W / 2u, BTN_H)) return BTN_VIDEO;
    if (g.video && in(x, y, b.sys_x, b.btn_y, BTN_H, BTN_H)) return BTN_SYSTEM;
    if (g.video && in(x, y, b.mic_x, b.btn_y, BTN_H, BTN_H)) return BTN_MIC;
    return BTN_NONE;
}

static int corner_at(uint32_t x, uint32_t y) {
    for (int i = 0; i < 4; i++) {
        int32_t cx, cy;
        corner(i, &cx, &cy);
        int32_t dx = (int32_t)x - cx, dy = (int32_t)y - cy;
        if (dx >= -GRAB && dx <= GRAB && dy >= -GRAB && dy <= GRAB) return i;
    }
    return -1;
}

static int inside(uint32_t x, uint32_t y) {
    return (int32_t)x >= g.x0 && (int32_t)x < g.x1 && (int32_t)y >= g.y0 && (int32_t)y < g.y1;
}

int sl_shot_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    (void)ctx;
    if (g.state == OFF) return -1;
    if (g.state != OPEN) return SL_CUR_ARROW;
    int c = g.drag >= 0 && g.drag < 4 ? g.drag : corner_at(x, y);
    if (c >= 0) return (c == 0 || c == 3) ? SL_CUR_RESIZE_NWSE : SL_CUR_RESIZE_NESW;
    if (button_at(x, y)) return SL_CUR_HAND;
    if (g.drag == DRAG_MOVE || inside(x, y)) return SL_CUR_MOVE;
    return SL_CUR_ARROW;
}

// ---- input --------------------------------------------------------------------------------------

static void take(sl_ctx_t *ctx) {
    int32_t x0 = g.x0, y0 = g.y0, x1 = g.x1, y1 = g.y1;
    if (g.video) {   // the live screen again, and from this very frame the recording
        close_tool();
        sl_rec_start(ctx, x0, y0, x1, y1, g.sound);
        return;
    }
    save(ctx, x0, y0, x1, y1);
    close_tool();
}

static void clamp_box(void) {
    int32_t W = (int32_t)g.w, H = (int32_t)g.h;
    if (g.x0 < 0) g.x0 = 0;
    if (g.y0 < 0) g.y0 = 0;
    if (g.x1 > W) g.x1 = W;
    if (g.y1 > H) g.y1 = H;
}

static void drag_to(int32_t x, int32_t y) {
    int32_t W = (int32_t)g.w, H = (int32_t)g.h;
    if (g.drag == DRAG_MOVE) {
        int32_t bw = g.x1 - g.x0, bh = g.y1 - g.y0;
        int32_t nx = x - g.grab_dx, ny = y - g.grab_dy;
        if (nx < 0) nx = 0;
        if (ny < 0) ny = 0;
        if (nx + bw > W) nx = W - bw;
        if (ny + bh > H) ny = H - bh;
        g.x0 = nx, g.y0 = ny, g.x1 = nx + bw, g.y1 = ny + bh;
        return;
    }
    // the pointer stops at the screen's last pixel: the side is past it (the whole screen)
    if (x >= W - 1) x = W;
    if (y >= H - 1) y = H;
    // a corner: its two sides, never past the opposite ones
    if (g.drag & 1) g.x1 = x > g.x0 + MIN_SIDE ? x : g.x0 + MIN_SIDE;
    else g.x0 = x < g.x1 - MIN_SIDE ? x : g.x1 - MIN_SIDE;
    if (g.drag & 2) g.y1 = y > g.y0 + MIN_SIDE ? y : g.y0 + MIN_SIDE;
    else g.y0 = y < g.y1 - MIN_SIDE ? y : g.y1 - MIN_SIDE;
    clamp_box();
}

void sl_shot_input(sl_ctx_t *ctx, const sl_input_frame_t *in_) {
    if (!ctx || !in_ || g.state != OPEN) return;
    for (uint8_t i = 0; i < in_->key_event_count; i++) {
        const peos_input_event_t *ev = &in_->key_events[i];
        if (!ev->pressed) continue;
        if (ev->code == PEOS_KEY_ESC) {
            printf("starlight: screenshot cancelled\n");
            close_tool();
            return;
        }
        if (ev->code == PEOS_KEY_ENTER || ev->code == PEOS_KEY_KP_ENTER) {
            take(ctx);
            return;
        }
    }
    uint32_t x = ctx->cursor_x, y = ctx->cursor_y;
    if (in_->mouse_left_pressed) {
        int b = button_at(x, y);
        if (b == BTN_TAKE) {
            take(ctx);
            return;
        }
        if (b == BTN_CANCEL) {
            printf("starlight: screenshot cancelled\n");
            close_tool();
            return;
        }
        int c = corner_at(x, y);
        if (b) {   // the bar over the box (a box as tall as the screen): its button, below
        } else if (c >= 0) {
            g.drag = c;
        } else if (inside(x, y)) {
            g.drag = DRAG_MOVE;
            g.grab_dx = (int32_t)x - g.x0;
            g.grab_dy = (int32_t)y - g.y0;
        }
    }
    int changed = 0;
    if (in_->mouse_left_pressed) {
        int b = button_at(x, y);
        if (b == BTN_PHOTO || b == BTN_VIDEO) g.video = b == BTN_VIDEO;
        if (b == BTN_SYSTEM) g.sound ^= SL_REC_SYSTEM;
        if (b == BTN_MIC) g.sound ^= SL_REC_MIC;
        if (b >= BTN_PHOTO) {
            changed = 1;
            printf("starlight: screenshot bar: %s, sound%s%s\n", g.video ? "video" : "photo",
                   (g.sound & SL_REC_SYSTEM) ? " system" : "", (g.sound & SL_REC_MIC) ? " microphone" : "");
        }
    }
    if (g.drag != DRAG_NONE && (in_->mouse_moved || in_->mouse_left_pressed || in_->mouse_left_released)) {
        drag_to((int32_t)x, (int32_t)y);
        changed = 1;
    }
    if (in_->mouse_left_released && g.drag != DRAG_NONE) {
        printf("starlight: screenshot box %d,%d %dx%d\n", (int)g.x0, (int)g.y0, (int)(g.x1 - g.x0), (int)(g.y1 - g.y0));
        g.drag = DRAG_NONE;
    }
    int hover = button_at(x, y);
    if (hover != g.hover) {
        g.hover = hover;
        changed = 1;
    }
    if (changed) {
        sl_dirty_mark_full();
        sl_wake_at(peos_time_ns() + SL_WAKE_FRAME_NS);
    }
}

// ---- drawing ------------------------------------------------------------------------------------

static void text_mid(sl_ctx_t *ctx, const slsk_font_t *f, int32_t x, int32_t cy, const char *s, const uint8_t rgb[3]) {
    sl_target_t t = sl_target_from_ctx(ctx);
    sl_text_draw(&t, f, x, cy + (f->ascent - f->descent) / 2, s, rgb[0], rgb[1], rgb[2]);
}

static void tok_rgb(sl_ui_color_token_t tok, uint8_t rgb[3]) {
    const sl_ui_color_t *c = sl_ui_runtime_color(tok);
    rgb[0] = c->r, rgb[1] = c->g, rgb[2] = c->b;
}

// A button: its surface, its word and its key, both in the middle.
static void button(sl_ctx_t *ctx, uint32_t x, uint32_t y, uint32_t w, int primary, int hover, int dot, const char *word,
                   const char *key) {
    uint8_t ink[3], dim[3];
    if (primary) {
        sl_ui_ctx_surface(ctx, hover ? SL_UI_SURF_NIGHT_GLOW : SL_UI_SURF_NIGHT, x, y, w, BTN_H, BTN_H / 2u);
        sl_ui_night_ink(ink);
    } else {
        sl_ui_ctx_surface(ctx, hover ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED, x, y, w, BTN_H, BTN_H / 2u);
        tok_rgb(SL_UI_COLOR_TEXT_PRIMARY, ink);
    }
    for (int k = 0; k < 3; k++) dim[k] = ink[k];
    uint32_t ww = sl_text_width(g.ui, word), kw = sl_text_width(g.small, key), tw = ww + 10u + kw + (dot ? 9u + 10u : 0u);
    int32_t tx = (int32_t)(x + (w > tw ? (w - tw) / 2u : 0u)), cy = (int32_t)(y + BTN_H / 2u);
    if (dot) {   // "record"
        uint8_t red[3];
        sl_rec_red(primary, red);
        sl_rec_shape(ctx, (float)tx + 4.5f, (float)cy, 4.5f, 4.5f, 4.5f, 0.0f, red);
        tx += 9 + 10;
    }
    text_mid(ctx, g.ui, tx, cy, word, ink);
    text_mid(ctx, g.small, tx + (int32_t)ww + 10, cy, key, dim);
}

static void icon(sl_ctx_t *ctx, const char *name, int32_t x, int32_t cy, const uint8_t rgb[3]) {
    const slsk_entry_t *e = sl_skin_find(&ctx->skin, name);
    sl_target_t t = sl_target_from_ctx(ctx);
    if (e) sl_blit_mask(&t, sl_skin_data(&ctx->skin, e), e->width, e->height, e->width, x, cy - (int32_t)e->height / 2, rgb[0], rgb[1], rgb[2], 255u);
}

// Photo or Video: a half of the choice, its icon (16) and its word.
static void half(sl_ctx_t *ctx, uint32_t x, uint32_t y, int on, int hover, const char *mask, const char *word) {
    uint8_t ink[3];
    tok_rgb(SL_UI_COLOR_TEXT_PRIMARY, ink);
    if (on) {
        sl_ui_ctx_surface(ctx, hover ? SL_UI_SURF_NIGHT_GLOW : SL_UI_SURF_NIGHT_FLAT, x, y, HALF_W, HALF_H, HALF_H / 2u);
        sl_ui_night_ink(ink);
    } else if (hover) {   // lit, with no shadow on the other half
        sl_surf_style_t st = { 0xF2, 0xF5, 0xF9, 0, { { 0 } } };
        if (sl_ui_runtime_night()) st.fill_r = 0x2Fu, st.fill_g = 0x3Au, st.fill_b = 0x52u;
        sl_skin_style("shot-half-hi", &st);
        uint8_t rgb[3] = { st.fill_r, st.fill_g, st.fill_b };
        int square = !strcmp(sl_skin_metric_word(&ctx->skin, "controls", "radius", "auto"), "0");
        sl_rec_shape(ctx, (float)x + HALF_W / 2.0f, (float)y + HALF_H / 2.0f, HALF_W / 2.0f, HALF_H / 2.0f, square ? 0.0f : HALF_H / 2.0f, 0.0f, rgb);
    }
    int32_t tw = (int32_t)sl_text_width(g.ui, word), tx = (int32_t)x + ((int32_t)HALF_W - 16 - 7 - tw) / 2, cy = (int32_t)(y + HALF_H / 2u);
    icon(ctx, mask, tx, cy, ink);
    text_mid(ctx, g.ui, tx + 16 + 7, cy, word, ink);
}

// One of the sounds: lit when recorded, else its icon crossed out.
static void sound(sl_ctx_t *ctx, uint32_t x, uint32_t y, int on, int hover, const char *mask, const char *mask_off) {
    uint8_t ink[3];
    if (on) sl_ui_night_ink(ink);
    else tok_rgb(SL_UI_COLOR_TEXT_SECONDARY, ink);
    sl_ui_ctx_surface(ctx, on ? (hover ? SL_UI_SURF_NIGHT_GLOW : SL_UI_SURF_NIGHT_FLAT) : (hover ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED),
                      x, y, BTN_H, BTN_H, BTN_H / 2u);
    icon(ctx, on ? mask : mask_off, (int32_t)x + ((int32_t)BTN_H - 18) / 2, (int32_t)(y + BTN_H / 2u), ink);
}

static void draw_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, void *userdata) {
    sl_ctx_t *ctx = userdata;
    sl_clip_set(ctx, x, y, w, h);
    // the screen as it was
    for (uint32_t r = y; r < y + h && r < g.h; r++)
        memcpy(ctx->frame + (size_t)r * ctx->row_stride + (size_t)x * 4u, g.frozen + (size_t)r * g.stride + (size_t)x * 4u,
               (size_t)(x + w > g.w ? g.w - x : w) * 4u);
    // dimmed outside the box
    uint8_t veil[3];
    sl_ui_veil_rgb(veil);
    uint8_t a = sl_ui_runtime_night() ? 185u : 107u;   // at night the screen is dark already: more veil to see it
    uint32_t W = g.w, H = g.h, bx0 = (uint32_t)g.x0, by0 = (uint32_t)g.y0, bx1 = (uint32_t)g.x1, by1 = (uint32_t)g.y1;
    sl_fill_rect_a(ctx, 0, 0, W, by0, veil[0], veil[1], veil[2], a);
    sl_fill_rect_a(ctx, 0, by1, W, H - by1, veil[0], veil[1], veil[2], a);
    sl_fill_rect_a(ctx, 0, by0, bx0, by1 - by0, veil[0], veil[1], veil[2], a);
    sl_fill_rect_a(ctx, bx1, by0, W - bx1, by1 - by0, veil[0], veil[1], veil[2], a);
    // the cords, the box's line, in the accent
    uint8_t acc[3];
    tok_rgb(SL_UI_COLOR_NEON, acc);
    for (int i = 0; i < 4; i++) cord(ctx, (int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h, i, acc);
    sl_fill_rect(ctx, bx0, by0, bx1 - bx0, 2u, acc[0], acc[1], acc[2]);
    sl_fill_rect(ctx, bx0, by1 - 2u, bx1 - bx0, 2u, acc[0], acc[1], acc[2]);
    sl_fill_rect(ctx, bx0, by0, 2u, by1 - by0, acc[0], acc[1], acc[2]);
    sl_fill_rect(ctx, bx1 - 2u, by0, 2u, by1 - by0, acc[0], acc[1], acc[2]);
    // the corners: the skin's raised surface, the accent's dot
    for (int i = 0; i < 4; i++) {
        int32_t cx, cy;
        corner(i, &cx, &cy);
        int32_t hx = cx - (int32_t)HANDLE / 2, hy = cy - (int32_t)HANDLE / 2;
        if (hx < 0) hx = 0;
        if (hy < 0) hy = 0;
        sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, (uint32_t)hx, (uint32_t)hy, HANDLE, HANDLE, HANDLE / 2u);
        sl_ui_ctx_surface(ctx, SL_UI_SURF_NEON_DOT, (uint32_t)hx + (HANDLE - DOT) / 2u, (uint32_t)hy + (HANDLE - DOT) / 2u, DOT, DOT,
                          DOT / 2u);
    }
    // the bar: Foto or Video, the size, the sounds, Annulla, Scatta or Registra
    bar_t b;
    bar_layout(&b);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, b.x, b.y, b.w, BAR_H, BAR_H / 2u);
    char size[32];
    snprintf(size, sizeof(size), "%d \xC3\x97 %d", (int)(g.x1 - g.x0), (int)(g.y1 - g.y0));
    uint8_t ink[3];
    tok_rgb(SL_UI_COLOR_TEXT_PRIMARY, ink);
    uint32_t sw = sl_text_width(g.mono, size), room = b.size_x1 - b.size_x0;
    text_mid(ctx, g.mono, (int32_t)(b.size_x0 + (room > sw ? (room - sw) / 2u : 0u)), (int32_t)(b.y + BAR_H / 2u), size, ink);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_INSET, b.seg_x, b.btn_y, SEG_W, BTN_H, BTN_H / 2u);
    half(ctx, b.seg_x + 2u, b.btn_y + 2u, !g.video, g.hover == BTN_PHOTO, "shot-photo", sl_tr("shot.photo"));
    half(ctx, b.seg_x + 2u + HALF_W, b.btn_y + 2u, g.video, g.hover == BTN_VIDEO, "shot-video", sl_tr("shot.video"));
    if (g.video) {
        sound(ctx, b.sys_x, b.btn_y, (g.sound & SL_REC_SYSTEM) != 0u, g.hover == BTN_SYSTEM, "shot-sys", "shot-sys-off");
        sound(ctx, b.mic_x, b.btn_y, (g.sound & SL_REC_MIC) != 0u, g.hover == BTN_MIC, "shot-mic", "shot-mic-off");
    }
    button(ctx, b.cancel_x, b.btn_y, b.cancel_w, 0, g.hover == BTN_CANCEL, 0, sl_tr("shot.cancel"), "Esc");
    button(ctx, b.take_x, b.btn_y, b.take_w, 1, g.hover == BTN_TAKE, g.video, sl_tr(g.video ? "shot.record" : "shot.take"), sl_tr("shot.key_take"));
    sl_clip_clear(ctx);
}

void sl_shot_render(sl_ctx_t *ctx) {
    if (!ctx || g.state != OPEN || !g.frozen || !fonts(ctx)) return;
    sl_dirty_for_each_intersection(0u, 0u, g.w, g.h, draw_rect, ctx);
}
