#include "widgets.h"

#include "starlight_internal.h"
#include "app_host.h"
#include "artemis.h"
#include "desktop.h"
#include "i18n.h"
#include "intro.h"
#include "notify.h"
#include "render/blit.h"
#include "render/pixels.h"
#include "render/surface.h"
#include "ui_sdk.h"
#include "peos/capability_parse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WG_FILE SL_RESOURCE_CONFIG_DIR "/widgets.cfg"
#define WG_FRAME_NS 33000000ull    // an app's widget is drawn at most 30 times a second

sl_wg_item_t g_sl_wg[SL_WG_MAX];
uint32_t g_sl_wg_n;
static uint8_t g_loaded, g_default;   // default: no file, the desktop as it comes

// ------------------------------------------------ the widgets there are

typedef struct {
    char id[SL_WG_ID];
    char title[64], app[64];
    char bundle[256];         // "" for PeOS's own
    sl_wg_decl_t d;           // sizes, card, rights (PeOS's own: medium, its size)
    uint8_t *mini;            // the panel's picture of it, or NULL
    uint8_t mini_stale;
} wg_entry_t;

static wg_entry_t *g_cat;
static uint32_t g_cat_n;
static uint8_t g_have_apps;   // the apps have been read once

static const char *const k_own[SL_DW_COUNT] = { "clock", "calendar", "volume", "cpu", "network" };

int sl_widgets_kind(const sl_wg_item_t *it) {
    if (strncmp(it->id, SL_WG_PEOS, sizeof(SL_WG_PEOS) - 1u) != 0) return SL_DW_APP;
    for (int k = 0; k < SL_DW_COUNT; k++)
        if (strcmp(it->id + sizeof(SL_WG_PEOS) - 1u, k_own[k]) == 0) return k;
    return SL_DW_APP;
}

static wg_entry_t *cat_find(const char *id) {
    for (uint32_t i = 0u; i < g_cat_n; i++)
        if (strcmp(g_cat[i].id, id) == 0) return &g_cat[i];
    return NULL;
}

int sl_widgets_night(const sl_wg_item_t *it) {
    const wg_entry_t *e = cat_find(it->id);
    return e && e->d.night;
}

static uint32_t radius_of(uint32_t w, uint32_t h) { return (w < h ? w : h) < 100u ? 26u : w <= 140u ? 30u : 34u; }

uint32_t sl_widgets_radius(const sl_wg_item_t *it) { return radius_of(it->w, it->h); }

static wg_entry_t *cat_add(void) {
    static uint32_t cap;
    if (!g_cat) cap = 0u;
    if (g_cat_n == cap) {
        uint32_t nc = cap ? cap * 2u : 16u;
        wg_entry_t *n = (wg_entry_t *)realloc(g_cat, nc * sizeof(*n));
        if (!n) return NULL;
        g_cat = n;
        cap = nc;
    }
    wg_entry_t *e = &g_cat[g_cat_n++];
    memset(e, 0, sizeof(*e));
    return e;
}

// An app that wants a newer PeOS (app.ini's min_peos=) would not start: its
// widgets are not among those to choose.
static int wants_newer(const char *ini) {
    const char *end = strstr(ini, "\n[");
    for (const char *l = ini; l && (!end || l < end); l = (l = strchr(l, '\n')) ? l + 1 : NULL) {
        if (strncmp(l, "min_peos=", 9u) != 0) continue;
        char v[16];
        size_t n = strcspn(l + 9, " \t\r\n#;");
        if (n >= sizeof(v)) return 1;
        memcpy(v, l + 9, n);
        v[n] = '\0';
        return !sl_launcher_runs_here(v);
    }
    return 0;
}

static void cat_build(sl_ctx_t *ctx) {
    (void)ctx;
    for (uint32_t i = 0u; i < g_cat_n; i++) free(g_cat[i].mini);
    g_cat_n = 0u;
    for (int k = 0; k < SL_DW_COUNT; k++) {
        wg_entry_t *e = cat_add();
        if (!e) return;
        char key[48];
        snprintf(e->id, sizeof(e->id), SL_WG_PEOS "%s", k_own[k]);
        snprintf(key, sizeof(key), "wg.own.%s", k_own[k]);
        snprintf(e->title, sizeof(e->title), "%s", sl_tr(key));
        snprintf(e->app, sizeof(e->app), "PeOS");
        e->d.sizes = 1u << SL_WG_MEDIUM;
        e->d.first = SL_WG_MEDIUM;
    }
    static char ini[16384];
    const char *path;
    for (size_t a = 0u; (path = sl_launcher_path_at(a)) != NULL; a++) {
        if (!path[0]) continue;
        char file[320];
        snprintf(file, sizeof(file), "%s/app.ini", path);
        size_t len = 0u;
        if (peos_read_file(file, strlen(file), ini, sizeof(ini) - 1u, &len) < 0) continue;
        ini[len < sizeof(ini) ? len : sizeof(ini) - 1u] = '\0';
        sl_wg_decl_t d[8];
        uint32_t n = sl_wg_manifest(ini, d, 8u);
        if (!n || wants_newer(ini)) continue;
        const char *name = strrchr(path, '/');
        name = name ? name + 1 : path;
        size_t nl = strlen(name);
        if (nl > 4u && strcmp(name + nl - 4u, ".app") == 0) nl -= 4u;
        const char *title = sl_launcher_title_for_bundle(path);
        for (uint32_t i = 0u; i < n; i++) {
            char id[SL_WG_ID];
            if (snprintf(id, sizeof(id), "%.*s:%s", (int)nl, name, d[i].name) >= (int)sizeof(id) || cat_find(id)) continue;
            wg_entry_t *e = cat_add();
            if (!e) return;
            snprintf(e->id, sizeof(e->id), "%s", id);
            snprintf(e->bundle, sizeof(e->bundle), "%s", path);
            snprintf(e->app, sizeof(e->app), "%s", title ? title : "App");
            e->d = d[i];
            char key[48];
            snprintf(key, sizeof(key), "widget.%s", d[i].name);   // String.lang, else app.ini's title
            snprintf(e->title, sizeof(e->title), "%s", d[i].title[0] ? d[i].title : d[i].name);
            sl_bundle_text(path, key, e->title, sizeof(e->title));
        }
    }
    g_have_apps = 1u;
}

static void entry_size(const wg_entry_t *e, uint32_t size, uint32_t *w, uint32_t *h) {
    if (e->bundle[0]) {
        *w = e->d.w[size];
        *h = e->d.h[size];
        return;
    }
    sl_wg_item_t it;
    snprintf(it.id, sizeof(it.id), "%s", e->id);
    sl_desk_widget_size(sl_widgets_kind(&it), w, h);
}

// ------------------------------------------------------------- the list

static void items_size(void) {
    for (uint32_t i = 0u; i < g_sl_wg_n; i++) {
        sl_wg_item_t *it = &g_sl_wg[i];
        const wg_entry_t *e = cat_find(it->id);
        it->w = it->h = 0u;
        if (!e) {
            int k = sl_widgets_kind(it);
            if (k < SL_DW_COUNT) sl_desk_widget_size(k, &it->w, &it->h);   // before the apps are read
            continue;
        }
        if (!(e->d.sizes & (1u << it->size))) it->size = e->d.first;   // a size it no longer has
        entry_size(e, it->size, &it->w, &it->h);
    }
}

static void list_load(void) {
    g_loaded = 1u;
    static char text[8192];
    size_t len = 0u;
    if (peos_read_file(WG_FILE, sizeof(WG_FILE) - 1u, text, sizeof(text) - 1u, &len) < 0) {
        g_default = 1u;
        return;
    }
    text[len < sizeof(text) ? len : sizeof(text) - 1u] = '\0';
    g_sl_wg_n = sl_wg_parse(text, g_sl_wg, SL_WG_MAX);
    g_default = 0u;
    printf("starlight: widgets: %u from " WG_FILE "\n", (unsigned)g_sl_wg_n);
}

// Written beside, then renamed over the old one: after a power cut the list
// is the old one or the new one.
static void list_save(void) {
    static char text[8192];
    size_t len = sl_wg_format(g_sl_wg, g_sl_wg_n, text, sizeof(text));
    FILE *f = len ? fopen(WG_FILE ".new", "w") : NULL;
    int ok = f && fwrite(text, 1u, len, f) == len;
    if (f && fclose(f) != 0) ok = 0;
    if (ok && rename(WG_FILE ".new", WG_FILE) != 0) ok = 0;
    g_default = 0u;
    printf("starlight: widgets: %u %s\n", (unsigned)g_sl_wg_n, ok ? "saved" : "NOT saved");
}

void sl_widgets_place(sl_ctx_t *ctx) {
    if (!g_loaded) list_load();
    if (g_default && !sl_widgets_editing()) g_sl_wg_n = sl_desk_widgets_default(ctx, g_sl_wg);
    items_size();
    sl_wg_rect_t room;
    sl_desk_widget_room(ctx, &room);
    sl_wg_place(g_sl_wg, g_sl_wg_n, &room);
}

// ---------------------------------------------------- the apps' widgets

typedef struct {
    uint8_t used, started, dirty, told;   // told: 0 nothing yet, 1 shown, 2 covered
    uint8_t state;                        // SL_HOST_WIDGET_* as last drawn
    uint8_t preview;                      // for the panel's picture, on no desktop
    size_t slot;
    char id[SL_WG_ID];
    uint32_t inst;
    uint64_t exec_mtime, drawn_ns;
    app_instance_t *task;
    sl_window_t win;
} wg_app_t;

#define WG_PREVIEWS 8u
static wg_app_t g_apps[SL_WG_MAX + WG_PREVIEWS];
#define WG_APPS (sizeof(g_apps) / sizeof(g_apps[0]))
static size_t g_free_slots[WG_APPS];   // slots of widgets that went: used again
static uint32_t g_free_n;

static wg_app_t *app_find(const char *id, uint32_t inst) {
    for (uint32_t i = 0u; i < WG_APPS; i++)
        if (g_apps[i].used && g_apps[i].inst == inst && strcmp(g_apps[i].id, id) == 0) return &g_apps[i];
    return NULL;
}

static sl_wg_item_t *item_of(const wg_app_t *a) {
    for (uint32_t i = 0u; !a->preview && i < g_sl_wg_n; i++)
        if (g_sl_wg[i].inst == a->inst && strcmp(g_sl_wg[i].id, a->id) == 0) return &g_sl_wg[i];
    return NULL;
}

static uint64_t exec_mtime(const char *bundle) {
    char path[320];
    peos_stat_t st;
    snprintf(path, sizeof(path), "%s/app.bin", bundle);
    memset(&st, 0, sizeof(st));
    return (int64_t)peos_stat(path, strlen(path), &st, sizeof(st)) < 0 ? 0u : (uint64_t)st.mtime_ns;
}

static wg_app_t *app_add(const char *id, uint32_t inst, int preview) {
    for (uint32_t i = 0u; i < WG_APPS; i++) {
        wg_app_t *a = &g_apps[i];
        if (a->used) continue;
        memset(a, 0, sizeof(*a));
        a->used = 1u;
        a->inst = inst;
        a->preview = (uint8_t)preview;
        a->state = SL_HOST_WIDGET_STARTING;
        snprintf(a->id, sizeof(a->id), "%s", id);
        return a;
    }
    return NULL;
}

static void app_stop(wg_app_t *a) {
    if (a->started && a->task) {
        sl_app_host_slot_stop(a->slot);
        if (g_free_n < WG_APPS) g_free_slots[g_free_n++] = a->slot;
        printf("starlight: widget %s %u: stopped\n", a->id, (unsigned)a->inst);
    }
    a->used = 0u;
}

static void app_start(sl_ctx_t *ctx, wg_app_t *a) {
    const wg_entry_t *e = cat_find(a->id);
    a->started = 1u;
    if (!e) return;
    char args[128];
    snprintf(args, sizeof(args), "--widget %s --number %u", e->d.name, (unsigned)a->inst);
    // Its rights: the app's, or the fewer its section says; a list with a
    // name that is not one gives none.
    uint64_t caps = ~0ull;
    if (e->d.caps[0]) {
        peos_cap_mask_t m = 0u;
        caps = peos_cap_parse_list(e->d.caps, &m) == 0 ? (uint64_t)m : 0u;
    }
    if (!a->task) a->slot = g_free_n ? g_free_slots[--g_free_n] : sl_app_host_next_slot_index();
    a->exec_mtime = exec_mtime(e->bundle);
    a->dirty = 1u;
    a->told = 0u;
    app_instance_t *t = sl_launcher_widget_slot(a->slot, e->bundle, args, caps) ? sl_app_host_instance_at(a->slot) : NULL;
    if (!t) {
        if (!a->task) g_free_slots[g_free_n++] = a->slot;
        a->task = NULL;
        printf("starlight: widget %s %u: did not start\n", a->id, (unsigned)a->inst);
        return;
    }
    a->task = t;
    memset(&a->win, 0, sizeof(a->win));
    a->win.ctx = ctx;
    a->win.task = t;
    a->win.anim_opacity = 255u;
    a->win.pressed_btn = SL_WIN_BTN_NONE;
    printf("starlight: widget %s %u: started\n", a->id, (unsigned)a->inst);
}

static int app_state(const wg_app_t *a) {
    if (!a->started) return SL_HOST_WIDGET_STARTING;
    return a->task ? sl_app_host_widget_state(a->task->userdata) : SL_HOST_WIDGET_GONE;
}

// The apps' widgets as the list says: the missing ones there (started by the
// tick), those no longer in it ended.
static void apps_sync(void) {
    for (uint32_t i = 0u; i < WG_APPS; i++) {
        wg_app_t *a = &g_apps[i];
        if (!a->used || a->preview) continue;
        const wg_entry_t *e = cat_find(a->id);
        if (!item_of(a) || !e) app_stop(a);
        else if (a->started && a->task && exec_mtime(e->bundle) != a->exec_mtime) app_stop(a);   // the app was updated
    }
    for (uint32_t i = 0u; i < g_sl_wg_n; i++) {
        const sl_wg_item_t *it = &g_sl_wg[i];
        const wg_entry_t *e = cat_find(it->id);
        if (e && e->bundle[0] && !app_find(it->id, it->inst)) (void)app_add(it->id, it->inst, 0);
    }
}

static void app_place(wg_app_t *a, const sl_wg_rect_t *r) {
    a->win.x = r->x < 0 ? 0u : (uint32_t)r->x;
    a->win.y = r->y < 0 ? 0u : (uint32_t)r->y;
    a->win.width = r->w;
    a->win.height = r->h;
    a->win.widget = (r->w < r->h ? r->w : r->h) <= 120u ? 12u : 16u;   // the margin, the same for every app
}

static void wg_text(const sl_target_t *t, const slsk_font_t *f, int32_t x, int32_t base, const char *s, const uint8_t c[3]) {
    sl_text_draw(t, f, x, base, s, c[0], c[1], c[2]);
}

static const slsk_font_t *wg_font(const sl_ctx_t *ctx, const char *name) {
    const slsk_entry_t *e = ctx->skin_loaded ? sl_skin_find(&ctx->skin, name) : NULL;
    return e ? sl_skin_font(&ctx->skin, e) : NULL;
}

static void color_of(sl_ui_color_token_t tok, uint8_t out[3]) {
    const sl_ui_color_t *c = sl_ui_runtime_color(tok);
    out[0] = c->r;
    out[1] = c->g;
    out[2] = c->b;
}

// The text cut with "..." to fit w.
static void fit_text(const slsk_font_t *f, const char *s, uint32_t w, char *out, size_t cap) {
    snprintf(out, cap, "%s", s);
    size_t n = strlen(out);
    while (n && sl_text_width(f, out) > w) {
        n = strlen(out);
        if (n > 3u && strcmp(out + n - 3u, "...") == 0) n -= 3u;
        if (!n) break;
        do n--; while (n && ((uint8_t)out[n] & 0xC0u) == 0x80u);
        if (n + 4u > cap) n = cap - 4u;
        memcpy(out + n, "...", 4u);
        if (!n) break;
    }
}

void sl_widgets_app_draw(sl_ctx_t *ctx, const sl_wg_item_t *it, uint8_t *px, size_t stride, const sl_wg_rect_t *r,
                         const sl_wg_rect_t *clip) {
    wg_app_t *a = app_find(it->id, it->inst);
    if (!a || !px) return;
    int state = app_state(a);
    a->state = (uint8_t)state;
    if (state == SL_HOST_WIDGET_STARTING) return;   // its card, empty
    int32_t x0 = clip->x > r->x ? clip->x : r->x, y0 = clip->y > r->y ? clip->y : r->y;
    int32_t x1 = clip->x + (int32_t)clip->w, y1 = clip->y + (int32_t)clip->h;
    if (x1 > r->x + (int32_t)r->w) x1 = r->x + (int32_t)r->w;
    if (y1 > r->y + (int32_t)r->h) y1 = r->y + (int32_t)r->h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int32_t)ctx->fb.width) x1 = (int32_t)ctx->fb.width;
    if (y1 > (int32_t)ctx->fb.height) y1 = (int32_t)ctx->fb.height;
    if (x1 <= x0 || y1 <= y0) return;

    // Starlight's drawing goes to ctx->frame: for this widget, to px.
    const sl_ctx_t was = { .frame = ctx->frame, .row_stride = ctx->row_stride, .clip_enabled = ctx->clip_enabled,
                           .clip_x = ctx->clip_x, .clip_y = ctx->clip_y, .clip_w = ctx->clip_w, .clip_h = ctx->clip_h,
                           .clip_limit = ctx->clip_limit, .limit_x = ctx->limit_x, .limit_y = ctx->limit_y,
                           .limit_w = ctx->limit_w, .limit_h = ctx->limit_h };
    ctx->frame = px;
    ctx->row_stride = stride;
    sl_clip_limit(ctx, (uint32_t)x0, (uint32_t)y0, (uint32_t)(x1 - x0), (uint32_t)(y1 - y0));
    if (state == SL_HOST_WIDGET_SHOWN) {
        app_place(a, r);
        a->task->on_render(ctx, &a->win, a->task->userdata);
        uint32_t dx, dy, dw, dh;
        (void)sl_app_host_pixels_rect(&a->win, a->task->userdata, &dx, &dy, &dw, &dh);   // all drawn: nothing left to say
    } else {   // it ended: its card says so
        const slsk_font_t *f = wg_font(ctx, "ui-15-mid"), *s = wg_font(ctx, "ui-14");
        const wg_entry_t *e = cat_find(it->id);
        if (f && s) {
            uint8_t ink[3], muted[3];
            color_of(SL_UI_COLOR_TEXT_PRIMARY, ink);
            color_of(SL_UI_COLOR_TEXT_SECONDARY, muted);
            if (sl_widgets_night(it)) {
                static const uint8_t k_ink[3] = { 0xE8, 0xF4, 0xFF }, k_muted[3] = { 0x9F, 0xB4, 0xD8 };
                memcpy(ink, k_ink, 3u);
                memcpy(muted, k_muted, 3u);
                sl_skin_ink("desk-card-ink", ink);
                sl_skin_ink("desk-card-muted", muted);
            }
            uint32_t m = r->w <= 140u ? 12u : 20u, room = r->w - 2u * m;
            char line[2][128], full[128];
            if (r->w <= 140u) {
                fit_text(f, e ? e->title : "", room, line[0], sizeof(line[0]));
                fit_text(s, sl_tr("wg.retry_short"), room, line[1], sizeof(line[1]));
            } else {
                snprintf(full, sizeof(full), sl_tr("wg.gone"), e ? e->title : "");
                fit_text(f, full, room, line[0], sizeof(line[0]));
                fit_text(s, sl_tr("wg.retry"), room, line[1], sizeof(line[1]));
            }
            sl_target_t t = sl_target_from_ctx(ctx);
            int32_t cy = r->y + (int32_t)r->h / 2;
            wg_text(&t, f, r->x + (int32_t)m, cy - 6, line[0], ink);
            wg_text(&t, s, r->x + (int32_t)m, cy + 18, line[1], muted);
        }
    }
    ctx->clip_limit = 0u;
    ctx->frame = was.frame;
    ctx->row_stride = was.row_stride;
    ctx->clip_enabled = was.clip_enabled;
    ctx->clip_x = was.clip_x;
    ctx->clip_y = was.clip_y;
    ctx->clip_w = was.clip_w;
    ctx->clip_h = was.clip_h;
    ctx->clip_limit = was.clip_limit;
    ctx->limit_x = was.limit_x;
    ctx->limit_y = was.limit_y;
    ctx->limit_w = was.limit_w;
    ctx->limit_h = was.limit_h;
}

int sl_widgets_app_input(sl_ctx_t *ctx, int i, const sl_input_frame_t *in) {
    wg_app_t *a = app_find(g_sl_wg[i].id, g_sl_wg[i].inst);
    if (!a || app_state(a) != SL_HOST_WIDGET_SHOWN) return 0;
    app_place(a, &g_sl_wg[i].at);
    sl_input_frame_t f = *in;   // the mouse only, and not the right button: its menu is Starlight's
    f.mouse_right_pressed = f.mouse_right_released = 0u;
    f.mouse_buttons &= (uint8_t)~0x02u;
    f.clipboard_cmds = 0u;
    f.key_event_count = 0u;
    a->task->on_input(ctx, &f, NULL, a->task->userdata);
    uint32_t x, y, w, h;
    int moved = sl_app_host_input_dirty_rect(&a->win, &f, a->task->userdata, &x, &y, &w, &h);
    int kind = sl_app_host_cursor(&a->win, a->task->userdata, ctx->cursor_x, ctx->cursor_y);
    // Drawn now: it is while drawing that SLUI's controls take the mouse.
    if (moved || f.mouse_left_pressed || f.mouse_left_released || f.mouse_wheel_y) sl_desk_repaint_rect(ctx, &g_sl_wg[i].at);
    return kind != SL_CUR_ARROW;
}

void sl_widgets_app_open(sl_ctx_t *ctx, int i) {
    const wg_entry_t *e = cat_find(g_sl_wg[i].id);
    wg_app_t *a = app_find(g_sl_wg[i].id, g_sl_wg[i].inst);
    if (!e) return;
    if (a && app_state(a) == SL_HOST_WIDGET_GONE) {
        app_stop(a);
        apps_sync();
        return;
    }
    const char *file = a && a->task ? sl_app_host_widget_opens(a->task->userdata) : "";
    printf("starlight: widget %s: opens its app%s%s\n", e->id, file[0] ? " with " : "", file);
    if (file[0]) sl_app_host_open_for(e->bundle, file, a->task->userdata);   // the widget named it: what it may read, no more
    else (void)sl_windows_open_app_bundle_path(ctx, e->bundle);
}

int sl_widgets_mark(const void *userdata) {
    for (uint32_t i = 0u; i < WG_APPS; i++) {
        if (!g_apps[i].used || !g_apps[i].task || g_apps[i].task->userdata != userdata) continue;
        g_apps[i].dirty = 1u;
        return 1;
    }
    return 0;
}

void sl_widgets_catalog(sl_ctx_t *ctx) {
    cat_build(ctx);
    if (!g_loaded) return;   // the desktop is not up yet: sl_widgets_place asks
    apps_sync();
    sl_desk_relayout(ctx);
    printf("starlight: widgets: %u to choose from\n", (unsigned)g_cat_n);
}

// ------------------------------------------------ changing the desktop

enum { H_NONE, H_ITEM, H_MINUS, H_ADD, H_REVERT, H_DONE, H_CLOSE, H_CHIP, H_ROW, H_PLUS, H_PANEL, H_MENU, H_MENU_ROW, H_MENU_SIZE };
#define HIT(t, i) (((uint32_t)(t) << 8) | (uint32_t)(i))
#define HIT_T(h) ((h) >> 8)
#define HIT_I(h) ((h) & 0xFFu)

static struct {
    uint8_t on, panel;
    int sel;                       // the chosen widget (-1 none)
    uint32_t hot, press;           // HIT
    uint32_t chip;                 // all, PeOS's, the apps'
    int32_t scroll;
    // a widget in the hand: lifted off the desktop, drawn at `hand`; `land`
    // is where it would go, ok when that place is free
    int lift;
    uint8_t fresh, ok;
    int32_t gx, gy, px, py;        // where it was taken; where the button went down
    sl_wg_rect_t hand, land, from;
    sl_wg_guides_t guides;
    sl_wg_item_t before[SL_WG_MAX];
    uint32_t before_n;
    uint8_t before_default;
} g_ed = { .sel = -1, .lift = -1 };

#define BAR_H 68u
#define BTN_H 44u
#define PANEL_W 396u
#define ROW_H 92u
#define ROW_GAP 12u
#define MINI_W 112u
#define MINI_H 76u

int sl_widgets_editing(void) { return g_ed.on; }
int sl_widgets_lifted(uint32_t i) { return g_ed.lift >= 0 && (uint32_t)g_ed.lift == i; }

static void dirty_rect(const sl_ctx_t *ctx, const sl_wg_rect_t *r, int32_t m) {
    int32_t x0 = r->x - m, y0 = r->y - m, x1 = r->x + (int32_t)r->w + m, y1 = r->y + (int32_t)r->h + m;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (r->w && x1 > x0 && y1 > y0) sl_dirty_add(ctx, (uint32_t)x0, (uint32_t)y0, (uint32_t)(x1 - x0), (uint32_t)(y1 - y0));
}

static int in_rect(const sl_wg_rect_t *r, int32_t x, int32_t y) {
    return x >= r->x && y >= r->y && x < r->x + (int32_t)r->w && y < r->y + (int32_t)r->h;
}

// The panel, at the right.
static sl_wg_rect_t panel_rect(const sl_ctx_t *ctx) {
    uint32_t y = SL_DESK_BAR_HEIGHT + 16u, h = ctx->fb.height > y + 24u ? ctx->fb.height - y - 24u : 0u;
    return (sl_wg_rect_t){ (int32_t)ctx->fb.width - 28 - (int32_t)PANEL_W, (int32_t)y, PANEL_W, h > 716u ? 716u : h };
}

// The bar at the bottom: Add a widget, As it was, Done.
static sl_wg_rect_t bar_rect(sl_ctx_t *ctx, sl_wg_rect_t btn[3]) {
    const slsk_font_t *f = wg_font(ctx, "ui-15"), *fm = wg_font(ctx, "ui-15-mid"), *fs = wg_font(ctx, "ui-13");
    if (!f || !fm || !fs) return (sl_wg_rect_t){ 0, 0, 0u, 0u };
    uint32_t w[3] = { 44u + 26u + sl_text_width(f, sl_tr("wg.add_bar")), 44u + sl_text_width(f, sl_tr("wg.revert")),
                      44u + 10u + sl_text_width(fm, sl_tr("wg.done")) + sl_text_width(fs, sl_tr("wg.done_key")) };
    int32_t left = (int32_t)sl_launcher_reserved_left(ctx), right = g_ed.panel ? panel_rect(ctx).x : (int32_t)ctx->fb.width;
    uint32_t all = w[0] + w[1] + w[2] + 4u * 12u;
    if ((int32_t)all + 24 > right - left) {   // little room beside the panel: the first button is only its +
        all -= w[0] - BTN_H;
        w[0] = BTN_H;
    }
    int32_t cx = g_ed.panel ? (left + right) / 2 : (int32_t)ctx->fb.width / 2;
    sl_wg_rect_t r = { cx - (int32_t)all / 2, (int32_t)ctx->fb.height - 24 - (int32_t)BAR_H, all, BAR_H };
    int32_t x = r.x + 12;
    for (int i = 0; i < 3; i++) {
        btn[i] = (sl_wg_rect_t){ x, r.y + 12, w[i], BTN_H };
        x += (int32_t)w[i] + 12;
    }
    return r;
}

static sl_wg_rect_t minus_rect(const sl_wg_rect_t *r) { return (sl_wg_rect_t){ r->x - 18, r->y - 18, 32u, 32u }; }

static uint32_t chip_w(sl_ctx_t *ctx, int k) {
    static const char *const k_names[3] = { "wg.all", "wg.own", "wg.apps" };
    const slsk_font_t *f = wg_font(ctx, "ui-14");
    return 32u + (f ? sl_text_width(f, sl_tr(k_names[k])) : 40u);
}

static void panel_parts(sl_ctx_t *ctx, sl_wg_rect_t *p, sl_wg_rect_t *close, sl_wg_rect_t chip[3], sl_wg_rect_t *list) {
    *p = panel_rect(ctx);
    *close = (sl_wg_rect_t){ p->x + (int32_t)p->w - 26 - 36, p->y + 24, 36u, 36u };
    int32_t x = p->x + 24;
    for (int k = 0; k < 3; k++) {
        chip[k] = (sl_wg_rect_t){ x, p->y + 76, chip_w(ctx, k), 36u };
        x += (int32_t)chip[k].w;
    }
    int32_t top = p->y + 128, bottom = p->y + (int32_t)p->h - 72;
    *list = (sl_wg_rect_t){ p->x + 20, top, p->w - 40u, bottom > top ? (uint32_t)(bottom - top) : 0u };
}

static int row_shown(uint32_t c) {
    return c < g_cat_n && (g_ed.chip == 0u || (g_ed.chip == 1u) == (g_cat[c].bundle[0] == '\0'));
}

static uint32_t rows_count(void) {
    uint32_t n = 0u;
    for (uint32_t c = 0u; c < g_cat_n; c++) n += (uint32_t)row_shown(c);
    return n;
}

static int32_t scroll_max(const sl_wg_rect_t *list) {
    uint32_t n = rows_count();
    int32_t all = n ? (int32_t)(n * (ROW_H + ROW_GAP) - ROW_GAP) : 0;
    return all > (int32_t)list->h ? all - (int32_t)list->h : 0;
}

static sl_wg_rect_t row_rect(const sl_wg_rect_t *list, uint32_t c) {
    uint32_t k = 0u;
    for (uint32_t i = 0u; i < c; i++) k += (uint32_t)row_shown(i);
    return (sl_wg_rect_t){ list->x, list->y + (int32_t)(k * (ROW_H + ROW_GAP)) - g_ed.scroll, list->w, ROW_H };
}

static sl_wg_rect_t plus_rect(const sl_wg_rect_t *row) {
    return (sl_wg_rect_t){ row->x + (int32_t)row->w - 12 - 44, row->y + 24, 44u, 44u };
}

// --------------------------------------------------- a widget's menu

enum { M_OPEN = 0, M_EDIT = 1, M_REMOVE = 2, M_APP = 3 };   // M_APP + k: the app's option k
#define MENU_ROWS 12u
static struct {
    uint8_t open;
    int item;
    int hot;                       // a row, or -1
    int hot_size;                  // a size, or -1
    int32_t x, y;
    uint32_t w, h, head;
    uint32_t n;
    uint8_t act[MENU_ROWS], group[MENU_ROWS];
    char text[MENU_ROWS][96];
    uint32_t app_id;               // its CONTEXT_MENU's
    uint32_t nsizes;
    uint8_t size[SL_WG_SIZES];
} g_menu;
#define MENU_PAD 6
#define MENU_ROW 38
#define MENU_SEP 9
#define MENU_HEAD 96u

static sl_wg_rect_t menu_rect(void) { return (sl_wg_rect_t){ g_menu.x, g_menu.y, g_menu.w, g_menu.h }; }

static sl_wg_rect_t menu_row(uint32_t k) {
    int32_t y = g_menu.y + MENU_PAD + (int32_t)g_menu.head;
    for (uint32_t i = 0u; i <= k; i++) y += (i && g_menu.group[i] ? MENU_SEP : 0) + (i ? MENU_ROW : 0);
    return (sl_wg_rect_t){ g_menu.x + MENU_PAD, y, g_menu.w - 2u * MENU_PAD, MENU_ROW };
}

static sl_wg_rect_t menu_size(uint32_t k) {
    uint32_t in = g_menu.w - 2u * 14u - 8u, w = in / (g_menu.nsizes ? g_menu.nsizes : 1u);
    return (sl_wg_rect_t){ g_menu.x + 18 + (int32_t)(k * w), g_menu.y + 40, w, 36u };
}

static void menu_close(sl_ctx_t *ctx) {
    if (!g_menu.open) return;
    sl_wg_rect_t r = menu_rect();
    dirty_rect(ctx, &r, 36);
    if (g_menu.item >= 0 && g_menu.item < (int)g_sl_wg_n) dirty_rect(ctx, &g_sl_wg[g_menu.item].at, 20);
    g_menu.open = 0u;
}

static void menu_add(uint8_t act, uint8_t group, const char *text) {
    if (g_menu.n >= MENU_ROWS) return;
    g_menu.act[g_menu.n] = act;
    g_menu.group[g_menu.n] = group;
    snprintf(g_menu.text[g_menu.n++], sizeof(g_menu.text[0]), "%s", text);
}

int sl_widgets_menu_open(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    int i = sl_desk_widget_at((int32_t)x, (int32_t)y);
    if (i < 0) return 0;
    static const char *const k_opens[SL_DW_COUNT] = { NULL, "calendario", NULL, "monitor", "impostazioni" };
    const slsk_font_t *f = wg_font(ctx, "ui-15"), *fk = wg_font(ctx, "mono-12");
    const wg_entry_t *e = cat_find(g_sl_wg[i].id);
    if (!f || !fk || !e) return 0;
    menu_close(ctx);
    memset(&g_menu, 0, sizeof(g_menu));
    g_menu.item = i;
    g_menu.hot = g_menu.hot_size = -1;
    int kind = sl_widgets_kind(&g_sl_wg[i]);
    const char *app = kind == SL_DW_APP ? e->app : k_opens[kind] ? sl_windows_app_title(k_opens[kind]) : NULL;
    char text[96];
    if (app) {
        snprintf(text, sizeof(text), sl_tr("wg.open"), app);
        menu_add(M_OPEN, 0u, text);
    }
    wg_app_t *a = kind == SL_DW_APP ? app_find(g_sl_wg[i].id, g_sl_wg[i].inst) : NULL;
    char opts[512];
    if (a && app_state(a) == SL_HOST_WIDGET_SHOWN && sl_app_host_widget_menu(a->task->userdata, &g_menu.app_id, opts, sizeof(opts))) {
        uint32_t k = 0u;
        for (char *p = opts; p && k < 8u; k++) {
            char *bar = strchr(p, '|');
            if (bar) *bar = '\0';
            if (p[0]) menu_add((uint8_t)(M_APP + k), 0u, p);
            p = bar ? bar + 1 : NULL;
        }
    }
    menu_add(M_EDIT, 1u, sl_tr("wg.edit"));
    menu_add(M_REMOVE, 0u, sl_tr("wg.remove"));
    for (uint32_t s = 0u; s < SL_WG_SIZES; s++)
        if (e->d.sizes & (1u << s)) g_menu.size[g_menu.nsizes++] = (uint8_t)s;
    if (g_menu.nsizes < 2u) g_menu.nsizes = 0u;
    g_menu.head = g_menu.nsizes ? MENU_HEAD : 0u;
    g_menu.w = g_menu.nsizes ? 300u : 240u;
    uint32_t seps = 0u;
    for (uint32_t k = 0u; k < g_menu.n; k++) {
        uint32_t w = sl_text_width(f, g_menu.text[k]) + 2u * (MENU_PAD + 14u) + (g_menu.act[k] == M_REMOVE || g_menu.act[k] == M_OPEN ? 80u : 0u);
        if (w > g_menu.w) g_menu.w = w;
        if (k && g_menu.group[k]) seps++;
    }
    g_menu.h = g_menu.head + g_menu.n * MENU_ROW + seps * MENU_SEP + 2u * MENU_PAD;
    int32_t mx = (int32_t)ctx->fb.width - 24 - (int32_t)g_menu.w, my = (int32_t)ctx->fb.height - 24 - (int32_t)g_menu.h;
    g_menu.x = (int32_t)x > mx ? mx : (int32_t)x;
    g_menu.y = (int32_t)y > my ? my : (int32_t)y;
    if (g_menu.y < (int32_t)SL_DESK_BAR_HEIGHT + 4) g_menu.y = (int32_t)SL_DESK_BAR_HEIGHT + 4;
    g_menu.open = 1u;
    sl_desk_let_go(ctx);
    sl_wg_rect_t r = menu_rect();
    dirty_rect(ctx, &r, 36);
    dirty_rect(ctx, &g_sl_wg[i].at, 20);
    printf("starlight: widget %s: menu at %d,%d %ux%u, %u rows, %u sizes\n", g_sl_wg[i].id, (int)g_menu.x, (int)g_menu.y,
           (unsigned)g_menu.w, (unsigned)g_menu.h, (unsigned)g_menu.n, (unsigned)g_menu.nsizes);
    return 1;
}

// ------------------------------------------------------------- actions

static void ed_all_dirty(void) { sl_dirty_mark_full(); }

static void previews_stop(void) {
    for (uint32_t i = 0u; i < WG_APPS; i++)
        if (g_apps[i].used && g_apps[i].preview) app_stop(&g_apps[i]);
}

static void item_remove(sl_ctx_t *ctx, uint32_t i) {
    if (i >= g_sl_wg_n) return;
    printf("starlight: widget %s: taken away\n", g_sl_wg[i].id);
    for (uint32_t k = i; k + 1u < g_sl_wg_n; k++) g_sl_wg[k] = g_sl_wg[k + 1u];
    g_sl_wg_n--;
    // Those left stay where they are now, not where they would rather be.
    if (g_ed.sel == (int)i) g_ed.sel = -1;
    else if (g_ed.sel > (int)i) g_ed.sel--;
    apps_sync();
    sl_desk_relayout(ctx);
}

// The user moves things: what each one shows now is where it is kept.
static void items_settle(void) {
    for (uint32_t i = 0u; i < g_sl_wg_n; i++) {
        if (!g_sl_wg[i].at.w) continue;
        g_sl_wg[i].x = g_sl_wg[i].at.x;
        g_sl_wg[i].y = g_sl_wg[i].at.y;
    }
}

static int item_new(const wg_entry_t *e, sl_wg_item_t *it) {
    if (g_sl_wg_n >= SL_WG_MAX) return 0;
    memset(it, 0, sizeof(*it));
    snprintf(it->id, sizeof(it->id), "%s", e->id);
    it->inst = sl_wg_next_inst(g_sl_wg, g_sl_wg_n);
    it->size = e->d.first;
    entry_size(e, it->size, &it->w, &it->h);
    return it->w != 0u;
}

static void item_add(sl_ctx_t *ctx, const wg_entry_t *e) {
    sl_wg_item_t it;
    sl_wg_rect_t room, left;
    sl_desk_widget_room(ctx, &room);
    left = room;   // first where the panel does not cover it
    int32_t px = panel_rect(ctx).x - 30;
    if (px > room.x && px < room.x + (int32_t)room.w) left.w = (uint32_t)(px - room.x);
    if (!item_new(e, &it) || (!sl_wg_first_free(g_sl_wg, g_sl_wg_n, SL_WG_MAX, it.w, it.h, &left, &it.x, &it.y) &&
                              !sl_wg_first_free(g_sl_wg, g_sl_wg_n, SL_WG_MAX, it.w, it.h, &room, &it.x, &it.y))) {
        sl_notify_post(ctx, sl_tr("notify.system"), sl_tr("wg.full"));
        printf("starlight: widget %s: no room\n", e->id);
        return;
    }
    g_sl_wg[g_sl_wg_n++] = it;
    printf("starlight: widget %s: added at %d,%d\n", it.id, (int)it.x, (int)it.y);
    apps_sync();
    sl_desk_relayout(ctx);
}

void sl_widgets_edit(sl_ctx_t *ctx, int add) {
    if (!g_have_apps) cat_build(ctx);
    if (!g_ed.on) {
        g_ed.on = 1u;
        g_ed.sel = g_ed.lift = -1;
        g_ed.scroll = 0;
        items_settle();
        memcpy(g_ed.before, g_sl_wg, sizeof(g_ed.before));
        g_ed.before_n = g_sl_wg_n;
        g_ed.before_default = g_default;
        printf("starlight: widgets: changing the desktop\n");
    }
    g_ed.panel = (uint8_t)(add != 0);
    g_ed.hot = g_ed.press = 0u;
    menu_close(ctx);
    sl_desk_let_go(ctx);
    ed_all_dirty();
}

static void ed_panel(sl_ctx_t *ctx, int on) {
    (void)ctx;
    g_ed.panel = (uint8_t)on;
    g_ed.scroll = 0;
    if (!on) previews_stop();
    ed_all_dirty();
}

static uint8_t *g_off;   // the panel's pictures are drawn here, then made small

static void ed_done(sl_ctx_t *ctx) {
    if (!g_ed.on) return;
    int same = g_sl_wg_n == g_ed.before_n;
    for (uint32_t i = 0u; same && i < g_sl_wg_n; i++) {
        const sl_wg_item_t *a = &g_sl_wg[i], *b = &g_ed.before[i];
        same = a->x == b->x && a->y == b->y && a->size == b->size && a->inst == b->inst && strcmp(a->id, b->id) == 0;
    }
    g_ed.on = g_ed.panel = 0u;
    g_ed.sel = g_ed.lift = -1;
    previews_stop();
    free(g_off);
    g_off = NULL;
    if (!same || !g_ed.before_default) {
        if (!same) list_save();
    }
    (void)ctx;
    printf("starlight: widgets: done, %u on the desktop\n", (unsigned)g_sl_wg_n);
    ed_all_dirty();
}

static void ed_revert(sl_ctx_t *ctx) {
    memcpy(g_sl_wg, g_ed.before, sizeof(g_ed.before));
    g_sl_wg_n = g_ed.before_n;
    g_ed.sel = -1;
    apps_sync();
    sl_desk_relayout(ctx);
    ed_all_dirty();
    printf("starlight: widgets: as it was\n");
}

static void menu_do(sl_ctx_t *ctx, uint8_t act) {
    int i = g_menu.item;
    uint32_t app_id = g_menu.app_id;
    menu_close(ctx);
    if (i < 0 || i >= (int)g_sl_wg_n) return;
    if (act == M_EDIT) {
        sl_widgets_edit(ctx, 0);
        g_ed.sel = i;
    } else if (act == M_REMOVE) {
        items_settle();
        item_remove(ctx, (uint32_t)i);
        list_save();
    } else if (act == M_OPEN) {
        if (sl_widgets_kind(&g_sl_wg[i]) == SL_DW_APP) {
            sl_widgets_app_open(ctx, i);
        } else {
            sl_desk_open(ctx, i);
        }
    } else {
        wg_app_t *a = app_find(g_sl_wg[i].id, g_sl_wg[i].inst);
        if (a && a->task) sl_app_host_widget_menu_pick(a->task->userdata, app_id, (uint32_t)act - M_APP);
        printf("starlight: widget %s: its option %u\n", g_sl_wg[i].id, (unsigned)act - M_APP);
    }
}

// Another size: in its place if it fits there, else the first free one.
static void item_resize(sl_ctx_t *ctx, int i, uint8_t size) {
    if (i < 0 || i >= (int)g_sl_wg_n || g_sl_wg[i].size == size) return;
    items_settle();
    sl_wg_item_t was = g_sl_wg[i];
    sl_wg_rect_t room;
    sl_desk_widget_room(ctx, &room);
    g_sl_wg[i].size = size;
    items_size();
    sl_wg_rect_t r = { was.x, was.y, g_sl_wg[i].w, g_sl_wg[i].h };
    if (!sl_wg_is_free(&r, g_sl_wg, g_sl_wg_n, (uint32_t)i, &room) &&
        !sl_wg_first_free(g_sl_wg, g_sl_wg_n, (uint32_t)i, r.w, r.h, &room, &r.x, &r.y)) {
        g_sl_wg[i] = was;
        sl_notify_post(ctx, sl_tr("notify.system"), sl_tr("wg.full"));
        return;
    }
    g_sl_wg[i].x = r.x;
    g_sl_wg[i].y = r.y;
    list_save();
    printf("starlight: widget %s: %s at %d,%d\n", g_sl_wg[i].id, sl_wg_size_name(size), (int)r.x, (int)r.y);
    sl_desk_relayout(ctx);
}

// ---------------------------------------------------------- the mouse

static uint32_t hit_at(sl_ctx_t *ctx, int32_t x, int32_t y) {
    if (g_menu.open) {
        sl_wg_rect_t r = menu_rect();
        if (!in_rect(&r, x, y)) return H_NONE;
        for (uint32_t k = 0u; k < g_menu.nsizes; k++) {
            r = menu_size(k);
            if (in_rect(&r, x, y)) return HIT(H_MENU_SIZE, k);
        }
        for (uint32_t k = 0u; k < g_menu.n; k++) {
            r = menu_row(k);
            if (in_rect(&r, x, y)) return HIT(H_MENU_ROW, k);
        }
        return HIT(H_MENU, 0);
    }
    if (!g_ed.on) return H_NONE;
    sl_wg_rect_t btn[3], bar = bar_rect(ctx, btn);
    for (uint32_t k = 0u; k < 3u; k++)
        if (in_rect(&btn[k], x, y)) return HIT(H_ADD + k, 0);
    if (in_rect(&bar, x, y)) return HIT(H_PANEL, 0);
    if (g_ed.panel) {
        sl_wg_rect_t p, close, chip[3], list;
        panel_parts(ctx, &p, &close, chip, &list);
        if (in_rect(&p, x, y)) {
            if (in_rect(&close, x, y)) return HIT(H_CLOSE, 0);
            for (uint32_t k = 0u; k < 3u; k++)
                if (in_rect(&chip[k], x, y)) return HIT(H_CHIP, k);
            for (uint32_t c = 0u; in_rect(&list, x, y) && c < g_cat_n && c < 256u; c++) {
                if (!row_shown(c)) continue;
                sl_wg_rect_t r = row_rect(&list, c), plus = plus_rect(&r);
                if (in_rect(&plus, x, y)) return HIT(H_PLUS, c);
                if (in_rect(&r, x, y)) return HIT(H_ROW, c);
            }
            return HIT(H_PANEL, 0);
        }
    }
    for (int i = (int)g_sl_wg_n - 1; i >= 0; i--) {
        if (!g_sl_wg[i].at.w) continue;
        sl_wg_rect_t r;
        uint32_t radius;
        sl_desk_item_shape(&g_sl_wg[i], &r, &radius);
        sl_wg_rect_t m = minus_rect(&r);
        if (in_rect(&m, x, y)) return HIT(H_MINUS, i);
    }
    int i = sl_desk_widget_at(x, y);
    return i < 0 ? H_NONE : HIT(H_ITEM, i);
}

static void hit_dirty(sl_ctx_t *ctx, uint32_t h) {
    sl_wg_rect_t r, btn[3];
    uint32_t t = HIT_T(h), i = HIT_I(h), radius;
    if (t == H_MENU_ROW || t == H_MENU_SIZE) r = menu_rect();
    else if (t == H_ITEM || t == H_MINUS) {
        if (i >= g_sl_wg_n) return;
        sl_desk_item_shape(&g_sl_wg[i], &r, &radius);
    } else if (t >= H_ADD && t <= H_DONE) r = bar_rect(ctx, btn);
    else if (t == H_CLOSE || t == H_CHIP || t == H_ROW || t == H_PLUS) {
        sl_wg_rect_t p, close, chip[3], list;
        panel_parts(ctx, &p, &close, chip, &list);
        r = t == H_CLOSE ? close : t == H_CHIP ? chip[i < 3u ? i : 0u] : row_rect(&list, i);
    } else return;
    dirty_rect(ctx, &r, 24);
}

static void set_hot(sl_ctx_t *ctx, uint32_t h) {
    if (h == g_ed.hot) return;
    hit_dirty(ctx, g_ed.hot);
    g_ed.hot = h;
    hit_dirty(ctx, h);
}

static void set_sel(sl_ctx_t *ctx, int i) {
    if (i == g_ed.sel) return;
    if (g_ed.sel >= 0) hit_dirty(ctx, HIT(H_ITEM, g_ed.sel));
    g_ed.sel = i;
    if (i >= 0) hit_dirty(ctx, HIT(H_ITEM, i));
}

static void drag_dirty(sl_ctx_t *ctx) {
    dirty_rect(ctx, &g_ed.hand, 60);
    dirty_rect(ctx, &g_ed.land, 6);
    if (g_ed.guides.has & 1u) {
        sl_wg_rect_t r = { g_ed.guides.vx - 1, g_ed.guides.vy0, 2u, (uint32_t)(g_ed.guides.vy1 - g_ed.guides.vy0) };
        dirty_rect(ctx, &r, 1);
    }
    if (g_ed.guides.has & 2u) {
        sl_wg_rect_t r = { g_ed.guides.hx0, g_ed.guides.hy - 1, (uint32_t)(g_ed.guides.hx1 - g_ed.guides.hx0), 2u };
        dirty_rect(ctx, &r, 1);
    }
}

void sl_widgets_hand_dirty(sl_ctx_t *ctx) {
    if (g_ed.lift >= 0) dirty_rect(ctx, &g_ed.hand, 0);
}

static void drag_to(sl_ctx_t *ctx, int32_t x, int32_t y) {
    drag_dirty(ctx);
    sl_wg_rect_t room;
    sl_desk_widget_room(ctx, &room);
    int32_t hx = x - g_ed.gx, hy = y - g_ed.gy;
    int32_t mx = (int32_t)ctx->fb.width - (int32_t)g_ed.hand.w, my = (int32_t)ctx->fb.height - (int32_t)g_ed.hand.h;
    int32_t wasx = g_ed.hand.x, wasy = g_ed.hand.y;
    g_ed.hand.x = hx < 0 ? 0 : hx > mx ? mx : hx;
    g_ed.hand.y = hy < 0 ? 0 : hy > my ? my : hy;
    if (sl_widgets_kind(&g_sl_wg[g_ed.lift]) == SL_DW_VOL) sl_desk_water_shake(ctx, g_ed.hand.x - wasx, g_ed.hand.y - wasy);
    g_ed.land = g_ed.hand;
    sl_wg_snap(&g_ed.land, g_sl_wg, g_sl_wg_n, (uint32_t)g_ed.lift, &room, &g_ed.guides);
    g_ed.ok = (uint8_t)sl_wg_is_free(&g_ed.land, g_sl_wg, g_sl_wg_n, (uint32_t)g_ed.lift, &room);
    if (g_ed.fresh && g_ed.panel) {   // still over the panel it came from: let go there, nothing is added
        sl_wg_rect_t p = panel_rect(ctx);
        if (in_rect(&p, x, y)) g_ed.ok = 0u;
    }
    drag_dirty(ctx);
}

static void drag_start(sl_ctx_t *ctx, int i, int fresh, int32_t x, int32_t y) {
    sl_wg_item_t *it = &g_sl_wg[i];
    g_ed.lift = i;
    g_ed.fresh = (uint8_t)fresh;
    g_ed.from = it->at;
    g_ed.hand = (sl_wg_rect_t){ x - g_ed.gx, y - g_ed.gy, it->w, it->h };
    g_ed.land = g_ed.hand;
    g_ed.guides.has = 0u;
    if (!fresh) {
        sl_desk_repaint_rect(ctx, &it->at);   // off the desktop's layer
        set_sel(ctx, i);
    }
    hit_dirty(ctx, HIT(H_ITEM, i));
    drag_to(ctx, x, y);
}

static void drag_end(sl_ctx_t *ctx, int cancel) {
    int i = g_ed.lift;
    if (i < 0) return;
    drag_dirty(ctx);
    sl_wg_item_t *it = &g_sl_wg[i];
    g_ed.lift = -1;
    if (cancel || !g_ed.ok) {
        printf("starlight: widget %s: %s\n", it->id, g_ed.fresh ? "not added" : "back where it was");
        if (g_ed.fresh) {
            g_sl_wg_n--;   // the last one: it never landed
            apps_sync();
        }
    } else {
        it->x = g_ed.land.x;
        it->y = g_ed.land.y;
        printf("starlight: widget %s: %s at %d,%d\n", it->id, g_ed.fresh ? "added" : "moved", (int)it->x, (int)it->y);
    }
    sl_desk_relayout(ctx);
    if (!g_ed.fresh || g_ed.ok) set_sel(ctx, i < (int)g_sl_wg_n ? i : -1);
}

static void ed_click(sl_ctx_t *ctx, uint32_t h) {
    uint32_t t = HIT_T(h), i = HIT_I(h);
    if (t == H_MINUS) item_remove(ctx, i), ed_all_dirty();
    else if (t == H_ADD) ed_panel(ctx, !g_ed.panel);
    else if (t == H_REVERT) ed_revert(ctx);
    else if (t == H_DONE) ed_done(ctx);
    else if (t == H_CLOSE) ed_panel(ctx, 0);
    else if (t == H_CHIP) {
        g_ed.chip = i;
        g_ed.scroll = 0;
        ed_all_dirty();
    } else if (t == H_PLUS && i < g_cat_n) item_add(ctx, &g_cat[i]), ed_all_dirty();
    else if (t == H_MENU_ROW && i < g_menu.n) menu_do(ctx, g_menu.act[i]);
    else if (t == H_MENU_SIZE && i < g_menu.nsizes) {
        int it = g_menu.item;
        uint8_t size = g_menu.size[i];
        menu_close(ctx);
        item_resize(ctx, it, size);
    }
}

static void menu_hot(sl_ctx_t *ctx, uint32_t h) {
    int row = HIT_T(h) == H_MENU_ROW ? (int)HIT_I(h) : -1, size = HIT_T(h) == H_MENU_SIZE ? (int)HIT_I(h) : -1;
    if (row == g_menu.hot && size == g_menu.hot_size) return;
    g_menu.hot = row;
    g_menu.hot_size = size;
    sl_wg_rect_t r = menu_rect();
    dirty_rect(ctx, &r, 2);
}

static int key_is(uint16_t code, uint16_t ext) { return code == ext || code == (uint16_t)(ext & 0xFFu); }

static void sel_move(sl_ctx_t *ctx, int32_t dx, int32_t dy) {
    if (g_ed.sel < 0 || g_ed.sel >= (int)g_sl_wg_n || !g_sl_wg[g_ed.sel].at.w) return;
    sl_wg_rect_t room, r = g_sl_wg[g_ed.sel].at;
    sl_desk_widget_room(ctx, &room);
    // over a neighbour, not into it: the next free step that way
    for (int k = 0; k < 200; k++) {
        r.x += dx;
        r.y += dy;
        if (r.x < room.x || r.y < room.y || r.x > room.x + (int32_t)room.w || r.y > room.y + (int32_t)room.h) return;
        if (!sl_wg_is_free(&r, g_sl_wg, g_sl_wg_n, (uint32_t)g_ed.sel, &room)) continue;
        hit_dirty(ctx, HIT(H_ITEM, g_ed.sel));
        g_sl_wg[g_ed.sel].x = r.x;
        g_sl_wg[g_ed.sel].y = r.y;
        sl_desk_relayout(ctx);
        hit_dirty(ctx, HIT(H_ITEM, g_ed.sel));
        return;
    }
}

static void ed_key(sl_ctx_t *ctx, const peos_input_event_t *ev) {
    if (!ev->pressed) return;
    uint16_t c = ev->code;
    if (g_menu.open) {
        if (c == PEOS_KEY_ESC) menu_close(ctx);
        else if (key_is(c, PEOS_KEY_DOWN)) menu_hot(ctx, HIT(H_MENU_ROW, (uint32_t)(g_menu.hot + 1) % g_menu.n));
        else if (key_is(c, PEOS_KEY_UP))
            menu_hot(ctx, HIT(H_MENU_ROW, g_menu.hot > 0 ? (uint32_t)g_menu.hot - 1u : g_menu.n - 1u));
        else if (c == PEOS_KEY_ENTER && g_menu.hot >= 0) menu_do(ctx, g_menu.act[g_menu.hot]);
        else if (key_is(c, PEOS_KEY_DELETE)) menu_do(ctx, M_REMOVE);
        return;
    }
    if (g_ed.lift >= 0) {
        if (c == PEOS_KEY_ESC) drag_end(ctx, 1), g_ed.press = 0u;
        return;
    }
    if (c == PEOS_KEY_ESC && g_ed.panel) ed_panel(ctx, 0);
    else if (c == PEOS_KEY_ESC || c == PEOS_KEY_ENTER) ed_done(ctx);
    else if (c == PEOS_KEY_TAB && g_sl_wg_n) {
        int i = g_ed.sel;
        for (uint32_t k = 0u; k < g_sl_wg_n; k++) {
            i = (i + 1) % (int)g_sl_wg_n;
            if (g_sl_wg[i].at.w) break;
        }
        set_sel(ctx, i);
    } else if (key_is(c, PEOS_KEY_DELETE) && g_ed.sel >= 0) {
        item_remove(ctx, (uint32_t)g_ed.sel);
        ed_all_dirty();
    } else if (key_is(c, PEOS_KEY_LEFT)) sel_move(ctx, -10, 0);
    else if (key_is(c, PEOS_KEY_RIGHT)) sel_move(ctx, 10, 0);
    else if (key_is(c, PEOS_KEY_UP)) sel_move(ctx, 0, -10);
    else if (key_is(c, PEOS_KEY_DOWN)) sel_move(ctx, 0, 10);
}

int sl_widgets_input(sl_ctx_t *ctx, const sl_input_frame_t *in) {
    if (!g_ed.on && !g_menu.open) return 0;
    int32_t x = (int32_t)ctx->cursor_x, y = (int32_t)ctx->cursor_y;
    for (uint8_t i = 0u; i < in->key_event_count && (g_ed.on || g_menu.open); i++) ed_key(ctx, &in->key_events[i]);
    if (g_menu.open) {
        uint32_t h = hit_at(ctx, x, y);
        if (in->mouse_moved) menu_hot(ctx, h);
        if (in->mouse_left_pressed) {
            if (h == H_NONE) menu_close(ctx);   // elsewhere: closed, and nothing else
            else g_ed.press = h;
        }
        if (g_menu.open && in->mouse_left_released && g_ed.press) {
            uint32_t p = g_ed.press;
            g_ed.press = 0u;
            if (p == h) ed_click(ctx, h);
        }
        if (g_menu.open && in->mouse_right_released) menu_close(ctx);
        return 1;
    }
    if (!g_ed.on) return 1;
    if (g_ed.lift >= 0) {
        if (in->mouse_moved) drag_to(ctx, x, y);
        if (in->mouse_left_released) {
            g_ed.press = 0u;
            drag_end(ctx, 0);
        }
        return 1;
    }
    uint32_t h = hit_at(ctx, x, y);
    if (in->mouse_moved) set_hot(ctx, h);
    if (g_ed.panel && in->mouse_wheel_y && HIT_T(h) >= H_CLOSE && HIT_T(h) <= H_PANEL) {
        sl_wg_rect_t p, close, chip[3], list;
        panel_parts(ctx, &p, &close, chip, &list);
        int32_t s = g_ed.scroll - in->mouse_wheel_y * 48, most = scroll_max(&list);
        s = s < 0 ? 0 : s > most ? most : s;
        if (s != g_ed.scroll) {
            g_ed.scroll = s;
            dirty_rect(ctx, &p, 0);
        }
    }
    if (in->mouse_left_pressed) {
        g_ed.press = h;
        g_ed.px = x;
        g_ed.py = y;
        set_sel(ctx, HIT_T(h) == H_ITEM ? (int)HIT_I(h) : -1);
        hit_dirty(ctx, h);
    }
    // A widget, or a row of the panel, pulled a little: in the hand.
    uint32_t pt = HIT_T(g_ed.press), pi = HIT_I(g_ed.press);
    int32_t dx = x - g_ed.px, dy = y - g_ed.py;
    if ((in->mouse_buttons & 1u) && in->mouse_moved && dx * dx + dy * dy >= 25) {
        if (pt == H_ITEM && pi < g_sl_wg_n) {
            g_ed.gx = g_ed.px - g_sl_wg[pi].at.x;
            g_ed.gy = g_ed.py - g_sl_wg[pi].at.y;
            drag_start(ctx, (int)pi, 0, x, y);
            return 1;
        }
        if (pt == H_ROW && pi < g_cat_n) {
            sl_wg_item_t it;
            if (item_new(&g_cat[pi], &it)) {
                g_sl_wg[g_sl_wg_n++] = it;
                g_ed.gx = (int32_t)it.w / 2;
                g_ed.gy = (int32_t)it.h / 2;
                apps_sync();
                drag_start(ctx, (int)g_sl_wg_n - 1, 1, x, y);
            }
            return 1;
        }
    }
    if (in->mouse_left_released && g_ed.press) {
        uint32_t p = g_ed.press;
        g_ed.press = 0u;
        hit_dirty(ctx, p);
        if (p == h) ed_click(ctx, h);
    }
    return 1;
}

int sl_widgets_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (!g_ed.on && !g_menu.open) return -1;
    if (g_ed.lift >= 0) return g_ed.ok ? SL_CUR_MOVE : SL_CUR_NO;
    uint32_t t = HIT_T(hit_at(ctx, (int32_t)x, (int32_t)y));
    if (t == H_ITEM) return SL_CUR_MOVE;
    return t == H_NONE || t == H_PANEL || t == H_MENU ? SL_CUR_ARROW : SL_CUR_HAND;
}

// ------------------------------------------------------------- drawing

// A rounded outline, whole or dashed, 1 to 3 px wide, its fill at fa.
static float wg_sqrt(float v) {
    float r;
    __asm__("sqrtss %1, %0" : "=x"(r) : "x"(v));
    return r;
}

static void outline(sl_ctx_t *ctx, const sl_wg_rect_t *r, uint32_t rad, float thick, int dash, const uint8_t c[3], uint8_t fa) {
    sl_target_t t = sl_target_from_ctx(ctx);
    int32_t x0 = r->x > t.clip_x0 ? r->x : t.clip_x0, y0 = r->y > t.clip_y0 ? r->y : t.clip_y0;
    int32_t x1 = r->x + (int32_t)r->w < t.clip_x1 ? r->x + (int32_t)r->w : t.clip_x1;
    int32_t y1 = r->y + (int32_t)r->h < t.clip_y1 ? r->y + (int32_t)r->h : t.clip_y1;
    const float R = (float)rad, hw = (float)r->w / 2.0f, hh = (float)r->h / 2.0f;
    const int32_t band = (int32_t)rad + 2;
    for (int32_t y = y0; y < y1; y++) {
        uint8_t *row = t.px + (size_t)y * t.stride;
        int32_t ly = y - r->y, edge_y = ly < band || ly >= (int32_t)r->h - band;
        for (int32_t x = x0; x < x1; x++) {
            int32_t lx = x - r->x;
            if (!fa && !edge_y && lx > 4 && lx < (int32_t)r->w - 5) {   // the inside of a side: nothing to draw
                x = r->x + (int32_t)r->w - 6;
                continue;
            }
            float px = (float)lx + 0.5f - hw, py = (float)ly + 0.5f - hh;
            float ax = px < 0 ? -px : px, ay = py < 0 ? -py : py;
            float qx = ax - (hw - R), qy = ay - (hh - R), d;   // < 0 inside
            if (qx > 0 && qy > 0) d = wg_sqrt(qx * qx + qy * qy) - R;
            else d = (qx > qy ? qx : qy) - R;
            float a = 0.5f - d;
            if (a <= 0.0f) continue;
            if (a > 1.0f) a = 1.0f;
            float in = 0.5f - (d + thick);
            in = in < 0.0f ? 0.0f : in > 1.0f ? 1.0f : in;
            float line = a - in;
            if (dash) {   // along the side: across the corners, the diagonal that runs with the arc
                int32_t s = qx > 0 && qy > 0 ? (int32_t)(ax - ay) * 3 / 4 + 4096 : (qx > qy ? ly : lx) + 4096;
                if ((s / dash) & 1) line = 0.0f;
            }
            float k = line + in * (float)fa / 255.0f;
            uint32_t ia = (uint32_t)(k * 256.0f + 0.5f);
            if (!ia) continue;
            if (ia > 256u) ia = 256u;
            uint8_t *p = row + (size_t)x * t.bpp;
            p[0] = (uint8_t)((p[0] * (256u - ia) + c[2] * ia) >> 8);
            p[1] = (uint8_t)((p[1] * (256u - ia) + c[1] * ia) >> 8);
            p[2] = (uint8_t)((p[2] * (256u - ia) + c[0] * ia) >> 8);
        }
    }
}

static void surface(sl_ctx_t *ctx, uint32_t kind, const sl_wg_rect_t *r, uint32_t rad) {
    if (r->x >= 0 && r->y >= 0 && r->w && r->h)
        sl_ui_ctx_surface(ctx, (sl_ui_surf_kind_t)kind, (uint32_t)r->x, (uint32_t)r->y, r->w, r->h, rad);
}

static int32_t base_in(const slsk_font_t *f, const sl_wg_rect_t *r) {   // the text at the middle of r
    return r->y + (int32_t)r->h / 2 + (f->ascent - f->descent) / 2;
}

static void bar_of(sl_ctx_t *ctx, int32_t x, int32_t y, uint32_t w, uint32_t h, const uint8_t c[3]) {
    if (x >= 0 && y >= 0) sl_fill_rect(ctx, (uint32_t)x, (uint32_t)y, w, h, c[0], c[1], c[2]);
}

static void plus_sign(sl_ctx_t *ctx, int32_t cx, int32_t cy, const uint8_t c[3]) {
    bar_of(ctx, cx - 6, cy - 1, 12u, 2u, c);
    bar_of(ctx, cx - 1, cy - 6, 2u, 12u, c);
}

static uint32_t rest_kind(uint32_t h) { return g_ed.press == h && g_ed.hot == h ? SL_UI_SURF_INSET : g_ed.hot == h ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED; }

static void draw_bar(sl_ctx_t *ctx, const sl_target_t *t) {
    sl_wg_rect_t b[3], r = bar_rect(ctx, b);
    if (!r.w) return;
    const slsk_font_t *f = wg_font(ctx, "ui-15"), *fm = wg_font(ctx, "ui-15-mid"), *fs = wg_font(ctx, "ui-13");
    uint8_t ink[3], on[3];
    color_of(SL_UI_COLOR_TEXT_PRIMARY, ink);
    sl_ui_night_ink(on);
    surface(ctx, SL_UI_SURF_RAISED, &r, BAR_H / 2u);
    surface(ctx, g_ed.panel ? SL_UI_SURF_INSET : rest_kind(HIT(H_ADD, 0)), &b[0], BTN_H / 2u);
    int alone = b[0].w == BTN_H;
    plus_sign(ctx, b[0].x + (alone ? (int32_t)BTN_H / 2 : 22 + 8), b[0].y + (int32_t)BTN_H / 2, ink);
    if (!alone) wg_text(t, f, b[0].x + 22 + 26, base_in(f, &b[0]), sl_tr("wg.add_bar"), ink);
    surface(ctx, rest_kind(HIT(H_REVERT, 0)), &b[1], BTN_H / 2u);
    wg_text(t, f, b[1].x + 22, base_in(f, &b[1]), sl_tr("wg.revert"), ink);
    surface(ctx, g_ed.hot == HIT(H_DONE, 0) ? SL_UI_SURF_NIGHT_GLOW : SL_UI_SURF_NIGHT, &b[2], BTN_H / 2u);
    int32_t base = base_in(fm, &b[2]);
    wg_text(t, fm, b[2].x + 22, base, sl_tr("wg.done"), on);
    sl_text_draw(t, fs, b[2].x + 22 + (int32_t)sl_text_width(fm, sl_tr("wg.done")) + 10, base, sl_tr("wg.done_key"), on[0], on[1], on[2]);
}

// The picture of a widget in the panel: the widget itself, made small.
static void mini_make(sl_ctx_t *ctx, wg_entry_t *e) {
    uint32_t bpp = ctx->bytespp;
    size_t stride = (size_t)ctx->fb.width * bpp;
    if (!e->mini) e->mini = (uint8_t *)malloc(MINI_W * MINI_H * 4u);
    if (!g_off) g_off = (uint8_t *)malloc(stride * ctx->fb.height);
    if (!e->mini || !g_off) return;
    sl_wg_item_t it;
    memset(&it, 0, sizeof(it));
    snprintf(it.id, sizeof(it.id), "%s", e->id);
    it.size = e->d.first;
    entry_size(e, it.size, &it.w, &it.h);
    // with some ground around it, as much as keeps the picture's shape
    uint32_t m = 14u, sw = it.w + 2u * m, sh = it.h + 2u * (m + it.h / 14u);
    if (sw * MINI_H > sh * MINI_W) sh = sw * MINI_H / MINI_W;
    else sw = sh * MINI_W / MINI_H;
    if (sw > ctx->fb.width || sh > ctx->fb.height || !it.w) return;
    it.at = (sl_wg_rect_t){ (int32_t)(sw - it.w) / 2, (int32_t)(sh - it.h) / 2, it.w, it.h };
    const sl_ui_color_t *bg = sl_ui_runtime_color(SL_UI_COLOR_BG_CANVAS);
    for (uint32_t y = 0u; y < sh; y++) {
        uint8_t *p = g_off + (size_t)y * stride;
        for (uint32_t x = 0u; x < sw; x++, p += bpp) p[0] = bg->b, p[1] = bg->g, p[2] = bg->r;
    }
    sl_wg_rect_t clip = { 0, 0, sw, sh };
    sl_desk_item_draw(ctx, &it, g_off, stride, &it.at, &clip,
                      bg->r * 54u + bg->g * 183u + bg->b * 19u < 128u * 256u);
    for (uint32_t y = 0u; y < MINI_H; y++) {
        uint32_t y0 = y * sh / MINI_H, y1 = (y + 1u) * sh / MINI_H;
        if (y1 == y0) y1 = y0 + 1u;
        for (uint32_t x = 0u; x < MINI_W; x++) {
            uint32_t x0 = x * sw / MINI_W, x1 = (x + 1u) * sw / MINI_W, sum[3] = { 0u, 0u, 0u };
            if (x1 == x0) x1 = x0 + 1u;
            for (uint32_t j = y0; j < y1; j++) {
                const uint8_t *p = g_off + (size_t)j * stride + (size_t)x0 * bpp;
                for (uint32_t i = x0; i < x1; i++, p += bpp) sum[0] += p[0], sum[1] += p[1], sum[2] += p[2];
            }
            uint32_t n = (x1 - x0) * (y1 - y0);
            uint8_t *d = e->mini + ((size_t)y * MINI_W + x) * 4u;
            for (int k = 0; k < 3; k++) d[k] = (uint8_t)(sum[k] / n);
        }
    }
    e->mini_stale = 0u;
}

static void draw_mini(const sl_target_t *t, const wg_entry_t *e, int32_t x, int32_t y) {
    if (!e->mini) return;
    for (int32_t j = 5; j < (int32_t)MINI_H - 5; j++) {
        int32_t yy = y + j;
        if (yy < t->clip_y0 || yy >= t->clip_y1) continue;
        int32_t cut = j < 12 ? 12 - j : j >= (int32_t)MINI_H - 12 ? j - ((int32_t)MINI_H - 13) : 0;   // its corners
        for (int32_t i = 5 + cut; i < (int32_t)MINI_W - 5 - cut; i++) {
            int32_t xx = x + i;
            if (xx < t->clip_x0 || xx >= t->clip_x1) continue;
            memcpy(t->px + (size_t)yy * t->stride + (size_t)xx * t->bpp, e->mini + ((size_t)j * MINI_W + (size_t)i) * 4u, 3u);
        }
    }
}

static void draw_panel(sl_ctx_t *ctx, uint32_t cx, uint32_t cy, uint32_t cw, uint32_t ch) {
    sl_wg_rect_t p, close, chip[3], list;
    panel_parts(ctx, &p, &close, chip, &list);
    const slsk_font_t *ft = wg_font(ctx, "ui-24-mid"), *fm = wg_font(ctx, "ui-16-mid"), *f = wg_font(ctx, "ui-14");
    if (!ft || !fm || !f) return;
    sl_target_t t = sl_target_from_ctx(ctx);
    uint8_t ink[3], muted[3], on[3];
    color_of(SL_UI_COLOR_TEXT_PRIMARY, ink);
    color_of(SL_UI_COLOR_TEXT_SECONDARY, muted);
    sl_ui_night_ink(on);
    surface(ctx, SL_UI_SURF_RAISED, &p, 40u);
    sl_wg_rect_t head = { p.x + 26, close.y, 200u, close.h };
    wg_text(&t, ft, head.x, base_in(ft, &head), sl_tr("wg.title"), ink);
    surface(ctx, rest_kind(HIT(H_CLOSE, 0)), &close, 18u);
    const slsk_entry_t *x = sl_skin_find(&ctx->skin, "win-close");
    if (x) sl_blit_mask(&t, sl_skin_data(&ctx->skin, x), x->width, x->height, x->width, close.x + (36 - (int32_t)x->width) / 2,
                        close.y + (36 - (int32_t)x->height) / 2, ink[0], ink[1], ink[2], 255u);
    static const char *const k_names[3] = { "wg.all", "wg.own", "wg.apps" };
    sl_wg_rect_t seg = { chip[0].x - 4, chip[0].y - 4, chip[0].w + chip[1].w + chip[2].w + 8u, 44u };
    surface(ctx, SL_UI_SURF_INSET, &seg, 22u);
    for (uint32_t k = 0u; k < 3u; k++) {
        int is = g_ed.chip == k;
        if (is) surface(ctx, SL_UI_SURF_NIGHT_FLAT, &chip[k], 18u);
        else if (g_ed.hot == HIT(H_CHIP, k)) surface(ctx, SL_UI_SURF_RAISED, &chip[k], 18u);
        wg_text(&t, f, chip[k].x + 16, base_in(f, &chip[k]), sl_tr(k_names[k]), is ? on : ink);
    }
    char line[96];
    int32_t fy = p.y + (int32_t)p.h - 40;
    wg_text(&t, f, p.x + 26, fy, sl_tr("wg.hint1"), muted);
    wg_text(&t, f, p.x + 26, fy + 20, sl_tr("wg.hint2"), muted);

    // The rows, inside the list (their shadows too).
    int32_t x0 = p.x > (int32_t)cx ? p.x : (int32_t)cx, y0 = list.y - 6 > (int32_t)cy ? list.y - 6 : (int32_t)cy;
    int32_t x1 = p.x + (int32_t)p.w < (int32_t)(cx + cw) ? p.x + (int32_t)p.w : (int32_t)(cx + cw);
    int32_t y1 = list.y + (int32_t)list.h + 6 < (int32_t)(cy + ch) ? list.y + (int32_t)list.h + 6 : (int32_t)(cy + ch);
    if (x1 <= x0 || y1 <= y0) return;
    sl_clip_set(ctx, (uint32_t)x0, (uint32_t)y0, (uint32_t)(x1 - x0), (uint32_t)(y1 - y0));
    t = sl_target_from_ctx(ctx);
    for (uint32_t c = 0u; c < g_cat_n; c++) {
        if (!row_shown(c)) continue;
        sl_wg_rect_t r = row_rect(&list, c);
        if (r.y + (int32_t)r.h < y0 - 12 || r.y > y1 + 12 || r.y < 0) continue;
        const wg_entry_t *e = &g_cat[c];
        if (g_ed.hot == HIT(H_ROW, c) || g_ed.hot == HIT(H_PLUS, c)) surface(ctx, SL_UI_SURF_RAISED, &r, 24u);
        sl_wg_rect_t m = { r.x + 12, r.y + 8, MINI_W, MINI_H }, plus = plus_rect(&r);
        surface(ctx, SL_UI_SURF_INSET, &m, 16u);
        draw_mini(&t, e, m.x, m.y);
        uint32_t room = (uint32_t)(plus.x - 12 - (m.x + (int32_t)MINI_W + 16));
        fit_text(fm, e->title, room, line, sizeof(line));
        wg_text(&t, fm, m.x + (int32_t)MINI_W + 16, r.y + 43, line, ink);
        fit_text(f, e->app, room, line, sizeof(line));
        wg_text(&t, f, m.x + (int32_t)MINI_W + 16, r.y + 63, line, muted);
        surface(ctx, rest_kind(HIT(H_PLUS, c)), &plus, 22u);
        plus_sign(ctx, plus.x + 22, plus.y + 22, ink);
    }
    sl_clip_set(ctx, cx, cy, cw, ch);
    int32_t most = scroll_max(&list);
    if (most > 0) {   // a thin bar when there are more
        uint32_t th = list.h * list.h / (list.h + (uint32_t)most);
        if (th < 32u) th = 32u;
        int32_t ty = list.y + (int32_t)((int64_t)(list.h - th) * g_ed.scroll / most);
        sl_fill_rect_a(ctx, (uint32_t)(p.x + (int32_t)p.w - 12), (uint32_t)ty, 4u, th, muted[0], muted[1], muted[2], 140u);
    }
}

static void draw_menu(sl_ctx_t *ctx, const sl_target_t *t) {
    const slsk_font_t *f = wg_font(ctx, "ui-15"), *fk = wg_font(ctx, "mono-12"), *f13 = wg_font(ctx, "ui-13"),
                      *f14 = wg_font(ctx, "ui-14");
    if (!f || !fk || !f13 || !f14) return;
    uint8_t ink[3], muted[3], on[3], line[3];
    static const uint8_t k_red_day[3] = { 0xB3, 0x30, 0x3F }, k_red_night[3] = { 0xFF, 0x8A, 0x96 };
    color_of(SL_UI_COLOR_TEXT_PRIMARY, ink);
    color_of(SL_UI_COLOR_TEXT_SECONDARY, muted);
    color_of(SL_UI_COLOR_BORDER, line);
    if (sl_ui_runtime_night())   // on the navy the border does not show: towards the grey text
        for (int k = 0; k < 3; k++) line[k] = (uint8_t)(line[k] + ((int)muted[k] - line[k]) * 34 / 256);
    sl_ui_night_ink(on);
    sl_wg_rect_t r = menu_rect();
    surface(ctx, SL_UI_SURF_RAISED_HI, &r, 18u);
    if (g_menu.nsizes) {
        static const char *const k_names[SL_WG_SIZES] = { "wg.small", "wg.medium", "wg.large" };
        wg_text(t, f13, r.x + 20, r.y + 26, sl_tr("wg.size"), muted);
        sl_wg_rect_t first = menu_size(0u), seg = { r.x + 14, r.y + 36, r.w - 28u, 44u };
        (void)first;
        surface(ctx, SL_UI_SURF_INSET, &seg, 22u);
        for (uint32_t k = 0u; k < g_menu.nsizes; k++) {
            sl_wg_rect_t s = menu_size(k);
            int is = g_menu.item < (int)g_sl_wg_n && g_sl_wg[g_menu.item].size == g_menu.size[k];
            if (is) surface(ctx, SL_UI_SURF_NIGHT_FLAT, &s, 18u);
            else if (g_menu.hot_size == (int)k) surface(ctx, SL_UI_SURF_RAISED, &s, 18u);
            const char *name = sl_tr(k_names[g_menu.size[k]]);
            wg_text(t, f14, s.x + ((int32_t)s.w - (int32_t)sl_text_width(f14, name)) / 2, base_in(f14, &s), name, is ? on : ink);
        }
        bar_of(ctx, r.x + 16, r.y + 92, r.w - 32u, 1u, line);
    }
    for (uint32_t k = 0u; k < g_menu.n; k++) {
        sl_wg_rect_t row = menu_row(k);
        if (k && g_menu.group[k]) bar_of(ctx, r.x + 16, row.y - 5, r.w - 32u, 1u, line);
        if (g_menu.hot == (int)k) surface(ctx, SL_UI_SURF_INSET, &row, 12u);
        int rem = g_menu.act[k] == M_REMOVE;
        wg_text(t, f, row.x + 14, base_in(f, &row), g_menu.text[k], rem ? (sl_ui_runtime_night() ? k_red_night : k_red_day) : ink);
        if (rem || g_menu.act[k] == M_OPEN) {
            const char *key = sl_tr(g_menu.act[k] == M_OPEN ? "wg.open_key" : "wg.remove_key");
            wg_text(t, fk, row.x + (int32_t)row.w - 14 - (int32_t)sl_text_width(fk, key), base_in(fk, &row), key, muted);
        }
    }
}

static void draw_rect(uint32_t cx, uint32_t cy, uint32_t cw, uint32_t ch, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    sl_clip_set(ctx, cx, cy, cw, ch);
    sl_target_t t = sl_target_from_ctx(ctx);
    uint8_t neon[3], muted[3];
    static const uint8_t k_red[3] = { 0xE0, 0x52, 0x60 };
    color_of(SL_UI_COLOR_NEON, neon);
    color_of(SL_UI_COLOR_TEXT_SECONDARY, muted);
    if (g_ed.on) {
        for (uint32_t i = 0u; i < g_sl_wg_n; i++) {
            if (!g_sl_wg[i].at.w || (int)i == g_ed.lift) continue;
            sl_wg_rect_t r;
            uint32_t rad;
            sl_desk_item_shape(&g_sl_wg[i], &r, &rad);
            sl_wg_rect_t o = { r.x - 8, r.y - 8, r.w + 16u, r.h + 16u }, m = minus_rect(&r);
            int sel = g_ed.sel == (int)i, hot = g_ed.hot == HIT(H_ITEM, i) || g_ed.hot == HIT(H_MINUS, i);
            outline(ctx, &o, rad + 8u, sel ? 2.0f : 1.5f, sel ? 0 : 4, sel || hot ? neon : muted, 0u);
            surface(ctx, SL_UI_SURF_DARK, &m, 16u);
            if (g_ed.hot == HIT(H_MINUS, i)) outline(ctx, &m, 16u, 2.0f, 0, neon, 0u);
            bar_of(ctx, m.x + 11, m.y + 15, 10u, 2u, neon);
        }
        if (g_ed.lift >= 0) {
            uint32_t rad;
            sl_wg_rect_t s;
            sl_desk_item_shape(&g_sl_wg[g_ed.lift], &s, &rad);
            outline(ctx, &g_ed.land, rad, 2.0f, 6, g_ed.ok ? neon : k_red, 36u);
            if (g_ed.ok && (g_ed.guides.has & 1u) && g_ed.guides.vx > 0)
                bar_of(ctx, g_ed.guides.vx - 1, g_ed.guides.vy0, 2u, (uint32_t)(g_ed.guides.vy1 - g_ed.guides.vy0), neon);
            if (g_ed.ok && (g_ed.guides.has & 2u) && g_ed.guides.hy > 0)
                bar_of(ctx, g_ed.guides.hx0, g_ed.guides.hy - 1, (uint32_t)(g_ed.guides.hx1 - g_ed.guides.hx0), 2u, neon);
        }
        draw_bar(ctx, &t);
        if (g_ed.panel) draw_panel(ctx, cx, cy, cw, ch);
        if (g_ed.lift >= 0) {   // over everything: in the hand
            sl_wg_rect_t clip = { (int32_t)cx, (int32_t)cy, cw, ch };
            sl_desk_item_draw(ctx, &g_sl_wg[g_ed.lift], ctx->frame, ctx->row_stride, &g_ed.hand, &clip, -1);
        }
    }
    if (g_menu.open) {
        if (g_menu.item < (int)g_sl_wg_n) {
            sl_wg_rect_t r;
            uint32_t rad;
            sl_desk_item_shape(&g_sl_wg[g_menu.item], &r, &rad);
            sl_wg_rect_t o = { r.x - 6, r.y - 6, r.w + 12u, r.h + 12u };
            outline(ctx, &o, rad + 6u, 2.0f, 0, neon, 0u);
        }
        draw_menu(ctx, &t);
    }
    sl_clip_clear(ctx);
}

void sl_widgets_render(sl_ctx_t *ctx) {
    if (!ctx || (!g_ed.on && !g_menu.open)) return;
    sl_dirty_for_each_intersection(0u, 0u, ctx->fb.width, ctx->fb.height, draw_rect, ctx);
}

int sl_widgets_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l) {
    if (g_menu.open) {
        for (uint32_t k = 0u; k < g_menu.nsizes; k++) {
            sl_wg_rect_t r = menu_size(k);
            sl_focus_add(l, r.x, r.y, r.w, r.h, 18u, 1u, SL_FOCUS_ID(SL_FOCUS_SRC_WIDGET, HIT(H_MENU_SIZE, k)));
        }
        for (uint32_t k = 0u; k < g_menu.n; k++) {
            sl_wg_rect_t r = menu_row(k);
            sl_focus_add(l, r.x, r.y, r.w, r.h, 12u, 1u, SL_FOCUS_ID(SL_FOCUS_SRC_WIDGET, HIT(H_MENU_ROW, k)));
        }
        return 1;
    }
    if (!g_ed.on) return 0;
    sl_wg_rect_t b[3];
    (void)bar_rect(ctx, b);
    for (uint32_t k = 0u; k < 3u; k++)
        sl_focus_add(l, b[k].x, b[k].y, b[k].w, b[k].h, BTN_H / 2u, 3u, SL_FOCUS_ID(SL_FOCUS_SRC_WIDGET, HIT(H_ADD + k, 0)));
    if (g_ed.panel) {
        sl_wg_rect_t p, close, chip[3], list;
        panel_parts(ctx, &p, &close, chip, &list);
        sl_focus_add(l, close.x, close.y, close.w, close.h, 18u, 3u, SL_FOCUS_ID(SL_FOCUS_SRC_WIDGET, HIT(H_CLOSE, 0)));
        for (uint32_t k = 0u; k < 3u; k++)
            sl_focus_add(l, chip[k].x, chip[k].y, chip[k].w, chip[k].h, 18u, 1u, SL_FOCUS_ID(SL_FOCUS_SRC_WIDGET, HIT(H_CHIP, k)));
        for (uint32_t c = 0u; c < g_cat_n && c < 256u; c++) {
            if (!row_shown(c)) continue;
            sl_wg_rect_t r = row_rect(&list, c), plus = plus_rect(&r);
            if (r.y < list.y || r.y + (int32_t)r.h > list.y + (int32_t)list.h) continue;
            sl_focus_add(l, plus.x, plus.y, plus.w, plus.h, 22u, 3u, SL_FOCUS_ID(SL_FOCUS_SRC_WIDGET, HIT(H_PLUS, c)));
        }
        return 1;
    }
    for (uint32_t i = 0u; i < g_sl_wg_n; i++) {
        if (!g_sl_wg[i].at.w) continue;
        sl_wg_rect_t m = minus_rect(&g_sl_wg[i].at);
        sl_focus_add(l, m.x, m.y, m.w, m.h, 16u, 3u, SL_FOCUS_ID(SL_FOCUS_SRC_WIDGET, HIT(H_MINUS, i)));
    }
    return 1;
}

// -------------------------------------------------------------- the tick

// The panel's rows in sight: an app's widget runs while it is in it, so that
// its picture is the widget; the others' processes end.
static void previews_tick(sl_ctx_t *ctx) {
    if (!g_ed.panel) return;
    sl_wg_rect_t p, close, chip[3], list;
    panel_parts(ctx, &p, &close, chip, &list);
    for (uint32_t c = 0u; c < g_cat_n; c++) {
        wg_entry_t *e = &g_cat[c];
        sl_wg_rect_t r = row_rect(&list, c);
        int seen = row_shown(c) && r.y + (int32_t)r.h > list.y && r.y < list.y + (int32_t)list.h;
        wg_app_t *a = e->bundle[0] ? app_find(e->id, 0u) : NULL;
        if (!seen) {
            if (a) app_stop(a);
            continue;
        }
        if (e->bundle[0] && !a && !e->mini) a = app_add(e->id, 0u, 1);
        int fresh = !e->mini || e->mini_stale;
        if (a && a->started && a->dirty && app_state(a) == SL_HOST_WIDGET_SHOWN && sl_frame_time_ns() - a->drawn_ns >= WG_FRAME_NS) {
            // twice: the first draw tells it its size, and it lays itself out again
            fresh = 1;
        }
        if (!fresh || (a && app_state(a) == SL_HOST_WIDGET_STARTING && e->mini)) continue;
        if (a) {
            a->dirty = 0u;
            a->drawn_ns = sl_frame_time_ns();
        }
        mini_make(ctx, e);
        dirty_rect(ctx, &r, 0);
    }
}

void sl_widgets_tick(sl_ctx_t *ctx) {
    if (!ctx || !ctx->desk_frame || !g_have_apps || sl_intro_active()) return;
    if (g_ed.on && (sl_hub_shown(ctx) || sl_windows_fullscreen(ctx))) ed_done(ctx);
    static uint32_t skin;
    if (sl_skin_stale(&skin))
        for (uint32_t c = 0u; c < g_cat_n; c++) g_cat[c].mini_stale = 1u;
    previews_tick(ctx);
    uint8_t started = 0u;
    uint64_t now = sl_frame_time_ns();
    int away = sl_hub_shown(ctx) || sl_windows_fullscreen(ctx) != NULL;
    for (uint32_t i = 0u; i < WG_APPS; i++) {
        wg_app_t *a = &g_apps[i];
        if (!a->used) continue;
        if (!a->started) {   // one a frame: starting a process takes a moment
            if (started) continue;
            started = 1u;
            app_start(ctx, a);
            continue;
        }
        sl_wg_item_t *it = item_of(a);
        if (!it) continue;
        int state = app_state(a);
        if (state != a->state) a->dirty = 1u;
        int hidden = !it->at.w || away || (!g_ed.on && sl_windows_cover(it->at.x, it->at.y, it->at.w, it->at.h));
        if (state == SL_HOST_WIDGET_SHOWN && a->told != (hidden ? 2u : 1u)) {
            if (a->told || hidden) sl_app_host_widget_hidden(a->task->userdata, hidden);
            a->told = hidden ? 2u : 1u;
            printf("starlight: widget %s %u: %s\n", a->id, (unsigned)a->inst, hidden ? "covered" : "in sight");
        }
        if (!a->dirty || (hidden && state == SL_HOST_WIDGET_SHOWN) || now - a->drawn_ns < WG_FRAME_NS) continue;
        a->dirty = 0u;
        a->drawn_ns = now;
        if (sl_widgets_lifted((uint32_t)(it - g_sl_wg))) dirty_rect(ctx, &g_ed.hand, 0);
        else sl_desk_repaint_rect(ctx, &it->at);
        a->state = (uint8_t)state;
    }
}

void sl_widgets_wake(void) {
    uint64_t now = sl_frame_time_ns();
    for (uint32_t i = 0u; i < WG_APPS; i++) {
        const wg_app_t *a = &g_apps[i];
        if (!a->used) continue;
        if (!a->started) sl_wake_at(now + 1000000ull);
        else if (a->dirty && a->told != 2u && app_state(a) != SL_HOST_WIDGET_STARTING)
            sl_wake_at(now - a->drawn_ns < WG_FRAME_NS ? a->drawn_ns + WG_FRAME_NS : now + 1000000ull);
    }
}
