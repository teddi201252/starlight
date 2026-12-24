// A recording of the screen: see rec.h.
#include "rec.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "artemis.h"
#include "desktop.h"
#include "i18n.h"
#include "notify.h"
#include "peos/capability.h"
#include "peos/event_abi.h"
#include "peos/peos.h"
#include "peos/screenrec.h"
#include "render/blit.h"
#include "render/pixels.h"
#include "render/skin_metrics.h"
#include "starlight_internal.h"
#include "ui_sdk.h"

#define VIDEO_DIR "/videos"
#define VIDEO_VIEWER "/system/apps/argo.app"
#define LINE 2                      // the line around the region
#define PILL_H 28u                  // the time in the top bar
#define PILL_PAD 10u
#define PILL_GAP 9u
#define PILL_DOT 9u
#define PILL_MIC 14u
#define PILL_STOP 10u
#define PILL_LEFT 22                // from the bar's things right of it
#define PILL_ROOM 20                // what its shadow and glow reach
#define FINISH_NS 5000000000ull

enum { OFF = 0, RECORDING = 1, CLOSING = 2 };
enum { U_TOP, U_BOTTOM, U_LEFT, U_RIGHT, U_PILL, U_COUNT };

typedef struct { int32_t x0, y0, x1, y1; } rect_t;   // empty: x1 <= x0

typedef struct {
    rect_t r;                       // on the screen; empty: nothing drawn
    uint8_t *px;
    size_t cap;
} under_t;

typedef struct {
    uint8_t free;
    rect_t stale;                   // where it is older than the frame
    rect_t ptr;                     // the pointer drawn in it
} slot_t;

static struct {
    int state;
    int64_t chan, pid;
    char path[160];
    uint32_t sound;
    // the region, and the frame's shape it is of
    rect_t box;
    uint32_t w, h, fb_w, fb_h;
    size_t stride;
    // the pictures
    int64_t shm;
    uint8_t *px;
    size_t px_len, slot_size;
    slot_t slot[SCREENREC_SLOTS];
    int last;                       // the slot sent last, -1 none
    rect_t pend;                    // changed since then (in the region's pixels)
    rect_t ptr;                     // the pointer in it
    int ptr_kind;
    uint64_t t0, t_last;
    uint32_t sent, same, late;
    uint64_t copy_ns, copy_max_ns;
    uint8_t waiting;                // a change with no slot free, counted once
    // what is on the screen over the frame
    under_t under[U_COUNT];
    const uint8_t *under_frame;
    size_t under_stride;
    rect_t pill;                    // the time, for the mouse; empty: not shown
    char shown[64];                 // what the time says and how, as last presented
    rect_t pill_was;
    uint8_t line_was;
    const slsk_font_t *mono, *ui;
    const slsk_entry_t *mic;
} g = { .chan = -1, .shm = -1, .last = -1 };

static int empty(rect_t r) { return r.x1 <= r.x0 || r.y1 <= r.y0; }

static rect_t join(rect_t a, rect_t b) {
    if (empty(a)) return b;
    if (empty(b)) return a;
    return (rect_t){ a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1,
                     a.y1 > b.y1 ? a.y1 : b.y1 };
}

static rect_t cut(rect_t a, rect_t b) {
    rect_t r = { a.x0 > b.x0 ? a.x0 : b.x0, a.y0 > b.y0 ? a.y0 : b.y0, a.x1 < b.x1 ? a.x1 : b.x1, a.y1 < b.y1 ? a.y1 : b.y1 };
    if (empty(r)) return (rect_t){ 0, 0, 0, 0 };
    return r;
}

int sl_rec_active(void) { return g.state == RECORDING; }

// ---- the process ------------------------------------------------------------------

static void drop(void) {
    if (g.chan >= 0) (void)peos_fclose((uint64_t)g.chan);
    if (g.px) (void)peos_munmap((uint64_t)(uintptr_t)g.px, g.px_len);
    if (g.shm >= 0) (void)peos_fclose((uint64_t)g.shm);
    if (g.pid > 0) {   // it ends by itself with its channel closed: its end taken
        int st = 0;
        (void)peos_waitpid((uint64_t)g.pid, &st);
    }
    g.chan = g.shm = -1;
    g.pid = 0;
    g.px = NULL;
    g.state = OFF;
}

static int say(uint32_t op, screenrec_msg_t *m, int64_t fd) {
    m->magic = SCREENREC_MAGIC;
    m->op = op;
    peos_channel_msg_t c;
    memset(&c, 0, sizeof(c));
    c.data = m;
    c.len = sizeof(*m);
    if (fd >= 0) {
        c.nfds = 1u;
        c.fds[0].fd = (int32_t)fd;
        c.fds[0].rights = PEOS_FD_RD | PEOS_FD_MAP;
    }
    return peos_channel_send(g.chan, &c, PEOS_CHANNEL_NONBLOCK) >= 0;
}

static int spawn(int64_t child_end) {
    static const char path[] = SCREENREC_PATH;
    peos_cap_mask_t caps = PEOS_CAP_FS_READ | PEOS_CAP_FS_WRITE;
    if (g.sound & SL_REC_SYSTEM) caps |= PEOS_CAP_AUDIO_CAPTURE;
    if (g.sound & SL_REC_MIC) caps |= PEOS_CAP_MICROPHONE;
    peos_path_grant_t where;
    memset(&where, 0, sizeof(where));
    where.rights = PEOS_PATH_READ | PEOS_PATH_WRITE;
    memcpy(where.prefix, VIDEO_DIR, sizeof(VIDEO_DIR));
    peos_spawn_fd_t fd = { (int32_t)child_end, SCREENREC_FD, PEOS_FD_RD | PEOS_FD_WR | PEOS_FD_WAIT };
    peos_spawn_t r;
    memset(&r, 0, sizeof(r));
    r.path = (uint64_t)(uintptr_t)path;
    r.path_len = sizeof(path) - 1u;
    r.fds = (uint64_t)(uintptr_t)&fd;
    r.fd_count = 1u;
    r.stdin_fd = r.stdout_fd = r.stderr_fd = -1;
    if (peos_cap_set_spawn_mask(caps) != 0 || peos_path_set_spawn_scope(&where, 1u) != 0) return 0;
    g.pid = peos_spawn(&r);
    return g.pid > 0;
}

static void refused(sl_ctx_t *ctx, const char *why) {
    printf("starlight: recording not started: %s\n", why);
    drop();
    sl_notify_post(ctx, sl_tr("rec.stopped"), sl_tr("rec.failed"));
}

void sl_rec_start(sl_ctx_t *ctx, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t sound) {
    if (!ctx || !ctx->frame || ctx->bytespp != 4u || g.state == RECORDING) return;
    if (g.state == CLOSING) sl_rec_finish(ctx, "another one starts");
    x1 = x0 + ((x1 - x0) & ~1);   // VP8's colours are of 2 x 2 pixels
    y1 = y0 + ((y1 - y0) & ~1);
    if (x0 < 0 || y0 < 0 || x1 > (int32_t)ctx->fb.width || y1 > (int32_t)ctx->fb.height || x1 - x0 < 2 || y1 - y0 < 2) return;
    g.box = (rect_t){ x0, y0, x1, y1 };
    g.w = (uint32_t)(x1 - x0);
    g.h = (uint32_t)(y1 - y0);
    g.fb_w = ctx->fb.width;
    g.fb_h = ctx->fb.height;
    g.stride = ctx->row_stride;
    g.sound = sound;
    struct tm tm;
    sl_desk_local_tm(ctx, &tm);
    char name[48];
    snprintf(name, sizeof(name), "%04d-%02d-%02d %02d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
             tm.tm_min, tm.tm_sec);
    (void)peos_mkdir_p(VIDEO_DIR, strlen(VIDEO_DIR));
    snprintf(g.path, sizeof(g.path), VIDEO_DIR "/%s.webm", name);
    for (int k = 2; k < 100 && peos_exists(g.path, strlen(g.path)) > 0; k++)
        snprintf(g.path, sizeof(g.path), VIDEO_DIR "/%s (%d).webm", name, k);

    g.slot_size = ((size_t)g.w * 4u * g.h + 4095u) & ~(size_t)4095u;
    peos_shm_map_t map;
    g.shm = peos_shm_create_fd(g.slot_size * SCREENREC_SLOTS);
    if (g.shm < 0 || peos_shm_map_fd(g.shm, &map) != 0 || !map.addr) {
        refused(ctx, "no memory");
        return;
    }
    g.px = (uint8_t *)(uintptr_t)map.addr;
    g.px_len = (size_t)map.len;
    int64_t ends[2];
    if (peos_channel_create(ends) != 0) {
        refused(ctx, "no channel");
        return;
    }
    g.chan = ends[0];
    int ok = spawn(ends[1]);
    (void)peos_fclose((uint64_t)ends[1]);
    if (!ok) {
        refused(ctx, "its process did not start");
        return;
    }
    g.t0 = peos_time_ns();
    screenrec_msg_t m;
    memset(&m, 0, sizeof(m));
    m.time_ns = g.t0;
    m.w = g.w;
    m.h = g.h;
    m.pitch = g.w * 4u;
    m.slot_size = (uint32_t)g.slot_size;
    m.sound = sound;
    snprintf(m.path, sizeof(m.path), "%s", g.path);
    if (!say(SCREENREC_START, &m, g.shm)) {
        refused(ctx, "its process does not listen");
        return;
    }
    (void)peos_fclose((uint64_t)g.shm);   // mapped: the descriptor is no longer needed
    g.shm = -1;
    rect_t all = { 0, 0, (int32_t)g.w, (int32_t)g.h };
    for (uint32_t i = 0u; i < SCREENREC_SLOTS; i++) g.slot[i] = (slot_t){ 1u, all, { 0, 0, 0, 0 } };
    g.last = -1;
    g.pend = all;
    g.ptr = (rect_t){ 0, 0, 0, 0 };
    g.ptr_kind = -1;
    g.t_last = 0u;
    g.sent = g.same = g.late = 0u;
    g.copy_ns = g.copy_max_ns = 0u;
    g.waiting = 0u;
    g.state = RECORDING;
    printf("starlight: recording %ux%u at %d,%d (sound:%s%s) into %s\n", (unsigned)g.w, (unsigned)g.h, (int)x0, (int)y0,
           (sound & SL_REC_SYSTEM) ? " system" : "", (sound & SL_REC_MIC) ? " microphone" : sound ? "" : " none", g.path);
}

void sl_rec_stop(sl_ctx_t *ctx, const char *why) {
    (void)ctx;
    if (g.state != RECORDING) return;
    screenrec_msg_t m;
    memset(&m, 0, sizeof(m));
    m.time_ns = peos_time_ns();
    g.state = CLOSING;
    printf("starlight: recording stopped (%s) after %llu ms: %u pictures sent, %u the same, %u waited for the encoder; copied in "
           "%llu us, at most %llu\n", why, (unsigned long long)((m.time_ns - g.t0) / 1000000u), (unsigned)g.sent, (unsigned)g.same,
           (unsigned)g.late, (unsigned long long)(g.sent ? g.copy_ns / g.sent / 1000u : 0u),
           (unsigned long long)(g.copy_max_ns / 1000u));
    (void)say(SCREENREC_STOP, &m, -1);   // not taken: it is gone, the channel says so
    sl_wake_at(peos_time_ns());
}

static void ended(sl_ctx_t *ctx, int died, const screenrec_msg_t *m) {
    char text[256];
    drop();
    if (!died && m->result == SCREENREC_OK) {
        printf("starlight: recording saved %s\n", g.path);
        snprintf(text, sizeof(text), sl_tr("rec.saved_text"), g.path);
        sl_notify_post_open(ctx, sl_tr("rec.saved"), text, g.path, VIDEO_VIEWER);
        return;
    }
    if (!died && m->result == SCREENREC_ERR_OPEN) {
        printf("starlight: recording failed: %s not written\n", g.path);
        sl_notify_post(ctx, sl_tr("rec.stopped"), sl_tr("rec.failed"));
        return;
    }
    printf("starlight: recording cut short (%s): %s\n", died ? "its process ended" : "a write failed", g.path);
    snprintf(text, sizeof(text), sl_tr(died ? "rec.died" : "rec.full"), g.path);
    sl_notify_post_open(ctx, sl_tr("rec.stopped"), text, g.path, VIDEO_VIEWER);
}

void sl_rec_tick(sl_ctx_t *ctx) {
    while (g.state != OFF) {
        static screenrec_msg_t m;
        peos_channel_msg_t c;
        memset(&c, 0, sizeof(c));
        c.data = &m;
        c.len = sizeof(m);
        int64_t rc = peos_channel_recv(g.chan, &c, PEOS_CHANNEL_NONBLOCK);
        if (rc == PEOS_CHANNEL_AGAIN) return;
        if (rc < 0) {
            ended(ctx, 1, NULL);
            return;
        }
        if (m.magic != SCREENREC_MAGIC) continue;
        if (m.op == SCREENREC_FREE && m.slot < SCREENREC_SLOTS) g.slot[m.slot].free = 1u;
        else if (m.op == SCREENREC_DONE) ended(ctx, 0, &m);
    }
}

void sl_rec_finish(sl_ctx_t *ctx, const char *why) {
    if (g.state == RECORDING) sl_rec_stop(ctx, why);
    uint64_t until = peos_time_ns() + FINISH_NS;
    while (g.state == CLOSING && peos_time_ns() < until) {
        peos_wait_item_t it = { (int32_t)g.chan, PEOS_WAIT_READ, 0 };
        (void)peos_wait(&it, 1u, 100000000ull);
        sl_rec_tick(ctx);
    }
}

void sl_rec_wake(void) {
    if (g.state == OFF) return;
    sl_wake_fd(g.chan);
    if (g.state != RECORDING) return;
    uint64_t now = sl_frame_time_ns(), el = now > g.t0 ? now - g.t0 : 0u;
    sl_wake_at(now + (1000000000ull - el % 1000000000ull));   // the time's next second
}

// ---- the pictures -------------------------------------------------------------------

// Where, inside r, the frame is not the last picture sent: empty when nothing
// is (a window drawn again the same).
static rect_t differs(const sl_ctx_t *ctx, rect_t r) {
    rect_t box = { 0, 0, 0, 0 };
    const uint8_t *old = g.px + (size_t)g.last * g.slot_size;
    for (int32_t y = r.y0; y < r.y1; y++) {
        const uint32_t *a = (const uint32_t *)(const void *)(ctx->frame + (size_t)(g.box.y0 + y) * ctx->row_stride) + g.box.x0;
        const uint32_t *b = (const uint32_t *)(const void *)(old + (size_t)y * g.w * 4u);
        if (!memcmp(a + r.x0, b + r.x0, (size_t)(r.x1 - r.x0) * 4u)) continue;
        int32_t x0 = r.x0, x1 = r.x1;
        while (x0 < x1 && a[x0] == b[x0]) x0++;
        while (x1 > x0 && a[x1 - 1] == b[x1 - 1]) x1--;
        box = join(box, (rect_t){ x0, y, x1, y + 1 });
    }
    return box;
}

void sl_rec_frame(sl_ctx_t *ctx, int changed) {
    if (g.state != RECORDING || !ctx || !ctx->frame) return;
    if (ctx->fb.width != g.fb_w || ctx->fb.height != g.fb_h || ctx->row_stride != g.stride || ctx->bytespp != 4u) {
        sl_rec_stop(ctx, "the screen changed its size");
        return;
    }
    rect_t all = { 0, 0, (int32_t)g.w, (int32_t)g.h };
    uint32_t x, y, w, h;
    if (changed && sl_dirty_bounds(ctx, &x, &y, &w, &h)) {
        rect_t d = cut((rect_t){ (int32_t)x - g.box.x0, (int32_t)y - g.box.y0, (int32_t)(x + w) - g.box.x0,
                                 (int32_t)(y + h) - g.box.y0 }, all);
        g.pend = join(g.pend, d);
        for (uint32_t i = 0u; i < SCREENREC_SLOTS; i++) g.slot[i].stale = join(g.slot[i].stale, d);
    }
    rect_t ptr = { 0, 0, 0, 0 };
    int kind = -1;
    if (sl_cursor_place(ctx, &x, &y, &w, &h, &kind))
        ptr = cut((rect_t){ (int32_t)x - g.box.x0, (int32_t)y - g.box.y0, (int32_t)(x + w) - g.box.x0,
                            (int32_t)(y + h) - g.box.y0 }, all);
    if (empty(ptr)) kind = -1;
    int moved = kind != g.ptr_kind || memcmp(&ptr, &g.ptr, sizeof(ptr)) != 0;
    if (empty(g.pend) && !moved) return;
    uint64_t now = peos_time_ns(), due = g.t_last ? g.t_last + 1000000000ull / SCREENREC_FPS : 0u;
    if (now < due) {   // too early: once, at its time
        sl_wake_at(due);
        return;
    }
    if (g.last >= 0 && !empty(g.pend)) {
        g.pend = differs(ctx, g.pend);
        if (empty(g.pend) && !moved) {
            g.same++;
            return;
        }
    }
    int s = -1;
    for (int i = 0; i < (int)SCREENREC_SLOTS && s < 0; i++)
        if (g.slot[i].free && i != g.last) s = i;
    if (s < 0) {   // the process is behind: the changes gather (a slot back wakes)
        if (!g.waiting) g.late++;
        g.waiting = 1u;
        return;
    }
    g.waiting = 0u;
    slot_t *sl = &g.slot[s];
    rect_t r = join(join(sl->stale, sl->ptr), ptr);
    uint8_t *px = g.px + (size_t)s * g.slot_size;
    size_t pitch = (size_t)g.w * 4u;
    for (int32_t j = r.y0; j < r.y1; j++)
        memcpy(px + (size_t)j * pitch + (size_t)r.x0 * 4u,
               ctx->frame + (size_t)(g.box.y0 + j) * ctx->row_stride + (size_t)(g.box.x0 + r.x0) * 4u, (size_t)(r.x1 - r.x0) * 4u);
    if (kind >= 0) {
        sl_target_t t = { px, pitch, 4u, 0, 0, (int32_t)g.w, (int32_t)g.h };
        sl_cursor_draw_into(ctx, &t, g.box.x0, g.box.y0);
    }
    sl->stale = (rect_t){ 0, 0, 0, 0 };
    sl->ptr = ptr;
    rect_t d = join(g.pend, moved ? join(g.ptr, ptr) : (rect_t){ 0, 0, 0, 0 });
    screenrec_msg_t m;
    memset(&m, 0, sizeof(m));
    m.slot = (uint32_t)s;
    m.time_ns = now;
    m.x0 = (uint32_t)d.x0;
    m.y0 = (uint32_t)d.y0;
    m.x1 = (uint32_t)d.x1;
    m.y1 = (uint32_t)d.y1;
    if (!say(SCREENREC_FRAME, &m, -1)) return;   // gone: the next tick says so
    sl->free = 0u;
    g.last = s;
    g.pend = (rect_t){ 0, 0, 0, 0 };
    g.ptr = ptr;
    g.ptr_kind = kind;
    g.t_last = now;
    g.sent++;
    uint64_t took = peos_time_ns() - now;
    g.copy_ns += took;
    if (took > g.copy_max_ns) g.copy_max_ns = took;
}

// ---- over the frame -----------------------------------------------------------------

void sl_rec_shape(sl_ctx_t *ctx, float cx, float cy, float hx, float hy, float r, float glow, const uint8_t rgb[3]) {
    uint8_t cov[96];
    int32_t x0 = (int32_t)(cx - hx - glow - 1.0f), x1 = (int32_t)(cx + hx + glow + 2.0f);
    int32_t y0 = (int32_t)(cy - hy - glow - 1.0f), y1 = (int32_t)(cy + hy + glow + 2.0f);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 - x0 > (int32_t)sizeof(cov)) x1 = x0 + (int32_t)sizeof(cov);
    for (int32_t y = y0; y < y1; y++) {
        for (int32_t x = x0; x < x1; x++) {
            float qx = (float)x + 0.5f - cx, qy = (float)y + 0.5f - cy;
            qx = (qx < 0.0f ? -qx : qx) - (hx - r);
            qy = (qy < 0.0f ? -qy : qy) - (hy - r);
            float ox = qx > 0.0f ? qx : 0.0f, oy = qy > 0.0f ? qy : 0.0f, in = qx > qy ? qx : qy, s = ox * ox + oy * oy, v = s;
            if (s > 0.0f) {
                v = s > 1.0f ? s * 0.5f : 1.0f;
                for (int i = 0; i < 10; i++) v = 0.5f * (v + s / v);
            }
            float d = v + (in < 0.0f ? in : 0.0f) - r;   // from the edge, inside < 0
            float a = 0.5f - d;
            if (a > 1.0f) a = 1.0f;
            if (a < 0.0f) a = 0.0f;
            if (glow > 0.0f && d > 0.0f && d < glow) {
                float k = 1.0f - d / glow, b = 0.45f * k * k;
                if (b > a) a = b;
            }
            cov[x - x0] = (uint8_t)(a * 255.0f + 0.5f);
        }
        sl_blend_coverage_row(ctx, x0, y, cov, (uint32_t)(x1 - x0), rgb[0], rgb[1], rgb[2]);
    }
}

void sl_rec_red(int on_accent, uint8_t rgb[3]) {
    static const uint8_t bright[3] = { 0xFF, 0x5D, 0x5D }, deep[3] = { 0xC4, 0x14, 0x1F };
    uint8_t ink[3];
    sl_ui_night_ink(ink);   // dark letters: the accent under them is light
    const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    int light = on_accent && (uint32_t)ink[0] + ink[1] + ink[2] < 240u;
    if (light && n->r > 150u && n->g < 100u && n->b < 100u) memcpy(rgb, ink, 3u);   // a red accent (Acciaio at night): as the letters
    else memcpy(rgb, light ? deep : bright, 3u);
}

static int faces(sl_ctx_t *ctx) {
    static uint32_t seen;
    if (sl_skin_stale(&seen)) g.mono = NULL;
    if (g.mono) return 1;
    if (!ctx->skin_loaded) return 0;
    const slsk_entry_t *a = sl_skin_find(&ctx->skin, "mono-14"), *b = sl_skin_find(&ctx->skin, "ui-14");
    if (!a || !b) return 0;
    g.mono = sl_skin_font(&ctx->skin, a);
    g.ui = sl_skin_font(&ctx->skin, b);
    g.mic = sl_skin_find(&ctx->skin, "shot-mic-14");
    return 1;
}

// What is under r (cut to the screen) kept, to be put back.
static int keep(sl_ctx_t *ctx, int which, rect_t r) {
    under_t *u = &g.under[which];
    u->r = cut(r, (rect_t){ 0, 0, (int32_t)ctx->fb.width, (int32_t)ctx->fb.height });
    if (empty(u->r)) return 0;
    size_t row = (size_t)(u->r.x1 - u->r.x0) * 4u, need = row * (size_t)(u->r.y1 - u->r.y0);
    if (need > u->cap) {
        uint8_t *n = realloc(u->px, need);
        if (!n) {
            u->r = (rect_t){ 0, 0, 0, 0 };
            return 0;
        }
        u->px = n;
        u->cap = need;
    }
    for (int32_t y = u->r.y0; y < u->r.y1; y++)
        memcpy(u->px + (size_t)(y - u->r.y0) * row, ctx->frame + (size_t)y * ctx->row_stride + (size_t)u->r.x0 * 4u, row);
    return 1;
}

void sl_rec_frame_begin(sl_ctx_t *ctx) {
    if (!ctx || !ctx->frame) return;
    for (int i = U_COUNT - 1; i >= 0; i--) {   // the last drawn first
        under_t *u = &g.under[i];
        if (empty(u->r)) continue;
        size_t row = (size_t)(u->r.x1 - u->r.x0) * 4u;
        if (g.under_frame == ctx->frame && g.under_stride == ctx->row_stride)   // else a new frame, drawn whole
            for (int32_t y = u->r.y0; y < u->r.y1; y++)
                memcpy(ctx->frame + (size_t)y * ctx->row_stride + (size_t)u->r.x0 * 4u, u->px + (size_t)(y - u->r.y0) * row, row);
        u->r = (rect_t){ 0, 0, 0, 0 };
    }
}

static void dirty(sl_ctx_t *ctx, rect_t r) {
    r = cut(r, (rect_t){ 0, 0, (int32_t)ctx->fb.width, (int32_t)ctx->fb.height });
    if (!empty(r)) sl_dirty_add(ctx, (uint32_t)r.x0, (uint32_t)r.y0, (uint32_t)(r.x1 - r.x0), (uint32_t)(r.y1 - r.y0));
}

static void line_rects(rect_t out[4]) {
    rect_t b = g.box;
    out[U_TOP] = (rect_t){ b.x0 - LINE, b.y0 - LINE, b.x1 + LINE, b.y0 };
    out[U_BOTTOM] = (rect_t){ b.x0 - LINE, b.y1, b.x1 + LINE, b.y1 + LINE };
    out[U_LEFT] = (rect_t){ b.x0 - LINE, b.y0, b.x0, b.y1 };
    out[U_RIGHT] = (rect_t){ b.x1, b.y0, b.x1 + LINE, b.y1 };
}

static int32_t base(const slsk_font_t *f, int32_t cy) { return cy + (f->ascent - f->descent) / 2; }

static void draw_pill(sl_ctx_t *ctx, rect_t p, const char *time, int hover, int mic) {
    int night = sl_ui_runtime_night();
    uint8_t ink[3] = { 0xE8, 0xF4, 0xFF }, mic_ink[3], red[3];
    // the accent's dark surface by day; at night the raised one: it stays
    // there for minutes, the full accent would dazzle
    sl_ui_ctx_surface(ctx, night ? (hover ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED) : (hover ? SL_UI_SURF_NIGHT_GLOW : SL_UI_SURF_NIGHT_FLAT),
                      (uint32_t)p.x0, (uint32_t)p.y0, (uint32_t)(p.x1 - p.x0), PILL_H, PILL_H / 2u);
    if (night) {
        const sl_ui_color_t *t = sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY), *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
        ink[0] = t->r, ink[1] = t->g, ink[2] = t->b;
        mic_ink[0] = n->r, mic_ink[1] = n->g, mic_ink[2] = n->b;
    } else {
        sl_ui_night_ink(mic_ink);
        sl_skin_ink("night-text", ink);   // a skin with its own letters on the accent (Acciaio's white)
    }
    sl_rec_red(0, red);
    int32_t cy = p.y0 + (int32_t)PILL_H / 2, x = p.x0 + (int32_t)PILL_PAD;
    sl_target_t t = sl_target_from_ctx(ctx);
    float r = (float)PILL_DOT / 2.0f;
    sl_rec_shape(ctx, (float)x + r, (float)cy, r, r, r, 7.0f, red);
    x += (int32_t)(PILL_DOT + PILL_GAP);
    x = sl_text_draw(&t, g.mono, x, base(g.mono, cy), time, ink[0], ink[1], ink[2]) + (int32_t)PILL_GAP;
    if (mic) {
        sl_blit_mask(&t, sl_skin_data(&ctx->skin, g.mic), g.mic->width, g.mic->height, g.mic->width, x, cy - (int32_t)g.mic->height / 2,
                     mic_ink[0], mic_ink[1], mic_ink[2], 255u);
        x += (int32_t)(PILL_MIC + PILL_GAP);
    }
    if (hover) x = sl_text_draw(&t, g.ui, x, base(g.ui, cy), sl_tr("rec.stop"), ink[0], ink[1], ink[2]) + (int32_t)PILL_GAP;
    float q = (float)PILL_STOP / 2.0f;
    int square = !strcmp(sl_skin_metric_word(&ctx->skin, "controls", "radius", "auto"), "0");
    sl_rec_shape(ctx, (float)x + q, (float)cy, q, q, square ? 0.0f : 2.0f, 0.0f, ink);
}

void sl_rec_render(sl_ctx_t *ctx) {
    if (!ctx || !ctx->frame || ctx->bytespp != 4u) return;
    int on = g.state == RECORDING;
    if (!on && !g.line_was && empty(g.pill_was)) return;
    sl_clip_clear(ctx);
    g.under_frame = ctx->frame;
    g.under_stride = ctx->row_stride;
    rect_t line[4];
    line_rects(line);
    if (on) {
        const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
        for (int i = 0; i < 4; i++)
            if (keep(ctx, i, line[i])) {
                rect_t r = g.under[i].r;
                sl_fill_rect(ctx, (uint32_t)r.x0, (uint32_t)r.y0, (uint32_t)(r.x1 - r.x0), (uint32_t)(r.y1 - r.y0), n->r, n->g, n->b);
            }
    }
    if ((uint8_t)on != g.line_was) {   // it came or went: on the screen once
        for (int i = 0; i < 4; i++) dirty(ctx, line[i]);
        g.line_was = (uint8_t)on;
    }
    // The time, left of the bar's things; no bar (an app in full screen,
    // Artemis): no time, Caps+F stops.
    rect_t p = { 0, 0, 0, 0 };
    char time[16] = "", key[64] = "";
    int hover = 0, mic = 0;
    if (on && sl_desk_bar_left() > 0 && !sl_windows_fullscreen(ctx) && !sl_hub_on() && faces(ctx)) {
        uint64_t now = peos_time_ns(), sec = now > g.t0 ? (now - g.t0) / 1000000000u : 0u;
        if (sec >= 3600u) snprintf(time, sizeof(time), "%u:%02u:%02u", (unsigned)(sec / 3600u), (unsigned)(sec / 60u % 60u), (unsigned)(sec % 60u));
        else snprintf(time, sizeof(time), "%u:%02u", (unsigned)(sec / 60u), (unsigned)(sec % 60u));
        mic = (g.sound & SL_REC_MIC) && g.mic;
        int32_t right = sl_desk_bar_left() - PILL_LEFT, cy = (int32_t)SL_DESK_BAR_HEIGHT / 2;
        for (int pass = 0; pass < 2; pass++) {   // under the mouse it is wider: "Ferma"
            uint32_t w = 2u * PILL_PAD + PILL_DOT + PILL_GAP + sl_text_width(g.mono, time) + PILL_GAP + PILL_STOP;
            if (mic) w += PILL_MIC + PILL_GAP;
            if (hover) w += sl_text_width(g.ui, sl_tr("rec.stop")) + PILL_GAP;
            p = (rect_t){ right - (int32_t)w, cy - (int32_t)PILL_H / 2, right, cy + (int32_t)PILL_H / 2 };
            int32_t mx = (int32_t)ctx->cursor_x, my = (int32_t)ctx->cursor_y;
            hover = mx >= p.x0 && mx < p.x1 && my >= p.y0 && my < p.y1;
            if (!hover) break;
        }
        if (p.x0 < 0) p = (rect_t){ 0, 0, 0, 0 };
        snprintf(key, sizeof(key), "%s %d %d %u", time, hover, mic, (unsigned)sl_ui_runtime_version());
    }
    g.pill = p;
    rect_t room = empty(p) ? p : (rect_t){ p.x0 - PILL_ROOM, p.y0 - PILL_ROOM, p.x1 + PILL_ROOM, p.y1 + PILL_ROOM };
    if (!empty(p) && keep(ctx, U_PILL, room)) draw_pill(ctx, p, time, hover, mic);
    if (strcmp(key, g.shown) || memcmp(&room, &g.pill_was, sizeof(room))) {
        dirty(ctx, g.pill_was);
        dirty(ctx, room);
        snprintf(g.shown, sizeof(g.shown), "%s", key);
        g.pill_was = room;
    }
}

int sl_rec_click(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (g.state != RECORDING || sl_rec_cursor(x, y) < 0) return 0;
    sl_rec_stop(ctx, "a click on the time");
    return 1;
}

int sl_rec_cursor(uint32_t x, uint32_t y) {
    int32_t mx = (int32_t)x, my = (int32_t)y;
    if (g.state != RECORDING || mx < g.pill.x0 || mx >= g.pill.x1 || my < g.pill.y0 || my >= g.pill.y1) return -1;
    return SL_CUR_HAND;
}
