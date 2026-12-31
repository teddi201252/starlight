// Screen capture for the apps (docs/media-plan.md, phase 6, step 2 b): see capture.h.
#include "capture.h"

#include "starlight_internal.h"
#include "window.h"
#include "peos/capture.h"
#include "peos/peos.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SL_CAP_APPS 8u                     // apps with a list or a capture at once
#define SL_CAP_MAX_SIDE 4096u              // a frame's largest side
#define SL_CAP_MAX_FPS 60u
#define SL_CAP_LOG_FRAMES 3u               // the first frames of a capture, each in the log

typedef struct {
    uint32_t x0, y0, x1, y1;   // x1 <= x0: none
} sl_cap_rect_t;

typedef struct {
    void *app;                 // NULL: the place is free
    int64_t pid;
    // The last list ("HOST CAPTURE_LIST"): kept until the next one or the end.
    uint64_t list_id;
    uint8_t *list_base;
    size_t list_len;
    // The capture.
    uint8_t active;
    uint8_t kind;
    uint32_t source;
    uint64_t shm_id;
    uint8_t *base;
    size_t len;
    peos_capture_shm_t *hdr;
    uint32_t buf_w, buf_h, pitch, slot_size;
    uint64_t interval_ns;
    uint64_t last_ns;          // when the last frame was copied
    uint8_t pending;           // the source changed since the last frame
    uint8_t pending_full;
    sl_cap_rect_t pend;        // where, in the source's pixels
    uint8_t held;              // a frame held back for the app (waiting set)
    uint32_t seq;              // the last frame written
    uint32_t src_w, src_h;     // the source's size at the last frame
    uint32_t out_w, out_h;     // the image's at the last frame
    uint32_t slot_seq[PEOS_CAPTURE_SHM_SLOTS];   // the frame each slot holds
    sl_cap_rect_t hist[PEOS_CAPTURE_SHM_SLOTS];  // the damage of frame n, at n % 3
    // The mouse pointer in the last frame (what the user shares shows it, as
    // elsewhere): which, where in the source (clipped), where in the image.
    int ptr_kind;              // -1: none in it
    sl_cap_rect_t ptr_src, ptr_img;
    uint32_t *xmap;            // the source's x of each image x (scaled)
    uint32_t xmap_len;
    // In the log at the stop: the cost of copying.
    uint32_t frames, full_frames;
    uint32_t same;             // changes that drew the same pixels again: no frame
    uint64_t copy_ns, full_copy_ns, copy_max_ns;
} sl_cap_app_t;

static sl_cap_app_t g_cap[SL_CAP_APPS];
static uint32_t g_cap_active;   // captures running: nothing to do when 0

static sl_cap_app_t *sl_cap_find(const void *app, int make) {
    if (!app) return NULL;
    for (uint32_t i = 0u; i < SL_CAP_APPS; i++) {
        if (g_cap[i].app == app) return &g_cap[i];
    }
    if (!make) return NULL;
    for (uint32_t i = 0u; i < SL_CAP_APPS; i++) {
        if (!g_cap[i].app) {
            memset(&g_cap[i], 0, sizeof(g_cap[i]));
            g_cap[i].app = (void *)app;
            return &g_cap[i];
        }
    }
    return NULL;
}

static void sl_cap_line(void *app, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void sl_cap_line(void *app, const char *fmt, ...) {
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n > 0 && (size_t)n < sizeof(line)) sl_app_host_line(app, line, (size_t)n);
}

// A shared memory region of len bytes, mapped here and by pid alone.
static int sl_cap_shm(int64_t pid, size_t len, uint64_t *id_out, uint8_t **base_out, size_t *len_out) {
    if (pid <= 0 || !len) return 0;
    int64_t id = peos_shm_create(len);
    if (id <= 0) return 0;
    peos_shm_map_t map;
    if (peos_shm_map((uint64_t)id, &map) != 0 || !map.addr || map.len < len) {
        (void)peos_shm_destroy((uint64_t)id);
        return 0;
    }
    if (peos_shm_allow((uint64_t)id, (uint64_t)pid) != 0) {
        (void)peos_munmap(map.addr, map.len);
        (void)peos_shm_destroy((uint64_t)id);
        return 0;
    }
    *id_out = (uint64_t)id;
    *base_out = (uint8_t *)(uintptr_t)map.addr;
    *len_out = (size_t)map.len;
    return 1;
}

static void sl_cap_shm_free(uint64_t *id, uint8_t **base, size_t *len) {
    if (*base && *len) (void)peos_munmap((uint64_t)(uintptr_t)*base, (uint64_t)*len);
    if (*id) (void)peos_shm_destroy(*id);
    *id = 0u;
    *base = NULL;
    *len = 0u;
}

static void sl_cap_end_capture(sl_cap_app_t *c) {
    if (!c->active) return;
    if (c->frames) {   // the cost of copying, for the log (and make test-capture)
        printf("starlight: capture stop source %u: %u frames, %u whole (avg %llu us), avg %llu us, max %llu us, %u the same\n",
               (unsigned)c->source, (unsigned)c->frames, (unsigned)c->full_frames,
               (unsigned long long)(c->full_frames ? c->full_copy_ns / c->full_frames / 1000ull : 0ull),
               (unsigned long long)(c->copy_ns / c->frames / 1000ull), (unsigned long long)(c->copy_max_ns / 1000ull),
               (unsigned)c->same);
    } else {
        printf("starlight: capture stop source %u: no frames\n", (unsigned)c->source);
    }
    sl_cap_shm_free(&c->shm_id, &c->base, &c->len);
    free(c->xmap);
    c->xmap = NULL;
    c->xmap_len = 0u;
    c->hdr = NULL;
    c->active = 0u;
    if (g_cap_active) g_cap_active--;
}

static void sl_cap_release_if_idle(sl_cap_app_t *c) {
    if (!c->active && !c->list_base) c->app = NULL;
}

// ------------------------------------------------------------ pixels

// The pixel at x of a row of the frame's format, as 0x00RRGGBB.
static inline uint32_t sl_cap_px(const uint8_t *row, uint32_t x, uint8_t bpp) {
    if (bpp == 4u) return ((const uint32_t *)(const void *)row)[x] & 0x00FFFFFFu;
    if (bpp == 2u) {
        uint32_t v = ((const uint16_t *)(const void *)row)[x];
        uint32_t r = (v >> 11) & 0x1Fu, g = (v >> 5) & 0x3Fu, b = v & 0x1Fu;
        return ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
    }
    if (bpp == 3u) return (uint32_t)row[3u * x] | (uint32_t)row[3u * x + 1u] << 8 | (uint32_t)row[3u * x + 2u] << 16;
    return 0u;
}

// w x h scaled to fit inside max_w x max_h, keeping the aspect; never larger.
static void sl_cap_fit(uint32_t w, uint32_t h, uint32_t max_w, uint32_t max_h, uint32_t *ow, uint32_t *oh) {
    if (!max_w || max_w > w) max_w = w;
    if (!max_h || max_h > h) max_h = h;
    uint32_t rw = max_w, rh = (uint32_t)((uint64_t)h * max_w / (w ? w : 1u));
    if (rh > max_h) {
        rh = max_h;
        rw = (uint32_t)((uint64_t)w * max_h / (h ? h : 1u));
    }
    *ow = rw ? rw : 1u;
    *oh = rh ? rh : 1u;
}

// A thumbnail: each pixel the average of the source's pixels it covers.
static void sl_cap_thumb(const uint8_t *src, size_t stride, uint8_t bpp, uint32_t sw, uint32_t sh, uint32_t *dst,
                         uint32_t pitch_px, uint32_t tw, uint32_t th) {
    for (uint32_t ty = 0u; ty < th; ty++) {
        uint32_t y0 = (uint32_t)((uint64_t)ty * sh / th), y1 = (uint32_t)((uint64_t)(ty + 1u) * sh / th);
        if (y1 <= y0) y1 = y0 + 1u;
        for (uint32_t tx = 0u; tx < tw; tx++) {
            uint32_t x0 = (uint32_t)((uint64_t)tx * sw / tw), x1 = (uint32_t)((uint64_t)(tx + 1u) * sw / tw);
            if (x1 <= x0) x1 = x0 + 1u;
            uint32_t r = 0u, g = 0u, b = 0u, n = 0u;
            for (uint32_t y = y0; y < y1 && y < sh; y++) {
                const uint8_t *row = src + (size_t)y * stride;
                for (uint32_t x = x0; x < x1 && x < sw; x++) {
                    uint32_t p = sl_cap_px(row, x, bpp);
                    r += p >> 16;
                    g += (p >> 8) & 0xFFu;
                    b += p & 0xFFu;
                    n++;
                }
            }
            if (!n) n = 1u;
            dst[(size_t)ty * pitch_px + tx] = (r / n) << 16 | (g / n) << 8 | (b / n);
        }
    }
}

// ------------------------------------------------------------ the list

typedef struct {
    const uint8_t *px;
    size_t stride;
    uint32_t w, h;
} sl_cap_src_t;

static int sl_cap_window_src(const sl_window_t *win, sl_cap_src_t *s) {
    if (!win || !win->client_surface || !win->cache_valid || !win->client_width || !win->client_height) return 0;
    s->px = win->client_surface;
    s->stride = win->client_stride;
    s->w = win->client_width;
    s->h = win->client_height;
    return 1;
}

int sl_capture_window_thumb(const sl_ctx_t *ctx, const sl_window_t *win, uint32_t *dst, uint32_t tw, uint32_t th) {
    sl_cap_src_t s;
    if (!ctx || !dst || !tw || !th || !sl_cap_window_src(win, &s)) return 0;
    // only what the app draws, not the title bar and the frame kept with it
    sl_win_rect_t in = sl_window_inside(win);
    uint32_t bx, by, bw, bh;
    sl_window_body_rect(win, &bx, &by, &bw, &bh);
    if ((int64_t)bx >= in.x && (int64_t)by >= in.y) {
        uint32_t dx = (uint32_t)((int64_t)bx - in.x), dy = (uint32_t)((int64_t)by - in.y);
        if (bw && bh && dx + bw <= s.w && dy + bh <= s.h) {
            s.px += (size_t)dy * s.stride + (size_t)dx * ctx->bytespp;
            s.w = bw;
            s.h = bh;
        }
    }
    uint32_t w = s.w, h = (uint32_t)((uint64_t)s.w * th / tw);   // the box's shape, as much of the window as it holds
    if (h > s.h) {
        h = s.h;
        w = (uint32_t)((uint64_t)s.h * tw / th);
    }
    if (!w || !h) return 0;
    sl_cap_thumb(s.px, s.stride, ctx->bytespp, w, h, dst, tw, tw, th);
    for (size_t i = 0u; i < (size_t)tw * th; i++) dst[i] |= 0xFF000000u;
    return 1;
}

static int sl_cap_screen_src(const sl_ctx_t *ctx, sl_cap_src_t *s) {
    if (!ctx || !ctx->frame || !ctx->fb.width || !ctx->fb.height) return 0;
    s->px = ctx->frame;
    s->stride = ctx->row_stride;
    s->w = ctx->fb.width;
    s->h = ctx->fb.height;
    return 1;
}

// The bundle path as one token (a space as "\ ", "-" for none) and the title
// as the rest of the line, escaped as OPEN_FILE's path.
static size_t sl_cap_escape(char *out, size_t cap, const char *s, int token) {
    size_t n = 0u;
    if (token && (!s || !s[0])) s = "-";
    for (size_t i = 0u; s && s[i] && n + 3u < cap; i++) {
        char c = s[i];
        if (c == '\\') { out[n++] = '\\'; out[n++] = '\\'; }
        else if (c == '\n') { out[n++] = '\\'; out[n++] = 'n'; }
        else if (c == '\r') { out[n++] = '\\'; out[n++] = 'r'; }
        else if (c == '\t') { out[n++] = '\\'; out[n++] = 't'; }
        else if (c == ' ' && token) { out[n++] = '\\'; out[n++] = ' '; }
        else out[n++] = c;
    }
    out[n] = '\0';
    return n;
}

void sl_capture_list(sl_ctx_t *ctx, void *app, uint32_t tw, uint32_t th) {
    sl_cap_app_t *c = sl_cap_find(app, 1);
    if (!c) {
        sl_cap_line(app, "@SLUI HOST CAPTURE_LIST 0 0 0 0 0\n");
        return;
    }
    c->pid = sl_app_host_pid(app);
    sl_cap_shm_free(&c->list_id, &c->list_base, &c->list_len);
    if (!tw) tw = 1u;
    if (!th) th = 1u;
    if (tw > PEOS_CAPLIST_THUMB_MAX) tw = PEOS_CAPLIST_THUMB_MAX;
    if (th > PEOS_CAPLIST_THUMB_MAX) th = PEOS_CAPLIST_THUMB_MAX;

    sl_window_t *wins[PEOS_CAPLIST_MAX - 1u];
    const char *bundles[PEOS_CAPLIST_MAX - 1u];
    size_t nwin = sl_windows_capture_order(ctx, wins, bundles, PEOS_CAPLIST_MAX - 1u);
    uint32_t count = (uint32_t)nwin + 1u;
    size_t head = (sizeof(peos_caplist_shm_t) + 4095u) & ~(size_t)4095u;
    size_t cell = (size_t)tw * th * 4u;
    uint64_t t0 = peos_time_ns();
    if (!sl_cap_shm(c->pid, head + cell * count, &c->list_id, &c->list_base, &c->list_len)) {
        sl_cap_line(app, "@SLUI HOST CAPTURE_LIST 0 0 0 0 0\n");
        sl_cap_release_if_idle(c);
        return;
    }
    memset(c->list_base, 0, head + cell * count);   // the cells black
    peos_caplist_shm_t *L = (peos_caplist_shm_t *)(void *)c->list_base;
    L->magic = PEOS_CAPLIST_MAGIC;
    L->version = PEOS_CAPLIST_VERSION;
    L->count = count;
    L->cell_w = tw;
    L->cell_h = th;
    L->entry_size = (uint32_t)sizeof(peos_caplist_entry_t);
    L->format = PEOS_CAPTURE_FORMAT_XRGB8888;
    for (uint32_t i = 0u; i < count; i++) {
        peos_caplist_entry_t *e = &L->entries[i];
        const sl_window_t *win = i ? wins[i - 1u] : NULL;
        sl_cap_src_t s;
        int have = i ? sl_cap_window_src(win, &s) : sl_cap_screen_src(ctx, &s);
        e->kind = i ? PEOS_CAPTURE_KIND_WINDOW : PEOS_CAPTURE_KIND_SCREEN;
        e->source = i ? win->serial : PEOS_CAPTURE_SOURCE_SCREEN;
        e->width = i ? (win->client_width ? win->client_width : win->width) : ctx->fb.width;
        e->height = i ? (win->client_height ? win->client_height : win->height) : ctx->fb.height;
        e->flags = (i && win->minimized) ? PEOS_CAPTURE_MINIMIZED : 0u;
        e->thumb_offset = (uint32_t)(head + cell * i);
        e->thumb_pitch = tw * 4u;
        if (have) {
            sl_cap_fit(s.w, s.h, tw, th, &e->thumb_w, &e->thumb_h);
            sl_cap_thumb(s.px, s.stride, ctx->bytespp, s.w, s.h, (uint32_t *)(void *)(c->list_base + e->thumb_offset),
                         tw, e->thumb_w, e->thumb_h);
        } else {
            e->flags |= PEOS_CAPTURE_NO_THUMB;
        }
    }
    printf("starlight: capture list: %u sources, thumbnails %ux%u in %llu us\n", (unsigned)count, (unsigned)tw,
           (unsigned)th, (unsigned long long)((peos_time_ns() - t0) / 1000ull));
    sl_cap_line(app, "@SLUI HOST CAPTURE_LIST %llu %llu %u %u %u\n", (unsigned long long)c->list_id,
                (unsigned long long)c->list_len, (unsigned)count, (unsigned)tw, (unsigned)th);
    for (uint32_t i = 0u; i < count; i++) {
        const peos_caplist_entry_t *e = &L->entries[i];
        char bundle[300], title[160];
        sl_cap_escape(bundle, sizeof(bundle), i ? bundles[i - 1u] : "", 1);
        sl_cap_escape(title, sizeof(title), i ? wins[i - 1u]->title : "", 0);
        // "@SLUI HOST CAPTURE_ITEM i kind source w h flags bundle title"
        sl_cap_line(app, "@SLUI HOST CAPTURE_ITEM %u %u %u %u %u %u %s %s\n", (unsigned)i, (unsigned)e->kind,
                    (unsigned)e->source, (unsigned)e->width, (unsigned)e->height, (unsigned)e->flags, bundle, title);
    }
}

// ------------------------------------------------------------ the frames

void sl_capture_start(sl_ctx_t *ctx, void *app, uint32_t source, uint32_t fps, uint32_t max_w, uint32_t max_h) {
    sl_cap_app_t *c = sl_cap_find(app, 1);
    if (!c) {
        sl_cap_line(app, "@SLUI EVENT CAPTURE_END %u 3\n", (unsigned)source);
        return;
    }
    if (c->active) {   // one at a time: a new one replaces it
        uint32_t old = c->source;
        sl_cap_end_capture(c);
        sl_cap_line(app, "@SLUI EVENT CAPTURE_END %u 0\n", (unsigned)old);
    }
    c->pid = sl_app_host_pid(app);
    sl_cap_src_t s;
    uint8_t kind = source == PEOS_CAPTURE_SOURCE_SCREEN ? PEOS_CAPTURE_KIND_SCREEN : PEOS_CAPTURE_KIND_WINDOW;
    uint32_t sw = 0u, sh = 0u;
    if (kind == PEOS_CAPTURE_KIND_SCREEN) {
        if (sl_cap_screen_src(ctx, &s)) sw = s.w, sh = s.h;
    } else {
        const sl_window_t *win = sl_window_by_serial(source);
        if (win) {   // its cache's size, else what it will be (not drawn yet)
            sw = win->client_width ? win->client_width : (win->width > 20u ? win->width - 20u : win->width);
            sh = win->client_height ? win->client_height : (win->height > 20u ? win->height - 20u : win->height);
        }
    }
    if (!sw || !sh) {
        printf("starlight: capture start source %u refused: no such source\n", (unsigned)source);
        sl_cap_line(app, "@SLUI EVENT CAPTURE_END %u 2\n", (unsigned)source);
        sl_cap_release_if_idle(c);
        return;
    }
    if (max_w > SL_CAP_MAX_SIDE || !max_w) max_w = SL_CAP_MAX_SIDE;
    if (max_h > SL_CAP_MAX_SIDE || !max_h) max_h = SL_CAP_MAX_SIDE;
    uint32_t bw = 0u, bh = 0u;
    sl_cap_fit(sw, sh, max_w, max_h, &bw, &bh);
    size_t pitch = (size_t)bw * 4u;
    size_t slot = ((pitch * bh) + 4095u) & ~(size_t)4095u;
    if (!sl_cap_shm(c->pid, PEOS_CAPTURE_SHM_HEADER_BYTES + slot * PEOS_CAPTURE_SHM_SLOTS, &c->shm_id, &c->base,
                    &c->len)) {
        printf("starlight: capture start source %u: no memory for %ux%u\n", (unsigned)source, (unsigned)bw,
               (unsigned)bh);
        sl_cap_line(app, "@SLUI EVENT CAPTURE_END %u 3\n", (unsigned)source);
        sl_cap_release_if_idle(c);
        return;
    }
    if (!fps) fps = 30u;
    if (fps > SL_CAP_MAX_FPS) fps = SL_CAP_MAX_FPS;
    c->active = 1u;
    g_cap_active++;
    c->kind = kind;
    c->source = source;
    c->buf_w = bw;
    c->buf_h = bh;
    c->pitch = (uint32_t)pitch;
    c->slot_size = (uint32_t)slot;
    c->interval_ns = 1000000000ull / fps;
    c->last_ns = 0u;
    c->pending = 1u;   // the first frame at once: what is there now
    c->pending_full = 1u;
    c->ptr_kind = -1;
    c->ptr_src = c->ptr_img = (sl_cap_rect_t){ 0u, 0u, 0u, 0u };
    c->held = 0u;
    c->seq = 0u;
    c->src_w = c->src_h = c->out_w = c->out_h = 0u;
    memset(c->slot_seq, 0, sizeof(c->slot_seq));
    memset(c->hist, 0, sizeof(c->hist));
    c->frames = c->full_frames = c->same = 0u;
    c->copy_ns = c->full_copy_ns = c->copy_max_ns = 0u;
    c->hdr = (peos_capture_shm_t *)(void *)c->base;
    memset(c->base, 0, PEOS_CAPTURE_SHM_HEADER_BYTES);
    c->hdr->magic = PEOS_CAPTURE_SHM_MAGIC;
    c->hdr->version = PEOS_CAPTURE_SHM_VERSION;
    c->hdr->slot_count = PEOS_CAPTURE_SHM_SLOTS;
    c->hdr->slot_size = c->slot_size;
    c->hdr->width = bw;
    c->hdr->height = bh;
    c->hdr->pitch = c->pitch;
    c->hdr->format = PEOS_CAPTURE_FORMAT_XRGB8888;
    c->hdr->source = source;
    c->hdr->kind = kind;
    printf("starlight: capture start source %u (%s %ux%u) as %ux%u at %u fps\n", (unsigned)source,
           kind == PEOS_CAPTURE_KIND_SCREEN ? "screen" : "window", (unsigned)sw, (unsigned)sh, (unsigned)bw,
           (unsigned)bh, (unsigned)fps);
    // "@SLUI HOST CAPTURE id len source w h pitch"
    sl_cap_line(app, "@SLUI HOST CAPTURE %llu %llu %u %u %u %u\n", (unsigned long long)c->shm_id,
                (unsigned long long)c->len, (unsigned)source, (unsigned)bw, (unsigned)bh, (unsigned)c->pitch);
}

void sl_capture_stop(void *app) {
    sl_cap_app_t *c = sl_cap_find(app, 0);
    if (!c || !c->active) return;
    uint32_t source = c->source;
    sl_cap_end_capture(c);
    sl_cap_line(app, "@SLUI EVENT CAPTURE_END %u 0\n", (unsigned)source);
    sl_cap_release_if_idle(c);
}

void sl_capture_ack(void *app) {
    sl_cap_app_t *c = sl_cap_find(app, 0);
    // The line itself woke this round: the frame held back goes out at its end
    // (sl_capture_frame), now that the app moved consumer_seq.
    (void)c;
}

void sl_capture_app_gone(void *app) {
    sl_cap_app_t *c = sl_cap_find(app, 0);
    if (!c) return;
    sl_cap_end_capture(c);
    sl_cap_shm_free(&c->list_id, &c->list_base, &c->list_len);
    c->app = NULL;
}

void sl_capture_window_gone(uint32_t serial) {
    for (uint32_t i = 0u; serial && g_cap_active && i < SL_CAP_APPS; i++) {
        sl_cap_app_t *c = &g_cap[i];
        if (!c->app || !c->active || c->kind != PEOS_CAPTURE_KIND_WINDOW || c->source != serial) continue;
        c->hdr->ended = 1u;
        sl_cap_end_capture(c);
        sl_cap_line(c->app, "@SLUI EVENT CAPTURE_END %u 1\n", (unsigned)serial);
        sl_cap_release_if_idle(c);
    }
}

static void sl_cap_add(sl_cap_app_t *c, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (!w || !h) return;
    if (!c->pending || c->pend.x1 <= c->pend.x0) {
        c->pend = (sl_cap_rect_t){ x, y, x + w, y + h };
    } else {
        if (x < c->pend.x0) c->pend.x0 = x;
        if (y < c->pend.y0) c->pend.y0 = y;
        if (x + w > c->pend.x1) c->pend.x1 = x + w;
        if (y + h > c->pend.y1) c->pend.y1 = y + h;
    }
    c->pending = 1u;
}

void sl_capture_window_drawn(const sl_window_t *win, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    for (uint32_t i = 0u; win && g_cap_active && i < SL_CAP_APPS; i++) {
        sl_cap_app_t *c = &g_cap[i];
        if (c->app && c->active && c->kind == PEOS_CAPTURE_KIND_WINDOW && c->source == win->serial)
            sl_cap_add(c, x, y, w, h);
    }
}

static sl_cap_rect_t sl_cap_rect_union(sl_cap_rect_t a, sl_cap_rect_t b) {
    if (a.x1 <= a.x0 || a.y1 <= a.y0) return b;
    if (b.x1 <= b.x0 || b.y1 <= b.y0) return a;
    return (sl_cap_rect_t){ a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1,
                            a.y1 > b.y1 ? a.y1 : b.y1 };
}

// The region r of the image (ow x oh) from the source: rows copied as they
// are at the same size, else each pixel the nearest one.
static void sl_cap_copy(sl_cap_app_t *c, const sl_cap_src_t *s, uint8_t bpp, uint8_t *dst, uint32_t ow, uint32_t oh,
                        sl_cap_rect_t r) {
    if (r.x1 > ow) r.x1 = ow;
    if (r.y1 > oh) r.y1 = oh;
    if (r.x1 <= r.x0 || r.y1 <= r.y0) return;
    if (ow == s->w && oh == s->h && bpp == 4u) {
        size_t bytes = (size_t)(r.x1 - r.x0) * 4u;
        for (uint32_t y = r.y0; y < r.y1; y++)
            memcpy(dst + (size_t)y * c->pitch + (size_t)r.x0 * 4u, s->px + (size_t)y * s->stride + (size_t)r.x0 * 4u,
                   bytes);
        return;
    }
    if (c->xmap_len != ow) {
        free(c->xmap);
        c->xmap = (uint32_t *)malloc((size_t)ow * sizeof(uint32_t));
        c->xmap_len = c->xmap ? ow : 0u;
        if (!c->xmap) return;
    }
    for (uint32_t x = 0u; x < ow; x++) c->xmap[x] = (uint32_t)((uint64_t)x * s->w / ow);
    for (uint32_t y = r.y0; y < r.y1; y++) {
        const uint8_t *row = s->px + (size_t)((uint64_t)y * s->h / oh) * s->stride;
        uint32_t *out = (uint32_t *)(void *)(dst + (size_t)y * c->pitch);
        if (bpp == 4u) {
            const uint32_t *in = (const uint32_t *)(const void *)row;
            for (uint32_t x = r.x0; x < r.x1; x++) out[x] = in[c->xmap[x]];
        } else {
            for (uint32_t x = r.x0; x < r.x1; x++) out[x] = sl_cap_px(row, c->xmap[x], bpp);
        }
    }
}

// Where, inside r, the image made from the source differs from prev (the
// last frame, of the same size): the box around it, empty when nothing does.
// A window drawn again the same (an app's log line redraws it) gives no frame.
static sl_cap_rect_t sl_cap_diff(sl_cap_app_t *c, const sl_cap_src_t *s, uint8_t bpp, const uint8_t *prev, uint32_t ow,
                                 uint32_t oh, sl_cap_rect_t r) {
    sl_cap_rect_t box = { 0u, 0u, 0u, 0u };
    uint8_t same_size = ow == s->w && oh == s->h;
    if (!same_size) {
        if (c->xmap_len != ow) {
            free(c->xmap);
            c->xmap = (uint32_t *)malloc((size_t)ow * sizeof(uint32_t));
            c->xmap_len = c->xmap ? ow : 0u;
            if (!c->xmap) return r;   // cannot tell: all of it
        }
        for (uint32_t x = 0u; x < ow; x++) c->xmap[x] = (uint32_t)((uint64_t)x * s->w / ow);
    }
    for (uint32_t y = r.y0; y < r.y1; y++) {
        const uint8_t *row = s->px + (size_t)(same_size ? y : (uint32_t)((uint64_t)y * s->h / oh)) * s->stride;
        const uint32_t *old = (const uint32_t *)(const void *)(prev + (size_t)y * c->pitch);
        uint32_t first = UINT32_MAX, last = 0u;
        if (same_size && bpp == 4u) {
            const uint32_t *in = (const uint32_t *)(const void *)row;
            if (memcmp(in + r.x0, old + r.x0, (size_t)(r.x1 - r.x0) * 4u) == 0) continue;
            for (uint32_t x = r.x0; x < r.x1; x++) {
                if (in[x] != old[x]) {
                    if (first == UINT32_MAX) first = x;
                    last = x;
                }
            }
        } else {
            for (uint32_t x = r.x0; x < r.x1; x++) {
                uint32_t sx = same_size ? x : c->xmap[x];
                uint32_t v = bpp == 4u ? ((const uint32_t *)(const void *)row)[sx] : sl_cap_px(row, sx, bpp);
                if (v != old[x]) {
                    if (first == UINT32_MAX) first = x;
                    last = x;
                }
            }
        }
        if (first == UINT32_MAX) continue;
        box = sl_cap_rect_union(box, (sl_cap_rect_t){ first, y, last + 1u, y + 1u });
    }
    return box;
}

// The same, but not in the hole (where the last frame has the pointer): what
// is under it is made again in every frame, and at rest it is no change.
static sl_cap_rect_t sl_cap_diff_around(sl_cap_app_t *c, const sl_cap_src_t *s, uint8_t bpp, const uint8_t *prev, uint32_t ow,
                                        uint32_t oh, sl_cap_rect_t r, sl_cap_rect_t hole) {
    if (hole.x0 < r.x0) hole.x0 = r.x0;
    if (hole.y0 < r.y0) hole.y0 = r.y0;
    if (hole.x1 > r.x1) hole.x1 = r.x1;
    if (hole.y1 > r.y1) hole.y1 = r.y1;
    if (hole.x1 <= hole.x0 || hole.y1 <= hole.y0) return sl_cap_diff(c, s, bpp, prev, ow, oh, r);
    const sl_cap_rect_t part[4] = { { r.x0, r.y0, r.x1, hole.y0 }, { r.x0, hole.y0, hole.x0, hole.y1 },
                                    { hole.x1, hole.y0, r.x1, hole.y1 }, { r.x0, hole.y1, r.x1, r.y1 } };
    sl_cap_rect_t box = { 0u, 0u, 0u, 0u };
    for (uint32_t i = 0u; i < 4u; i++)
        if (part[i].x1 > part[i].x0 && part[i].y1 > part[i].y0)
            box = sl_cap_rect_union(box, sl_cap_diff(c, s, bpp, prev, ow, oh, part[i]));
    return box;
}

// ------------------------------------------------------------ the pointer

// Which pointer is over the source and where, in the source's pixels, cut to
// it; -1 when none is: hidden, elsewhere, over a window in front of this one.
// ox, oy: the source's corner in the frame.
static int sl_cap_pointer(const sl_ctx_t *ctx, const sl_cap_app_t *c, const sl_cap_src_t *s, sl_cap_rect_t *r, int64_t *ox,
                          int64_t *oy) {
    uint32_t x, y, w, h;
    int kind = -1;
    *r = (sl_cap_rect_t){ 0u, 0u, 0u, 0u };
    *ox = *oy = 0;
    if (!sl_cursor_place(ctx, &x, &y, &w, &h, &kind)) return -1;
    if (c->kind == PEOS_CAPTURE_KIND_WINDOW) {
        const sl_window_t *win = sl_windows_top_at(ctx->cursor_x, ctx->cursor_y);
        if (!win || win->serial != c->source) return -1;
        sl_win_rect_t in = sl_window_inside(win);
        *ox = in.x;
        *oy = in.y;
    }
    int64_t x0 = (int64_t)x - *ox, y0 = (int64_t)y - *oy, x1 = x0 + w, y1 = y0 + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int64_t)s->w) x1 = s->w;
    if (y1 > (int64_t)s->h) y1 = s->h;
    if (x1 <= x0 || y1 <= y0) return -1;
    *r = (sl_cap_rect_t){ (uint32_t)x0, (uint32_t)y0, (uint32_t)x1, (uint32_t)y1 };
    return kind;
}

static int sl_cap_same_rect(sl_cap_rect_t a, sl_cap_rect_t b) {
    return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1;
}

// The source's rect r in the image's pixels, rounded out.
static sl_cap_rect_t sl_cap_to_image(sl_cap_rect_t r, const sl_cap_src_t *s, uint32_t ow, uint32_t oh) {
    sl_cap_rect_t d = { 0u, 0u, 0u, 0u };
    if (r.x1 <= r.x0 || r.y1 <= r.y0) return d;
    d.x0 = (uint32_t)((uint64_t)r.x0 * ow / s->w);
    d.y0 = (uint32_t)((uint64_t)r.y0 * oh / s->h);
    d.x1 = (uint32_t)(((uint64_t)r.x1 * ow + s->w - 1u) / s->w) + 1u;
    d.y1 = (uint32_t)(((uint64_t)r.y1 * oh + s->h - 1u) / s->h) + 1u;
    if (d.x1 > ow) d.x1 = ow;
    if (d.y1 > oh) d.y1 = oh;
    return d;
}

// The pointer into the image: drawn over the source's pixels aside, then taken
// into the image as they are (the same pixels of the source).
static void sl_cap_draw_pointer(const sl_ctx_t *ctx, const sl_cap_src_t *s, sl_cap_rect_t src, int64_t ox, int64_t oy,
                                uint8_t *dst, uint32_t pitch, uint32_t ow, uint32_t oh, sl_cap_rect_t img) {
    uint32_t w = src.x1 - src.x0, h = src.y1 - src.y0;
    uint32_t *px = (uint32_t *)malloc((size_t)w * h * 4u);
    if (!px) return;
    for (uint32_t y = 0u; y < h; y++) {
        const uint8_t *row = s->px + (size_t)(src.y0 + y) * s->stride;
        if (ctx->bytespp == 4u) memcpy(px + (size_t)y * w, (const uint32_t *)(const void *)row + src.x0, (size_t)w * 4u);
        else for (uint32_t x = 0u; x < w; x++) px[(size_t)y * w + x] = sl_cap_px(row, src.x0 + x, ctx->bytespp);
    }
    sl_target_t t = { (uint8_t *)px, (size_t)w * 4u, 4u, 0, 0, (int32_t)w, (int32_t)h };
    sl_cursor_draw_into(ctx, &t, (int32_t)(ox + src.x0), (int32_t)(oy + src.y0));
    for (uint32_t y = img.y0; y < img.y1; y++) {
        uint32_t sy = (uint32_t)((uint64_t)y * s->h / oh);
        if (sy < src.y0 || sy >= src.y1) continue;
        uint32_t *out = (uint32_t *)(void *)(dst + (size_t)y * pitch);
        for (uint32_t x = img.x0; x < img.x1; x++) {
            uint32_t sx = (uint32_t)((uint64_t)x * s->w / ow);
            if (sx >= src.x0 && sx < src.x1) out[x] = px[(size_t)(sy - src.y0) * w + (sx - src.x0)];
        }
    }
    free(px);
}

static void sl_cap_produce(sl_ctx_t *ctx, sl_cap_app_t *c, uint64_t now) {
    if (!c->pending) return;
    uint64_t due = c->last_ns ? c->last_ns + c->interval_ns : 0u;
    if (now < due) {   // too early: once, at its time
        sl_wake_at(due);
        return;
    }
    sl_cap_src_t s;
    if (c->kind == PEOS_CAPTURE_KIND_SCREEN) {
        if (!sl_cap_screen_src(ctx, &s)) return;
    } else {
        const sl_window_t *win = sl_window_by_serial(c->source);
        if (!win || win->minimized || !sl_cap_window_src(win, &s)) return;   // when it is drawn again
    }
    // Frame n goes in slot n % 3, over frame n - 3: only once the app reads
    // n - 2 or later (it reads nothing older than consumer_seq).
    uint32_t n = c->seq + 1u;
    if (n > PEOS_CAPTURE_SHM_SLOTS) {
        uint32_t consumer = __atomic_load_n(&c->hdr->consumer_seq, __ATOMIC_ACQUIRE);
        if (consumer + 2u < n) {
            __atomic_store_n(&c->hdr->waiting, 1u, __ATOMIC_SEQ_CST);
            consumer = __atomic_load_n(&c->hdr->consumer_seq, __ATOMIC_SEQ_CST);
            if (consumer + 2u < n) {
                if (!c->held) printf("starlight: capture source %u: frame %u held for the app\n", (unsigned)c->source,
                                     (unsigned)n);
                c->held = 1u;
                return;   // CAPTURE_ACK brings it
            }
        }
    }
    __atomic_store_n(&c->hdr->waiting, 0u, __ATOMIC_RELEASE);
    c->held = 0u;

    uint32_t ow = 0u, oh = 0u;
    sl_cap_fit(s.w, s.h, c->buf_w, c->buf_h, &ow, &oh);
    uint8_t full = c->pending_full;
    if (s.w != c->src_w || s.h != c->src_h || ow != c->out_w || oh != c->out_h) {
        full = 1u;
        memset(c->slot_seq, 0, sizeof(c->slot_seq));   // their images are of another size
    }
    sl_cap_rect_t ptr_src;
    int64_t ox, oy;
    int kind = sl_cap_pointer(ctx, c, &s, &ptr_src, &ox, &oy);
    sl_cap_rect_t ptr = sl_cap_to_image(ptr_src, &s, ow, oh);
    uint8_t moved = kind != c->ptr_kind || !sl_cap_same_rect(ptr_src, c->ptr_src);
    sl_cap_rect_t d = { 0u, 0u, ow, oh };
    if (!full) {   // the source's damage in the image's pixels, rounded out
        sl_cap_rect_t p = c->pend;
        if (p.x1 > s.w) p.x1 = s.w;
        if (p.y1 > s.h) p.y1 = s.h;
        if ((p.x1 <= p.x0 || p.y1 <= p.y0) && !moved) {
            c->pending = 0u;   // outside of it: nothing changed
            return;
        }
        d = sl_cap_to_image(p, &s, ow, oh);
    }
    uint32_t prev_slot = (n - 1u) % PEOS_CAPTURE_SHM_SLOTS;
    if (!full && c->seq && c->slot_seq[prev_slot] == c->seq) {   // only what really changed
        const uint8_t *prev = c->base + PEOS_CAPTURE_SHM_HEADER_BYTES + (size_t)prev_slot * c->slot_size;
        d = sl_cap_diff_around(c, &s, ctx->bytespp, prev, ow, oh, d, c->ptr_img);
        if ((d.x1 <= d.x0 || d.y1 <= d.y0) && !moved) {   // drawn again the same: no frame
            c->pending = 0u;
            c->pend = (sl_cap_rect_t){ 0u, 0u, 0u, 0u };
            c->same++;
            return;
        }
    }
    // Where the pointer was, and is (made again in every frame).
    if (moved) d = sl_cap_rect_union(d, sl_cap_rect_union(c->ptr_img, ptr));
    else if (d.x0 < ptr.x1 && ptr.x0 < d.x1 && d.y0 < ptr.y1 && ptr.y0 < d.y1) d = sl_cap_rect_union(d, ptr);
    uint32_t slot = n % PEOS_CAPTURE_SHM_SLOTS;
    // What the slot lacks: frame n - 3 is there, so the damage of n - 2, n - 1 and n.
    sl_cap_rect_t region = { 0u, 0u, ow, oh };
    if (!full && n > PEOS_CAPTURE_SHM_SLOTS && c->slot_seq[slot] == n - PEOS_CAPTURE_SHM_SLOTS) {
        region = sl_cap_rect_union(sl_cap_rect_union(c->hist[(n - 2u) % PEOS_CAPTURE_SHM_SLOTS],
                                                     c->hist[(n - 1u) % PEOS_CAPTURE_SHM_SLOTS]), d);
    }
    uint8_t whole = region.x0 == 0u && region.y0 == 0u && region.x1 >= ow && region.y1 >= oh;
    uint8_t *dst = c->base + PEOS_CAPTURE_SHM_HEADER_BYTES + (size_t)slot * c->slot_size;
    uint64_t t0 = peos_time_ns();
    sl_cap_copy(c, &s, ctx->bytespp, dst, ow, oh, region);
    if (kind >= 0) {
        sl_cap_copy(c, &s, ctx->bytespp, dst, ow, oh, ptr);   // without the one it had, whole
        sl_cap_draw_pointer(ctx, &s, ptr_src, ox, oy, dst, c->pitch, ow, oh, ptr);
    }
    c->ptr_kind = kind;
    c->ptr_src = ptr_src;
    c->ptr_img = ptr;
    uint64_t took = peos_time_ns() - t0;

    peos_capture_slot_t *si = &c->hdr->slots[slot];
    si->seq = n;
    si->width = ow;
    si->height = oh;
    si->dmg_x = d.x0;
    si->dmg_y = d.y0;
    si->dmg_w = d.x1 - d.x0;
    si->dmg_h = d.y1 - d.y0;
    si->time_ns = t0;
    __atomic_store_n(&c->hdr->ready_slot, slot, __ATOMIC_RELEASE);
    __atomic_store_n(&c->hdr->ready_seq, n, __ATOMIC_RELEASE);
    c->slot_seq[slot] = n;
    c->hist[n % PEOS_CAPTURE_SHM_SLOTS] = d;
    c->seq = n;
    c->src_w = s.w;
    c->src_h = s.h;
    c->out_w = ow;
    c->out_h = oh;
    c->pending = 0u;
    c->pending_full = 0u;
    c->pend = (sl_cap_rect_t){ 0u, 0u, 0u, 0u };
    c->last_ns = now;
    c->frames++;
    c->copy_ns += took;
    if (took > c->copy_max_ns) c->copy_max_ns = took;
    if (whole) {
        c->full_frames++;
        c->full_copy_ns += took;
    }
    if (n <= SL_CAP_LOG_FRAMES) {
        printf("starlight: capture frame %u of source %u: %ux%u, copied %ux%u in %llu us\n", (unsigned)n,
               (unsigned)c->source, (unsigned)ow, (unsigned)oh, (unsigned)(region.x1 - region.x0),
               (unsigned)(region.y1 - region.y0), (unsigned long long)(took / 1000ull));
    }
    // "@SLUI EVENT CAPTURE seq slot w h dx dy dw dh"
    sl_cap_line(c->app, "@SLUI EVENT CAPTURE %u %u %u %u %u %u %u %u\n", (unsigned)n, (unsigned)slot, (unsigned)ow,
                (unsigned)oh, (unsigned)si->dmg_x, (unsigned)si->dmg_y, (unsigned)si->dmg_w, (unsigned)si->dmg_h);
}

void sl_capture_frame(sl_ctx_t *ctx, int screen_changed) {
    if (!g_cap_active) return;
    uint64_t now = peos_time_ns();
    for (uint32_t i = 0u; i < SL_CAP_APPS; i++) {
        sl_cap_app_t *c = &g_cap[i];
        if (!c->app || !c->active) continue;
        if (c->kind == PEOS_CAPTURE_KIND_SCREEN && screen_changed) {
            uint32_t x, y, w, h;
            if (sl_dirty_bounds(ctx, &x, &y, &w, &h)) sl_cap_add(c, x, y, w, h);
        }
        if (!c->pending) {   // the pointer alone moved
            sl_cap_src_t s;
            sl_cap_rect_t r;
            int64_t ox, oy;
            const sl_window_t *win = c->kind == PEOS_CAPTURE_KIND_WINDOW ? sl_window_by_serial(c->source) : NULL;
            if (c->kind == PEOS_CAPTURE_KIND_WINDOW ? sl_cap_window_src(win, &s) : sl_cap_screen_src(ctx, &s)) {
                int kind = sl_cap_pointer(ctx, c, &s, &r, &ox, &oy);
                if (kind != c->ptr_kind || !sl_cap_same_rect(r, c->ptr_src)) c->pending = 1u;
            }
        }
        sl_cap_produce(ctx, c, now);
    }
}
