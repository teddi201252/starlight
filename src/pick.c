// The window that gives an app a folder of the user's: see pick.h.

#include "pick.h"

#include "app_host.h"
#include "bundle_path.h"
#include "capture.h"
#include "gamepad.h"
#include "given.h"
#include "guide.h"
#include "i18n.h"
#include "modal_keys.h"
#include "notify.h"
#include "peos/disks.h"
#include "peos/path_rules.h"
#include "render/blit.h"
#include "render/pixels.h"
#include "render/surface.h"
#include "sysmenu.h"
#include "text_cut.h"
#include "ui_sdk.h"

#include <stdio.h>
#include <string.h>

#define PK_BUNDLE "/system/apps/scegli.app"
// The board's measures (Cartella.dc.html).
#define PK_W 900u
#define PK_H 580u
#define PK_RADIUS 28u
#define PK_PAD_X 28u
#define PK_PAD_TOP 24u
#define PK_PAD_BOTTOM 28u
#define PK_HEAD_H 40u
#define PK_GAP 16u
#define PK_BTN_W 132u
#define PK_BTN_H 44u
#define PK_BTN_GAP 12u
#define PK_LINE_H 20u
#define PK_MARGIN 20u                 // around the middle: its controls' shadows
#define PK_ARM_NS 600000000ull        // as ask_open.c: a click on its way must not give a folder
#define PK_START_NS 10000000000ull    // the middle must be there by then

enum { ST_OK = PEOS_GIVE_OK, ST_FILE = 100, ST_NONE };   // peos_give_t; no file chosen; nothing said yet

static struct {
    uint8_t shown, waiting;           // waiting: for the mouse button to be let go
    void *app;                        // who asks, and its process
    int64_t pid;
    char bundle[SL_BUNDLE_PATH_MAX], name[64];
    uint8_t files, keep;              // keep: an app of the catalog, remembered
    uint32_t rights;
    char exts[96], start[PEOS_PATH_MAX];
    int state;                        // ST_OK, or why it cannot be given
    char path[PEOS_PATH_MAX];         // what is chosen, no links in it: the sentence's
    int8_t lit;                       // the button lit: 0 Cancel, 1 give, -1 none
    uint64_t since_ns, ready_ns;
    sl_modal_keys_t keys;
    sl_window_t win;                  // the middle: no frame, as a widget's
    app_instance_t *task;
    size_t slot;
    uint8_t have_slot, told;          // told: it has the request
    const slsk_font_t *title_f, *text_f, *btn_f, *mono_f;
} g_pk = { .lit = -1 };

int sl_pick_busy(void) { return g_pk.shown || g_pk.waiting; }
int sl_pick_hosts(const void *userdata) { return g_pk.shown && g_pk.task && g_pk.task->userdata == userdata; }

static int pk_fonts(sl_ctx_t *ctx) {
    static uint32_t seen;
    if (sl_skin_stale(&seen)) g_pk.title_f = NULL;
    if (g_pk.title_f) return 1;
    if (!ctx->skin_loaded) return 0;
    const char *names[4] = { "ui-22-mid", "ui-14", "ui-15", "mono-13" };
    const slsk_font_t *f[4];
    for (int i = 0; i < 4; i++) {
        const slsk_entry_t *e = sl_skin_find(&ctx->skin, names[i]);
        if (!e) return 0;
        f[i] = sl_skin_font(&ctx->skin, e);
    }
    g_pk.text_f = f[1];
    g_pk.btn_f = f[2];
    g_pk.mono_f = f[3];
    g_pk.title_f = f[0];
    return 1;
}

// ------------------------------------------------------------------ places

static sl_win_rect_t pk_card(const sl_ctx_t *ctx) {
    uint32_t w = ctx->fb.width > PK_W + 32u ? PK_W : ctx->fb.width - 32u;
    uint32_t h = ctx->fb.height > PK_H + 32u ? PK_H : ctx->fb.height - 32u;
    return (sl_win_rect_t){ (int32_t)((ctx->fb.width - w) / 2u), (int32_t)((ctx->fb.height - h) / 2u), w, h };
}

// The hosted program's body in the card; the window around it is PK_MARGIN larger.
static void pk_place(sl_ctx_t *ctx) {
    sl_win_rect_t c = pk_card(ctx);
    uint32_t top = PK_PAD_TOP + PK_HEAD_H + PK_GAP, under = PK_GAP + PK_BTN_H + PK_PAD_BOTTOM;
    g_pk.win.ctx = ctx;
    g_pk.win.x = (uint32_t)c.x + PK_PAD_X - PK_MARGIN;
    g_pk.win.y = (uint32_t)c.y + top - PK_MARGIN;
    g_pk.win.width = c.w - 2u * PK_PAD_X + 2u * PK_MARGIN;
    g_pk.win.height = c.h - top - under + 2u * PK_MARGIN;
    g_pk.win.widget = PK_MARGIN;
    g_pk.win.anim_opacity = 255u;
    g_pk.win.pressed_btn = SL_WIN_BTN_NONE;
}

static void pk_button(const sl_ctx_t *ctx, int which, uint32_t *x, uint32_t *y) {
    sl_win_rect_t c = pk_card(ctx);
    *y = (uint32_t)c.y + c.h - PK_PAD_BOTTOM - PK_BTN_H;
    *x = (uint32_t)c.x + c.w - PK_PAD_X - PK_BTN_W - (which ? 0u : PK_BTN_GAP + PK_BTN_W);
}

static int pk_button_at(const sl_ctx_t *ctx, uint32_t px, uint32_t py) {
    for (int b = 0; b < 2; b++) {
        uint32_t x, y;
        pk_button(ctx, b, &x, &y);
        if (px >= x && py >= y && px < x + PK_BTN_W && py < y + PK_BTN_H) return b;
    }
    return -1;
}

static void pk_dirty(const sl_ctx_t *ctx) {
    sl_win_rect_t c = pk_card(ctx);
    sl_dirty_add(ctx, (uint32_t)c.x, (uint32_t)c.y, c.w, c.h);
}

// ------------------------------------------------------- opened, and answered

static void pk_close(sl_ctx_t *ctx) {
    if (g_pk.task) {
        sl_app_host_slot_stop(g_pk.slot);
        g_pk.task = NULL;
    }
    if (g_pk.shown && !sl_guide_open()) sl_gamepad_set_panel(0);
    g_pk.shown = g_pk.waiting = 0u;
    sl_dirty_add(ctx, 0u, 0u, ctx->fb.width, ctx->fb.height);
}

// The same process that asked is still there.
static int pk_app_there(void) { return g_pk.pid > 0 && sl_app_host_pid(g_pk.app) == g_pk.pid; }

static void pk_no(sl_ctx_t *ctx, const char *why) {
    printf("starlight: pick: nothing given to \"%s\": %s\n", g_pk.name, why);
    if (pk_app_there()) sl_app_host_granted(g_pk.app, 0u, "");
    pk_close(ctx);
}

// The path as the kernel will see it, and whether it can be given.
static int pk_check(const char *path, char *real, size_t cap) {
    peos_stat_t st;
    if (!path[0]) return ST_FILE;
    peos_give_t g = peos_path_give(path);   // first as it is written: "/system" is that, wherever it leads
    if (g != PEOS_GIVE_OK && g != PEOS_GIVE_LONG) return (int)g;
    memset(&st, 0, sizeof(st));
    if (!peos_real_path(path, real, cap) || peos_stat_ex(real, strlen(real), &st, PEOS_STAT_NOFOLLOW) < 0) return PEOS_GIVE_BAD;
    if (st.kind != (g_pk.files ? PEOS_STAT_FILE : PEOS_STAT_DIR)) return g_pk.files ? ST_FILE : PEOS_GIVE_BAD;
    return (int)peos_path_give(real);
}

void sl_pick_at(sl_ctx_t *ctx, const char *path) {
    if (!g_pk.shown) return;
    char real[PEOS_PATH_MAX];
    real[0] = '\0';
    g_pk.state = pk_check(path, real, sizeof(real));
    snprintf(g_pk.path, sizeof(g_pk.path), "%s", real[0] ? real : path);
    if (g_pk.state != ST_OK && g_pk.lit == 1) g_pk.lit = -1;
    pk_dirty(ctx);
}

static void pk_give(sl_ctx_t *ctx) {
    if (g_pk.state != ST_OK || !g_pk.ready_ns || peos_time_ns() - g_pk.ready_ns < PK_ARM_NS) return;
    if (!pk_app_there()) {
        pk_no(ctx, "it is gone");
        return;
    }
    // Looked at again now: what the sentence says is what is given.
    char real[PEOS_PATH_MAX], said[PEOS_PATH_MAX];
    snprintf(said, sizeof(said), "%s", g_pk.path);
    if (pk_check(said, real, sizeof(real)) != ST_OK || strcmp(real, said) != 0) {
        sl_pick_at(ctx, said);
        return;
    }
    peos_path_grant_t g;
    memset(&g, 0, sizeof(g));
    g.rights = g_pk.rights;
    snprintf(g.prefix, sizeof(g.prefix), "%s", said);
    int r = sl_app_host_grant(g_pk.app, &g);
    if (!r) {
        char msg[160];
        snprintf(msg, sizeof(msg), sl_tr("pick.full"), g_pk.name);
        if (!sl_app_host_room(g_pk.app)) sl_notify_post(ctx, sl_tr("notify.system"), msg);
        pk_no(ctx, sl_app_host_room(g_pk.app) ? "the kernel said no" : "no room for one more folder");
        return;
    }
    // What was its own by its app.ini is not a gift to remember.
    int kept = r == 1 && g_pk.keep ? sl_given_add(g_pk.bundle, &g) : 0;
    printf("starlight: pick: %s given to \"%s\" (%s%s)\n", g.prefix, g_pk.name, g.rights & PEOS_PATH_WRITE ? "rw" : "r",
           r == 2 ? ", it had it" : kept ? ", remembered" : ", until it closes");
    sl_app_host_granted(g_pk.app, g.rights, g.prefix);
    pk_close(ctx);
}

static void pk_press(sl_ctx_t *ctx, int which) {
    if (which == 1) pk_give(ctx);
    else if (which == 0) pk_no(ctx, "cancelled");
}

static void pk_show(sl_ctx_t *ctx) {
    g_pk.waiting = 0u;
    g_pk.shown = 1u;
    g_pk.lit = -1;
    g_pk.state = ST_NONE;
    g_pk.path[0] = '\0';
    g_pk.told = 0u;
    g_pk.ready_ns = 0u;
    g_pk.since_ns = peos_time_ns();
    sl_modal_keys_begin(&g_pk.keys);
    sl_gamepad_set_panel(1);
    if (!g_pk.have_slot) {
        g_pk.slot = sl_app_host_next_slot_index();
        g_pk.have_slot = 1u;
    }
    memset(&g_pk.win, 0, sizeof(g_pk.win));
    g_pk.task = pk_fonts(ctx) && sl_launcher_widget_slot(g_pk.slot, PK_BUNDLE, "--host", ~0ull)
                    ? sl_app_host_instance_at(g_pk.slot) : NULL;
    if (!g_pk.task) {
        pk_no(ctx, "its window does not start");
        return;
    }
    g_pk.win.task = g_pk.task;
    pk_place(ctx);
    printf("starlight: pick: \"%s\" asks for a %s (%s)\n", g_pk.name, g_pk.files ? "file" : "folder",
           g_pk.rights & PEOS_PATH_WRITE ? "rw" : "r");
    sl_dirty_add(ctx, 0u, 0u, ctx->fb.width, ctx->fb.height);
}

void sl_pick_ask(sl_ctx_t *ctx, void *app, int files, uint32_t rights, const char *exts, const char *start) {
    if (!ctx || !app || sl_pick_busy()) return;
    g_pk.app = app;
    g_pk.pid = sl_app_host_pid(app);
    g_pk.files = files ? 1u : 0u;
    g_pk.rights = rights;
    snprintf(g_pk.bundle, sizeof(g_pk.bundle), "%s", sl_app_host_bundle(app));
    g_pk.keep = (uint8_t)sl_bundle_path_in_catalog(g_pk.bundle);
    sl_plain_text(sl_app_host_title(app), g_pk.name, sizeof(g_pk.name));
    snprintf(g_pk.exts, sizeof(g_pk.exts), "%s", exts);
    snprintf(g_pk.start, sizeof(g_pk.start), "%s", start);
    g_pk.waiting = 1u;
    if (!sl_input_buttons()) pk_show(ctx);
}

// The request, once the program listens: a line for each thing, then the
// disks with their names (it may not ask the kernel for them).
static void pk_tell(void) {
    static char text[PEOS_PATH_MAX + 1024u];
    size_t n = (size_t)snprintf(text, sizeof(text), "%s\n%s\n%s\n", g_pk.files ? "file" : "folder", g_pk.exts, g_pk.start);
    peos_disk_info_t disks[8];
    int64_t nd = peos_disks(disks, 8u);
    for (int64_t i = 0; i < nd && n < sizeof(text); i++) {
        if (!disks[i].mount[0] || (disks[i].flags & (PEOS_DISK_SYSTEM | PEOS_DISK_ESP))) continue;
        char label[64];
        sl_plain_text(disks[i].label[0] ? disks[i].label : disks[i].name, label, sizeof(label));
        n += (size_t)snprintf(text + n, sizeof(text) - n, "%s\t%s\n", label, disks[i].mount);
    }
    sl_app_host_send_open(g_pk.task->userdata, text);
    g_pk.told = 1u;
}

void sl_pick_tick(sl_ctx_t *ctx) {
    if (!g_pk.shown) return;
    if (!pk_app_there()) {
        pk_no(ctx, "it is gone");
        return;
    }
    if (sl_app_host_widget_state(g_pk.task->userdata) == SL_HOST_WIDGET_GONE) {
        pk_no(ctx, "its window ended");
        return;
    }
    if (!g_pk.told && sl_app_host_listens(g_pk.task->userdata)) pk_tell();
    if (!g_pk.ready_ns) {
        if (g_pk.state != ST_NONE && sl_app_host_widget_state(g_pk.task->userdata) == SL_HOST_WIDGET_SHOWN) {
            g_pk.ready_ns = peos_time_ns();
            printf("starlight: pick: ready\n");
        } else if (peos_time_ns() - g_pk.since_ns > PK_START_NS) {
            pk_no(ctx, "its window does not answer");
        }
    }
}

void sl_pick_wake(void) {
    if (g_pk.shown && !g_pk.ready_ns) sl_wake_at(g_pk.since_ns + PK_START_NS + 1000000ull);
}

int sl_pick_mark(const sl_ctx_t *ctx, const void *userdata) {
    if (!sl_pick_hosts(userdata)) return 0;
    if (ctx) pk_dirty(ctx);
    return 1;
}

// ------------------------------------------------------------------- input

static int pk_is(uint16_t code, uint16_t ext) {
    return code == ext || code == (uint16_t)(ext & 0xFFu);
}

static sl_input_frame_t g_frame;   // this frame's, for the keys given to the middle

// Left and Right go to the buttons, Enter presses the one lit; with none lit
// the keys are the rows' (Enter goes into a folder and gives nothing).
static void pk_key(sl_ctx_t *ctx, const peos_input_event_t *ev, int repeat) {
    uint16_t c = ev->code;
    int left = pk_is(c, PEOS_KEY_LEFT), right = pk_is(c, PEOS_KEY_RIGHT);
    if (c == PEOS_KEY_ESC) {
        if (ev->pressed && !repeat) pk_no(ctx, "cancelled");
        return;
    }
    if (left || right) {
        if (!ev->pressed || repeat) return;
        g_pk.lit = right && g_pk.state == ST_OK ? 1 : 0;
        pk_dirty(ctx);
        return;
    }
    if (g_pk.lit >= 0) {
        if (c == PEOS_KEY_ENTER) {
            if (ev->pressed && !repeat) pk_press(ctx, g_pk.lit);
            return;
        }
        if (ev->pressed) {
            g_pk.lit = -1;
            pk_dirty(ctx);
        }
    }
    if (g_pk.ready_ns) g_pk.task->on_input(ctx, &g_frame, ev, g_pk.task->userdata);
}

int sl_pick_input(sl_ctx_t *ctx, sl_input_frame_t *in) {
    if (g_pk.waiting && !in->mouse_buttons && !in->mouse_left_released && !in->mouse_right_released) pk_show(ctx);
    int mine = g_pk.shown;
    g_frame = *in;
    g_frame.clipboard_cmds = 0u;
    g_frame.key_event_count = 0u;
    g_frame.mouse_left_pressed = g_frame.mouse_left_released = g_frame.mouse_right_pressed = g_frame.mouse_right_released = 0u;
    g_frame.mouse_wheel_x = g_frame.mouse_wheel_y = 0;
    g_frame.mouse_buttons = 0u;
    uint8_t keys = in->key_event_count;
    sl_modal_keys_sort(ctx, &g_pk.keys, in, mine, &g_pk.shown, pk_key);
    if (!mine) return 0;
    if (!g_pk.shown) return 1;
    int at = pk_button_at(ctx, ctx->cursor_x, ctx->cursor_y);
    if (in->mouse_moved) {
        int lit = at == 1 && g_pk.state != ST_OK ? -1 : at;
        if (lit != g_pk.lit) {
            g_pk.lit = (int8_t)lit;
            pk_dirty(ctx);
        }
    }
    if (in->mouse_left_pressed && at >= 0) {
        pk_press(ctx, at);
        return 1;
    }
    if (!g_pk.ready_ns) return 1;
    // The rest of the mouse is the middle's; it takes it while it is drawn.
    pk_place(ctx);
    sl_input_frame_t f = *in;
    f.clipboard_cmds = 0u;
    f.key_event_count = 0u;
    if (f.mouse_updated || f.mouse_moved || f.mouse_left_pressed || f.mouse_left_released || f.mouse_wheel_y) {
        g_pk.task->on_input(ctx, &f, NULL, g_pk.task->userdata);
        uint32_t x, y, w, h;
        if (sl_app_host_input_dirty_rect(&g_pk.win, &f, g_pk.task->userdata, &x, &y, &w, &h) || f.mouse_left_pressed ||
            f.mouse_left_released || f.mouse_wheel_y)
            pk_dirty(ctx);
    }
    if (keys) pk_dirty(ctx);
    return 1;
}

int sl_pick_cursor(const sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (!ctx || !g_pk.shown) return -1;
    int at = pk_button_at(ctx, x, y);
    if (at >= 0) return at == 1 && g_pk.state != ST_OK ? SL_CUR_NO : SL_CUR_HAND;
    if (!g_pk.ready_ns) return SL_CUR_WAIT;
    if (x < g_pk.win.x || y < g_pk.win.y || x >= g_pk.win.x + g_pk.win.width || y >= g_pk.win.y + g_pk.win.height) return SL_CUR_ARROW;
    return sl_app_host_cursor(&g_pk.win, g_pk.task->userdata, x, y);
}

int sl_pick_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l) {
    if (!ctx || !l || !g_pk.shown) return 0;
    for (int b = 0; b < 2; b++) {
        uint32_t x, y;
        if (b == 1 && g_pk.state != ST_OK) continue;
        pk_button(ctx, b, &x, &y);
        sl_focus_add(l, (int32_t)x, (int32_t)y, PK_BTN_W, PK_BTN_H, PK_BTN_H / 2u, 4u, SL_FOCUS_ID(SL_FOCUS_SRC_DIALOG, (uint32_t)b));
    }
    if (g_pk.ready_ns) sl_app_host_focus_items(&g_pk.win, g_pk.task->userdata, l);
    return 1;
}

// ----------------------------------------------------------------- drawing

static int32_t pk_base(const slsk_font_t *f, int32_t y, uint32_t h) { return y + ((int32_t)h + f->ascent - f->descent + 1) / 2; }

static void pk_text(sl_target_t *t, const slsk_font_t *f, int32_t x, int32_t y, uint32_t h, const char *s, sl_ui_color_token_t tok) {
    const sl_ui_color_t *c = sl_ui_runtime_color(tok);
    sl_text_draw(t, f, x, pk_base(f, y, h), s, c->r, c->g, c->b);
}

// The sentence under the rows: words, those of the path in the mono face.
#define WORDS 64u
typedef struct {
    char s[PEOS_PATH_MAX_PREFIX + 8u];
    uint8_t mono, space;              // space: one before it (else it sticks to the word before)
    uint8_t line;
    int32_t x;
} pk_word_t;
static pk_word_t g_word[WORDS];
static uint32_t g_nword;

static void words_add(const char *text, int mono, int *space) {
    while (*text) {
        if (*text == ' ') {
            *space = 1;
            text++;
            continue;
        }
        if (g_nword >= WORDS) return;
        pk_word_t *w = &g_word[g_nword++];
        size_t n = strcspn(text, " "), keep = n < sizeof(w->s) ? n : sizeof(w->s) - 1u;
        memcpy(w->s, text, keep);
        w->s[keep] = '\0';
        w->mono = (uint8_t)mono;
        w->space = (uint8_t)*space;
        *space = 0;
        text += n;
    }
}

static const slsk_font_t *word_font(const pk_word_t *w) { return w->mono ? g_pk.mono_f : g_pk.text_f; }

// The words on lines w wide: how many lines.
static uint32_t words_place(uint32_t w) {
    uint32_t line = 0u, x = 0u, gap = sl_text_width(g_pk.text_f, " ");
    for (uint32_t i = 0u; i < g_nword; i++) {
        uint32_t need = sl_text_width(word_font(&g_word[i]), g_word[i].s), with = need;
        for (uint32_t k = i + 1u; k < g_nword && !g_word[k].space; k++) with += sl_text_width(word_font(&g_word[k]), g_word[k].s);
        uint32_t before = g_word[i].space && x ? (g_word[i].mono && i && g_word[i - 1u].mono ? sl_text_width(g_pk.mono_f, " ") : gap) : 0u;
        if (x && g_word[i].space && x + before + with > w) {
            line++;
            x = before = 0u;
        }
        g_word[i].line = (uint8_t)line;
        g_word[i].x = (int32_t)(x + before);
        x += before + need;
    }
    return line + 1u;
}

static void pk_sentence(uint32_t w) {
    static const struct { int state; const char *key; } no[] = {
        { PEOS_GIVE_BAD, "pick.no.bad" }, { PEOS_GIVE_DISK, "pick.no.disk" }, { PEOS_GIVE_SYSTEM, "pick.no.system" },
        { PEOS_GIVE_PRIVATE, "pick.no.private" }, { PEOS_GIVE_LONG, "pick.no.long" }, { ST_FILE, "pick.no.file" },
    };
    int space = 0;
    g_nword = 0u;
    if (g_pk.state != ST_OK) {
        for (size_t i = 0u; i < sizeof(no) / sizeof(no[0]); i++)
            if (no[i].state == g_pk.state) words_add(sl_tr(no[i].key), 0, &space);
        (void)words_place(w);
        return;
    }
    int rw = (g_pk.rights & PEOS_PATH_WRITE) != 0u;
    const char *first = sl_tr(g_pk.files ? (rw ? "pick.file_rw" : "pick.file_r") : (rw ? "pick.folder_rw" : "pick.folder_r"));
    const char *then = sl_tr(g_pk.keep ? "pick.kept" : "pick.until_closed");
    char path[PEOS_PATH_MAX_PREFIX + 8u];
    // Two lines at most: a long path gives way in its middle.
    for (uint32_t room = w; room > 80u; room -= 20u) {
        g_nword = 0u;
        space = 0;
        sl_plain_text(g_pk.path, path, sizeof(path));
        sl_text_cut_middle(g_pk.mono_f, path, sizeof(path), room);
        const char *s = first;
        for (int k = 0; s; k++) {   // the app's name, then the path, where the sentence has them
            const char *mark = strstr(s, "%s");
            char part[200];
            snprintf(part, sizeof(part), "%.*s", (int)(mark ? (size_t)(mark - s) : strlen(s)), s);
            words_add(part, 0, &space);
            if (mark) words_add(k == 0 ? g_pk.name : path, k != 0, &space);
            s = mark ? mark + 2 : NULL;
        }
        words_add(then, 0, &space);
        if (words_place(w) <= 2u) return;
    }
}

static void pk_draw_button(sl_ctx_t *ctx, sl_target_t *t, int which, const char *label) {
    uint32_t x, y;
    pk_button(ctx, which, &x, &y);
    int hot = g_pk.lit == which, off = which && g_pk.state != ST_OK;
    sl_ui_ctx_surface(ctx, off ? SL_UI_SURF_FLAT : which ? (hot ? SL_UI_SURF_NIGHT_GLOW : SL_UI_SURF_NIGHT)
                                                         : (hot ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED),
                      x, y, PK_BTN_W, PK_BTN_H, PK_BTN_H / 2u);
    int32_t tx = (int32_t)x + ((int32_t)PK_BTN_W - (int32_t)sl_text_width(g_pk.btn_f, label)) / 2;
    if (off || !which) {
        pk_text(t, g_pk.btn_f, tx, (int32_t)y, PK_BTN_H, label, off ? SL_UI_COLOR_TEXT_DISABLED : SL_UI_COLOR_TEXT_PRIMARY);
        return;
    }
    uint8_t ink[3];
    sl_ui_night_ink(ink);
    sl_text_draw(t, g_pk.btn_f, tx, pk_base(g_pk.btn_f, (int32_t)y, PK_BTN_H), label, ink[0], ink[1], ink[2]);
}

static void pk_draw(sl_ctx_t *ctx, sl_target_t *t) {
    sl_win_rect_t c = pk_card(ctx);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, (uint32_t)c.x, (uint32_t)c.y, c.w, c.h, PK_RADIUS);
    int32_t x = c.x + (int32_t)PK_PAD_X, y = c.y + (int32_t)PK_PAD_TOP;
    uint32_t w = c.w - 2u * PK_PAD_X;
    const char *can = sl_tr(g_pk.rights & PEOS_PATH_WRITE ? "pick.read_write" : "pick.read");
    uint32_t cw = sl_text_width(g_pk.text_f, can);
    pk_text(t, g_pk.text_f, x + (int32_t)(w - cw), y, PK_HEAD_H, can, SL_UI_COLOR_TEXT_SECONDARY);
    char title[160];
    snprintf(title, sizeof(title), sl_tr(g_pk.files ? "pick.title_file" : "pick.title_folder"), g_pk.name);
    sl_text_cut_end(g_pk.title_f, title, sizeof(title), w - cw - PK_GAP);
    pk_text(t, g_pk.title_f, x, y, PK_HEAD_H, title, SL_UI_COLOR_TEXT_PRIMARY);

    uint32_t bx, by;
    pk_button(ctx, 0, &bx, &by);
    pk_sentence(bx - PK_BTN_GAP - (uint32_t)x);
    uint32_t lines = g_nword ? g_word[g_nword - 1u].line + 1u : 0u;
    int32_t sy = (int32_t)by + ((int32_t)PK_BTN_H - (int32_t)(lines * PK_LINE_H)) / 2;
    for (uint32_t i = 0u; i < g_nword; i++)
        pk_text(t, word_font(&g_word[i]), x + g_word[i].x, sy + (int32_t)(g_word[i].line * PK_LINE_H), PK_LINE_H, g_word[i].s,
                g_word[i].mono ? SL_UI_COLOR_TEXT_PRIMARY : SL_UI_COLOR_TEXT_SECONDARY);
    pk_draw_button(ctx, t, 0, sl_tr("common.cancel"));
    pk_draw_button(ctx, t, 1, sl_tr("pick.give"));
}

static void pk_draw_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    sl_clip_set(ctx, x, y, w, h);
    sl_target_t t = sl_target_from_ctx(ctx);
    uint8_t veil[3];
    sl_ui_veil_rgb(veil);
    sl_fill_rect_a(ctx, x, y, w, h, veil[0], veil[1], veil[2], (uint8_t)sl_sysmenu_veil());
    pk_draw(ctx, &t);
    sl_clip_clear(ctx);
    if (!g_pk.ready_ns) return;
    // The middle, in what of it is in this rect: it sets its own clips inside.
    uint32_t x0 = x > g_pk.win.x ? x : g_pk.win.x, y0 = y > g_pk.win.y ? y : g_pk.win.y;
    uint32_t x1 = x + w < g_pk.win.x + g_pk.win.width ? x + w : g_pk.win.x + g_pk.win.width;
    uint32_t y1 = y + h < g_pk.win.y + g_pk.win.height ? y + h : g_pk.win.y + g_pk.win.height;
    if (x1 <= x0 || y1 <= y0) return;
    const uint8_t limit = ctx->clip_limit;
    const uint32_t lx = ctx->limit_x, ly = ctx->limit_y, lw = ctx->limit_w, lh = ctx->limit_h;
    sl_clip_limit(ctx, x0, y0, x1 - x0, y1 - y0);
    g_pk.task->on_render(ctx, &g_pk.win, g_pk.task->userdata);
    ctx->clip_limit = limit;
    ctx->limit_x = lx;
    ctx->limit_y = ly;
    ctx->limit_w = lw;
    ctx->limit_h = lh;
    sl_clip_clear(ctx);
}

void sl_pick_render(sl_ctx_t *ctx) {
    if (!ctx || !g_pk.shown || !pk_fonts(ctx)) return;
    pk_place(ctx);
    sl_dirty_for_each_intersection(0u, 0u, ctx->fb.width, ctx->fb.height, pk_draw_rect, ctx);
}
