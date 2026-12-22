#include "clip_share.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "capture.h"     // sl_app_host_line, sl_app_host_pid
#include "clipboard.h"
#include "peos/peos.h"

#define SHARE_APPS 64u

typedef struct {
    void *app;
    uint8_t watch;
    // a picture the app is copying
    uint64_t in_id;
    uint32_t in_token, in_w, in_h;
    char in_name[SL_CLIPBOARD_NAME_MAX];
    // the one it is reading
    uint64_t out_id;
} share_t;
static share_t g_share[SHARE_APPS];

static share_t *share_of(void *app, int make) {
    share_t *empty = NULL;
    for (uint32_t i = 0u; app && i < SHARE_APPS; i++) {
        if (g_share[i].app == app) return &g_share[i];
        if (!g_share[i].app && !empty) empty = &g_share[i];
    }
    if (!app || !make || !empty) return NULL;
    memset(empty, 0, sizeof(*empty));
    empty->app = app;
    return empty;
}

static void share_line(void *app, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void share_line(void *app, const char *fmt, ...) {
    char line[128u + 2u * SL_CLIPBOARD_NAME_MAX];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n > 0 && (size_t)n < sizeof(line)) sl_app_host_line(app, line, (size_t)n);
}

static void share_drop(uint64_t *id) {
    if (*id) (void)peos_shm_destroy(*id);
    *id = 0u;
}

void sl_clip_share_begin(void *app, uint32_t token, uint32_t w, uint32_t h, const char *name) {
    share_t *s = share_of(app, 1);
    uint64_t len = (uint64_t)w * h * 4u;
    int64_t pid = sl_app_host_pid(app), id = -1;
    if (s) share_drop(&s->in_id);   // a second copy before the first one's pixels came
    if (s && pid > 0 && w && h && (uint64_t)w * h <= SL_CLIPBOARD_MAX_PIXELS) id = peos_shm_create((size_t)len);
    if (id > 0 && peos_shm_allow((uint64_t)id, (uint64_t)pid) != 0) {
        (void)peos_shm_destroy((uint64_t)id);
        id = -1;
    }
    if (id <= 0) {
        printf("starlight: clipboard: a picture of %ux%u refused\n", (unsigned)w, (unsigned)h);
        share_line(app, "@SLUI HOST CLIPBOARD_IMAGE %u 0 0\n", (unsigned)token);
        return;
    }
    s->in_id = (uint64_t)id;
    s->in_token = token;
    s->in_w = w;
    s->in_h = h;
    snprintf(s->in_name, sizeof(s->in_name), "%s", name ? name : "");
    share_line(app, "@SLUI HOST CLIPBOARD_IMAGE %u %llu %llu\n", (unsigned)token, (unsigned long long)id,
               (unsigned long long)len);
}

void sl_clip_share_done(sl_ctx_t *ctx, void *app, uint32_t token, uint32_t ok) {
    share_t *s = share_of(app, 0);
    if (!s || !s->in_id || s->in_token != token) return;
    peos_shm_map_t map;
    uint64_t need = (uint64_t)s->in_w * s->in_h * 4u;
    if (ok && peos_shm_map(s->in_id, &map) == 0 && map.addr) {
        if (map.len >= need &&
            sl_clipboard_set_image((const uint32_t *)(uintptr_t)map.addr, s->in_w, s->in_h, s->in_name))
            sl_clipboard_notify_image(ctx);
        (void)peos_munmap(map.addr, map.len);
    }
    share_drop(&s->in_id);
}

void sl_clip_share_send(sl_ctx_t *ctx, void *app) {
    share_t *s = share_of(app, 1);
    uint32_t w = 0u, h = 0u;
    const char *name = NULL;
    const uint32_t *px = sl_clipboard_current_image(&w, &h, &name);
    if (!px) return;
    int64_t pid = sl_app_host_pid(app), id = -1;
    uint64_t len = (uint64_t)w * h * 4u;
    int ok = 0;
    if (s) share_drop(&s->out_id);
    if (s && pid > 0) id = peos_shm_create((size_t)len);
    if (id > 0) {
        peos_shm_map_t map;
        if (peos_shm_map((uint64_t)id, &map) == 0 && map.addr) {
            if (map.len >= len) {
                memcpy((void *)(uintptr_t)map.addr, px, (size_t)len);
                ok = peos_shm_allow((uint64_t)id, (uint64_t)pid) == 0;
            }
            (void)peos_munmap(map.addr, map.len);
        }
        if (!ok) (void)peos_shm_destroy((uint64_t)id);
    }
    if (!ok) {
        share_line(app, "@SLUI HOST CLIPBOARD_PICTURE 0 0 0 0 \n");
        return;
    }
    s->out_id = (uint64_t)id;
    share_line(app, "@SLUI HOST CLIPBOARD_PICTURE %llu %llu %u %u %s\n", (unsigned long long)id, (unsigned long long)len,
               (unsigned)w, (unsigned)h, name ? name : "");
    sl_clipboard_notify_pasted(ctx);
}

void sl_clip_share_sent(void *app, uint32_t id) {
    share_t *s = share_of(app, 0);
    if (s && s->out_id == id) share_drop(&s->out_id);
}

void sl_clip_share_watch(void *app, int on) {
    share_t *s = share_of(app, on);
    if (!s) return;
    s->watch = on ? 1u : 0u;
    if (on) share_line(app, "@SLUI HOST CLIPBOARD_KIND %u\n", (unsigned)sl_clipboard_kind());
}

void sl_clip_share_kind_changed(uint32_t kind) {
    for (uint32_t i = 0u; i < SHARE_APPS; i++)
        if (g_share[i].app && g_share[i].watch) share_line(g_share[i].app, "@SLUI HOST CLIPBOARD_KIND %u\n", (unsigned)kind);
}

void sl_clip_share_app_gone(void *app) {
    share_t *s = share_of(app, 0);
    if (!s) return;
    share_drop(&s->in_id);
    share_drop(&s->out_id);
    memset(s, 0, sizeof(*s));
}
