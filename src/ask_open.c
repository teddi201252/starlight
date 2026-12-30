// The question before an app from outside the catalog opens: see ask_open.h.
// Its measures are the board's (design/apri-app/source/apri-app.dc.html),
// which are those of the "Shut down?" dialog (sysmenu.c) with a card in it.

#include "ask_open.h"

#include "bundle_path.h"
#include "gamepad.h"
#include "guide.h"
#include "i18n.h"
#include "modal_keys.h"
#include "peos/capability_parse.h"
#include "render/blit.h"
#include "render/pixels.h"
#include "render/surface.h"
#include "sysmenu.h"
#include "text_cut.h"
#include "ui_sdk.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define AO_W 560u
#define AO_RADIUS 32u
#define AO_PAD 30u
#define AO_TITLE_Y 26u        // the title's line and its height
#define AO_TITLE_H 32u
#define AO_FROM_Y 66u         // "from FOLDER"
#define AO_NOTE_Y 92u
#define AO_LINE_H 24u
#define AO_LIST_Y 130u        // the card with what it may do
#define AO_LIST_PAD_X 20u
#define AO_LIST_PAD_Y 12u
#define AO_LIST_RADIUS 22u
#define AO_ROW_H 26u
#define AO_ROWS_SHOWN 10u     // at most; the rest with the wheel or the arrows
#define AO_DOT_W 16u          // the dot of a row and the space after it
#define AO_UNDER_LIST 24u
#define AO_BTN_H 44u
#define AO_BTN_BOTTOM 28u
#define AO_BTN_GAP 14u
#define AO_CANCEL_W 110u
#define AO_OPEN_W 120u
#define AO_ROWS_MAX 96u

// The app asking chooses the moment: a click or an Enter already on its way
// must not land on "Open" (nobody reads the question in less).
#define AO_ARM_NS 600000000ull

enum { ROW_HEAD, ROW_ITEM, ROW_MORE, ROW_PATH, ROW_PLACE };
typedef struct {
    uint8_t kind;         // ROW_MORE: the row above goes on
    char text[128];
    char right[48];       // of a folder: what it may do there
} ao_row_t;

static struct {
    uint8_t shown;
    uint8_t waiting;          // asked with a mouse button down: shown when it is let go
    int8_t lit;               // the button lit: 0 Cancel, 1 Open, -1 none
    uint64_t since_ns;
    sl_ask_open_t what;
    void (*answer)(sl_ctx_t *ctx, int yes);
    ao_row_t rows[AO_ROWS_MAX];
    uint32_t nrows, first;
    char title[160], from[200];
    const slsk_font_t *title_f, *text_f, *small_f, *mono_f;
    sl_modal_keys_t keys;
} g_ao;

// What may do the most harm first: with a long list these are seen without
// scrolling. A capability not here (a new one) comes before them all.
static const char *const k_order[] = {
    "manage", "disks.admin", "install", "fileop", "input", "screen.capture", "camera", "microphone", "audio.capture",
    "process", "debug", "network.admin", "network", "net.listen", "mount", "power", "bluetooth.devices", "bluetooth",
    "nic", "service", "time", "display", "jit", "gpu", "gamepad", "audio", "shm",
};
#define AO_ORDER_N (sizeof(k_order) / sizeof(k_order[0]))

// ------------------------------------------------------------------- texts

static int ao_fonts(sl_ctx_t *ctx) {
    static uint32_t seen;   // the skin of the lookups (sl_skin_stale)
    if (sl_skin_stale(&seen)) g_ao.title_f = NULL;
    if (g_ao.title_f) return 1;
    if (!ctx->skin_loaded) return 0;
    const char *names[4] = { "ui-22-mid", "ui-15", "ui-14", "mono-14" };
    const slsk_font_t *f[4];
    for (int i = 0; i < 4; i++) {
        const slsk_entry_t *e = sl_skin_find(&ctx->skin, names[i]);
        if (!e) return 0;
        f[i] = sl_skin_font(&ctx->skin, e);
    }
    g_ao.text_f = f[1];
    g_ao.small_f = f[2];
    g_ao.mono_f = f[3];
    g_ao.title_f = f[0];
    return 1;
}

static ao_row_t *ao_row(uint8_t kind) {
    if (g_ao.nrows >= AO_ROWS_MAX) return NULL;
    ao_row_t *r = &g_ao.rows[g_ao.nrows++];
    memset(r, 0, sizeof(*r));
    r->kind = kind;
    return r;
}

// A sentence with its dot, on as many rows as it takes.
static void ao_item(const char *text) {
    const uint32_t w = AO_W - 2u * (AO_PAD + AO_LIST_PAD_X) - AO_DOT_W;
    uint8_t kind = ROW_ITEM;
    while (*text) {
        ao_row_t *r = ao_row(kind);
        if (!r) return;
        size_t fit = 0u;
        for (size_t i = 0u;; i++) {   // the most words that fit
            if (text[i] && text[i] != ' ') continue;
            if (i >= sizeof(r->text) || (fit && sl_text_width_n(g_ao.text_f, text, i) > w)) break;
            fit = i;
            if (!text[i]) break;
        }
        if (fit == 0u) fit = strlen(text) < sizeof(r->text) ? strlen(text) : sizeof(r->text) - 1u;
        memcpy(r->text, text, fit);
        r->text[fit] = '\0';
        sl_text_cut_end(g_ao.text_f, r->text, sizeof(r->text), w);
        text += fit;
        while (*text == ' ') text++;
        kind = ROW_MORE;
    }
}

static void ao_cap_row(const char *name) {
    char key[48];
    snprintf(key, sizeof(key), "apps.cap.%s", name);
    ao_item(sl_tr(key));
}

// What it can really do with a folder: one to write, with no right to write,
// is only read. By default (no folder in its app.ini) none of these.
static uint32_t ao_rights(uint32_t i) {
    const sl_ask_open_t *a = &g_ao.what;
    uint32_t can = ((a->caps & PEOS_CAP_FS_READ) ? PEOS_PATH_READ : 0u) | ((a->caps & PEOS_CAP_FS_WRITE) ? PEOS_PATH_WRITE : 0u);
    return a->own_folder ? 0u : a->paths[i].rights & can;
}

static uint32_t ao_paths(void) {
    return g_ao.what.path_count < PEOS_PATH_MAX_GRANTS ? g_ao.what.path_count : PEOS_PATH_MAX_GRANTS;
}

static int ao_whole_disk(uint32_t i) { return strcmp(g_ao.what.paths[i].prefix, "/") == 0; }

static void ao_caps(void) {
    // The files are said by the folders, below; the whole disk is not one of
    // them but the first thing to know.
    uint64_t caps = g_ao.what.caps & ~(uint64_t)(PEOS_CAP_FS_READ | PEOS_CAP_FS_WRITE);
    uint32_t head = g_ao.nrows, disk = 0u;
    ao_row_t *h = ao_row(ROW_HEAD);
    if (h) snprintf(h->text, sizeof(h->text), "%s", sl_tr("apps.info.can"));
    for (uint32_t i = 0u; i < ao_paths(); i++)
        if (ao_whole_disk(i)) disk |= ao_rights(i);
    if (disk) ao_item(sl_tr(disk == PEOS_PATH_RIGHTS_ALL ? "ask_app.disk_read_write"
                            : disk == PEOS_PATH_WRITE ? "ask_app.disk_write" : "ask_app.disk_read"));
    const size_t n = sizeof(peos_cap_names) / sizeof(peos_cap_names[0]);
    for (size_t i = 0u; i < n; i++) {
        if (!(caps & peos_cap_names[i].mask)) continue;
        size_t k = 0u;
        while (k < AO_ORDER_N && strcmp(k_order[k], peos_cap_names[i].name) != 0) k++;
        if (k == AO_ORDER_N) ao_cap_row(peos_cap_names[i].name);
    }
    for (size_t k = 0u; k < AO_ORDER_N; k++)
        for (size_t i = 0u; i < n; i++)
            if ((caps & peos_cap_names[i].mask) && strcmp(k_order[k], peos_cap_names[i].name) == 0) ao_cap_row(k_order[k]);
    if (g_ao.nrows == head + 1u) g_ao.nrows = head;   // nothing: no heading
}

static void ao_place(const char *path, const char *place, uint32_t rights) {
    ao_row_t *r = ao_row(place ? ROW_PLACE : ROW_PATH);
    if (!r) return;
    snprintf(r->right, sizeof(r->right), "%s", sl_tr(rights == PEOS_PATH_RIGHTS_ALL ? "ask_app.read_write"
                                                     : rights == PEOS_PATH_WRITE ? "ask_app.write" : "ask_app.read"));
    if (place) snprintf(r->text, sizeof(r->text), "%s", place);
    else sl_plain_text(path, r->text, sizeof(r->text));
    const uint32_t w = AO_W - 2u * (AO_PAD + AO_LIST_PAD_X) - AO_DOT_W - 16u - sl_text_width(g_ao.small_f, r->right);
    if (place) sl_text_cut_end(g_ao.text_f, r->text, sizeof(r->text), w);
    else sl_text_cut_middle(g_ao.mono_f, r->text, sizeof(r->text), w);
}

static void ao_folders(void) {
    const sl_ask_open_t *a = &g_ao.what;
    int own = a->own_folder && (a->caps & PEOS_CAP_FS_READ);
    uint32_t left = 0u, total = ao_paths(), rights[PEOS_PATH_MAX_GRANTS];
    for (uint32_t i = 0u; i < total; i++) {
        rights[i] = ao_whole_disk(i) ? 0u : ao_rights(i);
        if (rights[i]) left++;
    }
    if (!left && !own) return;
    ao_row_t *h = ao_row(ROW_HEAD);
    if (h) snprintf(h->text, sizeof(h->text), "%s", sl_tr("ask_app.folders"));
    if (own) ao_place(NULL, sl_tr("ask_app.own_folder"), PEOS_PATH_READ);
    // Those it may write first, and the widest (the shortest path) first.
    while (left--) {
        uint32_t best = total;
        for (uint32_t i = 0u; i < total; i++) {
            if (!rights[i]) continue;
            if (best == total) {
                best = i;
                continue;
            }
            uint32_t wi = rights[i] & PEOS_PATH_WRITE, wb = rights[best] & PEOS_PATH_WRITE;
            if (wi != wb ? wi > wb : strlen(a->paths[i].prefix) < strlen(a->paths[best].prefix)) best = i;
        }
        ao_place(a->paths[best].prefix, NULL, rights[best]);
        rights[best] = 0u;
    }
}

static void ao_build(void) {
    char name[sizeof(g_ao.what.title)];
    sl_plain_text(g_ao.what.title, name, sizeof(name));
    if (!name[0]) snprintf(name, sizeof(name), "?");
    const char *fmt = sl_tr("ask_app.title");
    size_t cut = strlen(name);
    for (;;) {   // the name is cut, not the question's end
        snprintf(g_ao.title, sizeof(g_ao.title), fmt, name);
        if (cut == 0u || sl_text_width(g_ao.title_f, g_ao.title) <= AO_W - 2u * AO_PAD) break;
        cut = sl_text_back(name, cut);
        if (cut + 4u > sizeof(name)) continue;
        memcpy(name + cut, "\xE2\x80\xA6", 4u);
    }
    sl_plain_text(g_ao.what.folder, g_ao.from, sizeof(g_ao.from));
    sl_text_cut_middle(g_ao.mono_f, g_ao.from, sizeof(g_ao.from),
                  AO_W - 2u * AO_PAD - sl_text_width(g_ao.text_f, sl_tr("ask_app.from")) - 8u);
    g_ao.nrows = g_ao.first = 0u;
    ao_caps();
    if (!g_ao.nrows && (g_ao.what.own_folder || !g_ao.what.path_count)) ao_item(sl_tr("apps.info.can_nothing"));
    ao_folders();
    if (!g_ao.nrows) ao_item(sl_tr("apps.info.can_nothing"));
}

// ------------------------------------------------------------------ places

static uint32_t ao_shown(const sl_ctx_t *ctx) {
    uint32_t fixed = AO_LIST_Y + 2u * AO_LIST_PAD_Y + AO_UNDER_LIST + AO_BTN_H + AO_BTN_BOTTOM + 48u;
    uint32_t room = ctx->fb.height > fixed ? (ctx->fb.height - fixed) / AO_ROW_H : 0u;
    if (room > AO_ROWS_SHOWN) room = AO_ROWS_SHOWN;
    if (room < 2u) room = 2u;
    return g_ao.nrows < room ? g_ao.nrows : room;
}

static uint32_t ao_last(const sl_ctx_t *ctx) { return g_ao.nrows - ao_shown(ctx); }   // the scroll's end

static uint32_t ao_list_h(const sl_ctx_t *ctx) { return 2u * AO_LIST_PAD_Y + ao_shown(ctx) * AO_ROW_H; }

static void ao_rect(const sl_ctx_t *ctx, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    *w = AO_W;
    *h = AO_LIST_Y + ao_list_h(ctx) + AO_UNDER_LIST + AO_BTN_H + AO_BTN_BOTTOM;
    *x = ctx->fb.width > *w ? (ctx->fb.width - *w) / 2u : 0u;
    *y = ctx->fb.height > *h ? (ctx->fb.height - *h) / 2u : 0u;
}

static void ao_button(const sl_ctx_t *ctx, int which, uint32_t *bx, uint32_t *by, uint32_t *bw) {
    uint32_t x, y, w, h;
    ao_rect(ctx, &x, &y, &w, &h);
    *by = y + h - AO_BTN_BOTTOM - AO_BTN_H;
    *bw = which ? AO_OPEN_W : AO_CANCEL_W;
    *bx = x + w - AO_PAD - AO_OPEN_W - (which ? 0u : AO_BTN_GAP + AO_CANCEL_W);
}

static int ao_button_at(const sl_ctx_t *ctx, uint32_t px, uint32_t py) {
    for (int b = 0; b < 2; b++) {
        uint32_t bx, by, bw;
        ao_button(ctx, b, &bx, &by, &bw);
        if (px >= bx && py >= by && px < bx + bw && py < by + AO_BTN_H) return b;
    }
    return -1;
}

static void ao_dirty(sl_ctx_t *ctx) {
    uint32_t x, y, w, h;
    ao_rect(ctx, &x, &y, &w, &h);
    sl_dirty_add(ctx, x, y, w, h);
}

// ------------------------------------------------------------------- keys

static int ao_is(uint16_t code, uint16_t ext) {
    return code == ext || code == (uint16_t)(ext & 0xFFu);   // with or without the E0 prefix
}

// ------------------------------------------------------- shown, and answered

static void ao_show(sl_ctx_t *ctx) {
    if (!ao_fonts(ctx)) {   // nothing to ask with: it does not open
        void (*answer)(sl_ctx_t *, int) = g_ao.answer;
        g_ao.waiting = 0u;
        printf("starlight: ask: no skin to ask with\n");
        answer(ctx, 0);
        return;
    }
    ao_build();
    g_ao.waiting = 0u;
    g_ao.shown = 1u;
    g_ao.lit = 0;   // Cancel: Enter opens nothing by itself
    g_ao.since_ns = peos_time_ns();
    sl_modal_keys_begin(&g_ao.keys);
    sl_gamepad_set_panel(1);   // the controllers are the desktop's, also over a game
    char name[sizeof(g_ao.what.title)];
    sl_plain_text(g_ao.what.title, name, sizeof(name));
    printf("starlight: ask: open \"%s\" from %s (%u rows)?\n", name, g_ao.from, (unsigned)g_ao.nrows);
    sl_dirty_add(ctx, 0u, 0u, ctx->fb.width, ctx->fb.height);
}

static void ao_answer(sl_ctx_t *ctx, int yes) {
    if (yes && peos_time_ns() - g_ao.since_ns < AO_ARM_NS) return;
    g_ao.shown = 0u;
    if (!sl_guide_open()) sl_gamepad_set_panel(0);
    sl_dirty_add(ctx, 0u, 0u, ctx->fb.width, ctx->fb.height);
    printf("starlight: ask: %s %s\n", yes ? "opened" : "not opened", g_ao.from);
    g_ao.answer(ctx, yes);
}

int sl_ask_open(sl_ctx_t *ctx, const sl_ask_open_t *what, void (*answer)(sl_ctx_t *ctx, int yes)) {
    if (!ctx || !what || !answer || sl_ask_open_busy()) return 0;
    g_ao.what = *what;
    g_ao.answer = answer;
    // A button down belongs to what it was pressed on (a window dragged):
    // the question waits for its release.
    g_ao.waiting = 1u;
    if (!sl_input_buttons()) ao_show(ctx);
    return 1;
}

int sl_ask_open_busy(void) {
    return g_ao.shown || g_ao.waiting;
}

static void ao_scroll(sl_ctx_t *ctx, int32_t by) {
    int32_t last = (int32_t)ao_last(ctx), v = (int32_t)g_ao.first + by;
    v = v < 0 ? 0 : v > last ? last : v;
    if ((uint32_t)v == g_ao.first) return;
    g_ao.first = (uint32_t)v;
    ao_dirty(ctx);
}

static void ao_key(sl_ctx_t *ctx, const peos_input_event_t *ev, int repeat) {
    uint16_t c = ev->code;
    if (!ev->pressed) return;
    int32_t page = (int32_t)ao_shown(ctx) - 1;
    if (ao_is(c, PEOS_KEY_DOWN)) ao_scroll(ctx, 1);
    else if (ao_is(c, PEOS_KEY_UP)) ao_scroll(ctx, -1);
    else if (c == 0xE051u) ao_scroll(ctx, page);
    else if (c == 0xE049u) ao_scroll(ctx, -page);
    else if (repeat) return;
    else if (c == PEOS_KEY_ESC) ao_answer(ctx, 0);
    else if (c == PEOS_KEY_ENTER) ao_answer(ctx, g_ao.lit == 1);
    else if (ao_is(c, PEOS_KEY_LEFT) || ao_is(c, PEOS_KEY_RIGHT) || c == PEOS_KEY_TAB) {
        g_ao.lit = g_ao.lit == 0 ? 1 : 0;
        ao_dirty(ctx);
    }
}

int sl_ask_open_input(sl_ctx_t *ctx, sl_input_frame_t *in) {
    if (g_ao.waiting && !in->mouse_buttons && !in->mouse_left_released && !in->mouse_right_released) ao_show(ctx);
    int mine = g_ao.shown;
    sl_modal_keys_sort(ctx, &g_ao.keys, in, mine, &g_ao.shown, ao_key);
    if (!mine) return 0;
    if (g_ao.shown && in->mouse_moved) {
        int b = ao_button_at(ctx, ctx->cursor_x, ctx->cursor_y);
        if (b != g_ao.lit) {
            g_ao.lit = (int8_t)b;
            ao_dirty(ctx);
        }
    }
    if (g_ao.shown && in->mouse_wheel_y) ao_scroll(ctx, -in->mouse_wheel_y);
    if (g_ao.shown && in->mouse_left_pressed) {
        int b = ao_button_at(ctx, ctx->cursor_x, ctx->cursor_y);
        if (b >= 0) ao_answer(ctx, b);
    }
    return 1;
}

int sl_ask_open_cursor(const sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (!ctx || !g_ao.shown) return -1;
    return ao_button_at(ctx, x, y) >= 0 ? SL_CUR_HAND : SL_CUR_ARROW;
}

// ----------------------------------------------------------------- drawing

// A text on the middle of a line: y its top, h its height.
static int32_t ao_text(sl_target_t *t, const slsk_font_t *f, int32_t x, int32_t y, uint32_t h, const char *s,
                       sl_ui_color_token_t tok) {
    const sl_ui_color_t *c = sl_ui_runtime_color(tok);
    return sl_text_draw(t, f, x, y + ((int32_t)h + f->ascent - f->descent + 1) / 2, s, c->r, c->g, c->b);
}

static void ao_draw_button(sl_ctx_t *ctx, sl_target_t *t, int which, const char *label) {
    uint32_t bx, by, bw;
    ao_button(ctx, which, &bx, &by, &bw);
    int hot = g_ao.lit == which;
    sl_ui_ctx_surface(ctx, which ? (hot ? SL_UI_SURF_NIGHT_GLOW : SL_UI_SURF_NIGHT)
                                 : (hot ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED),
                      bx, by, bw, AO_BTN_H, AO_BTN_H / 2u);
    const slsk_font_t *f = g_ao.text_f;
    int32_t tx = (int32_t)bx + ((int32_t)bw - (int32_t)sl_text_width(f, label)) / 2;
    if (!which) {
        ao_text(t, f, tx, (int32_t)by, AO_BTN_H, label, SL_UI_COLOR_TEXT_PRIMARY);
        return;
    }
    uint8_t ink[3];   // on the accent: the skin's text for it
    sl_ui_night_ink(ink);
    sl_text_draw(t, f, tx, (int32_t)by + ((int32_t)AO_BTN_H + f->ascent - f->descent + 1) / 2, label, ink[0], ink[1], ink[2]);
}

static void ao_draw(sl_ctx_t *ctx, sl_target_t *t) {
    uint32_t x, y, w, h;
    ao_rect(ctx, &x, &y, &w, &h);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, x, y, w, h, AO_RADIUS);
    int32_t tx = (int32_t)(x + AO_PAD), ty = (int32_t)y;
    ao_text(t, g_ao.title_f, tx, ty + (int32_t)AO_TITLE_Y, AO_TITLE_H, g_ao.title, SL_UI_COLOR_TEXT_PRIMARY);
    int32_t end = ao_text(t, g_ao.text_f, tx, ty + (int32_t)AO_FROM_Y, AO_LINE_H, sl_tr("ask_app.from"), SL_UI_COLOR_TEXT_SECONDARY);
    ao_text(t, g_ao.mono_f, end + 8, ty + (int32_t)AO_FROM_Y, AO_LINE_H, g_ao.from, SL_UI_COLOR_TEXT_PRIMARY);
    ao_text(t, g_ao.text_f, tx, ty + (int32_t)AO_NOTE_Y, AO_LINE_H, sl_tr("ask_app.note"), SL_UI_COLOR_TEXT_SECONDARY);

    sl_ui_ctx_surface(ctx, SL_UI_SURF_INSET, x + AO_PAD, y + AO_LIST_Y, w - 2u * AO_PAD, ao_list_h(ctx), AO_LIST_RADIUS);
    int32_t lx = tx + (int32_t)AO_LIST_PAD_X, rx = (int32_t)(x + w - AO_PAD - AO_LIST_PAD_X);
    int32_t ry = ty + (int32_t)(AO_LIST_Y + AO_LIST_PAD_Y);
    uint32_t shown = ao_shown(ctx);
    for (uint32_t i = 0u; i < shown; i++, ry += (int32_t)AO_ROW_H) {
        if (i + 1u == shown && g_ao.first < ao_last(ctx)) {   // more under it: the last row says so
            char more[96];
            snprintf(more, sizeof(more), sl_tr("ask_app.more"), (unsigned)(g_ao.nrows - g_ao.first - i));
            ao_text(t, g_ao.small_f, lx, ry, AO_ROW_H, more, SL_UI_COLOR_TEXT_SECONDARY);
            break;
        }
        const ao_row_t *r = &g_ao.rows[g_ao.first + i];
        if (r->kind == ROW_HEAD) {
            ao_text(t, g_ao.small_f, lx, ry, AO_ROW_H, r->text, SL_UI_COLOR_TEXT_SECONDARY);
            continue;
        }
        if (r->kind != ROW_MORE) ao_text(t, g_ao.text_f, lx, ry, AO_ROW_H, "\xC2\xB7", SL_UI_COLOR_TEXT_SECONDARY);
        ao_text(t, r->kind == ROW_PATH ? g_ao.mono_f : g_ao.text_f, lx + (int32_t)AO_DOT_W, ry, AO_ROW_H, r->text,
                SL_UI_COLOR_TEXT_PRIMARY);
        if (r->right[0])
            ao_text(t, g_ao.small_f, rx - (int32_t)sl_text_width(g_ao.small_f, r->right), ry, AO_ROW_H, r->right,
                    SL_UI_COLOR_TEXT_SECONDARY);
    }
    ao_draw_button(ctx, t, 0, sl_tr("common.cancel"));
    ao_draw_button(ctx, t, 1, sl_tr("ask_app.open"));
}

static void ao_draw_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    sl_clip_set(ctx, x, y, w, h);
    sl_target_t t = sl_target_from_ctx(ctx);
    uint8_t veil[3];
    sl_ui_veil_rgb(veil);
    sl_fill_rect_a(ctx, x, y, w, h, veil[0], veil[1], veil[2], (uint8_t)sl_sysmenu_veil());
    ao_draw(ctx, &t);
    sl_clip_clear(ctx);
}

void sl_ask_open_render(sl_ctx_t *ctx) {
    if (!ctx || !g_ao.shown || !ao_fonts(ctx)) return;
    sl_dirty_for_each_intersection(0u, 0u, ctx->fb.width, ctx->fb.height, ao_draw_rect, ctx);
}

int sl_ask_open_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l) {
    if (!ctx || !l || !g_ao.shown) return 0;
    for (int b = 0; b < 2; b++) {
        uint32_t bx, by, bw;
        ao_button(ctx, b, &bx, &by, &bw);
        sl_focus_add(l, (int32_t)bx, (int32_t)by, bw, AO_BTN_H, AO_BTN_H / 2u, 4u, SL_FOCUS_ID(SL_FOCUS_SRC_DIALOG, (uint32_t)b));
    }
    return 1;
}
