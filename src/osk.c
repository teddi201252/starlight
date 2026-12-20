// The keyboard on the screen: see osk.h.
#include "render/skin_metrics.h"
#include "osk.h"
#include "peos/peos.h"
#include "peos/event_abi.h"
#include "peos/capability.h"
#include "peos/dictation.h"
#include "pad_hint.h"

#include "app_host.h"
#include "dictate.h"
#include "window.h"
#include "artemis.h"
#include "gamepad.h"
#include "i18n.h"
#include "keyboard_layout.h"
#include "render/pixels.h"
#include "ui_sdk.h"

#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

// The design's measures (1440 x 900), scaled down on a narrower screen.
// The osk's measures (docs/skin-colors-plan.md, phase 14): soft's, or the
// skin's "metrics osk" when it has them (sl_skin_metrics_osk).
static struct {
    uint32_t panel_w;
    uint32_t panel_r;
    uint32_t pad_y;
    uint32_t key_h;
    uint32_t key_r;
    uint32_t key_gap;
    uint32_t row_gap;
    uint32_t bottom;
    uint32_t hint_bottom;
    uint32_t hint_right;
    uint32_t hint_btn;
    uint32_t hint_gap;
    uint32_t line_h;
    uint32_t line_pad;
    uint32_t line_gap;
} g_m_osk = { 1140u, 40u, 30u, 64u, 20u, 12u, 14u, 96u, 30u, 72u, 30u, 28u, 56u, 26u, 18u };
void sl_skin_metrics_osk(const sl_skin_t *skin) {
    static const sl_mbind_t b[] = {
        { "panel_w", &g_m_osk.panel_w, 1140, 0 },
        { "panel_r", &g_m_osk.panel_r, 40, 0 },
        { "pad_y", &g_m_osk.pad_y, 30, 0 },
        { "key_h", &g_m_osk.key_h, 64, 0 },
        { "key_r", &g_m_osk.key_r, 20, 0 },
        { "key_gap", &g_m_osk.key_gap, 12, 0 },
        { "row_gap", &g_m_osk.row_gap, 14, 0 },
        { "bottom", &g_m_osk.bottom, 96, 0 },
        { "hint_bottom", &g_m_osk.hint_bottom, 30, 0 },
        { "hint_right", &g_m_osk.hint_right, 72, 0 },
        { "hint_btn", &g_m_osk.hint_btn, 30, 0 },
        { "hint_gap", &g_m_osk.hint_gap, 28, 0 },
        { "line_h", &g_m_osk.line_h, 56, 0 },
        { "line_pad", &g_m_osk.line_pad, 26, 0 },
        { "line_gap", &g_m_osk.line_gap, 18, 0 },
    };
    sl_metrics_bind(skin, "osk", b, sizeof(b) / sizeof(b[0]));
}

#define OK_PANEL_W g_m_osk.panel_w
#define OK_PANEL_R g_m_osk.panel_r
#define OK_PAD_Y g_m_osk.pad_y
#define OK_KEY_H g_m_osk.key_h
#define OK_KEY_R g_m_osk.key_r
#define OK_KEY_GAP g_m_osk.key_gap
#define OK_ROW_GAP g_m_osk.row_gap
#define OK_BOTTOM g_m_osk.bottom   // the panel's bottom from the screen's
#define OK_HINT_BOTTOM g_m_osk.hint_bottom   // the hints' row from the screen's bottom
#define OK_HINT_RIGHT g_m_osk.hint_right
#define OK_HINT_BTN g_m_osk.hint_btn
#define OK_HINT_GAP g_m_osk.hint_gap
#define OK_ROWS 4u
#define OK_COLS 12u
#define OK_LINE_H g_m_osk.line_h   // the row with the field's text (an app's field)
#define OK_LINE_PAD g_m_osk.line_pad
#define OK_LINE_GAP g_m_osk.line_gap   // the app's name to the text

enum { K_CHAR = 0, K_SHIFT, K_BACK, K_PAGE, K_SPACE, K_ENTER, K_MIC };
enum { T_NONE = 0, T_APP, T_SEARCH, T_HUB };

typedef struct {
    uint16_t code;     // the key code (K_CHAR)
    uint16_t w;        // the design's width
    uint8_t kind;
    uint8_t shift;     // always with Shift (the symbols' row)
} ok_key_t;

typedef struct {
    uint32_t s;                          // scale, 1/1024
    uint32_t px, py, pw, ph;
    uint32_t hint_cy;                    // the hints' row middle
    uint32_t hint_x, hint_w;             // its pill
    uint32_t nrow[OK_ROWS];
    ok_key_t key[OK_ROWS][OK_COLS];
    uint32_t kx[OK_ROWS][OK_COLS], kw[OK_ROWS][OK_COLS], ky[OK_ROWS], kh;
    uint32_t lx, ly, lw, lh;             // the field's line (lh 0: none)
} ok_layout_t;

static struct {
    uint8_t open;
    uint8_t target;
    uint8_t page;                        // 0 letters, 1 numbers and symbols
    uint8_t shift;                       // the next letter a capital (LT, the arrow key)
    uint8_t press_in;                    // a press on it: its release is its own too
    uint8_t recheck;                     // a controller's click: frames to see the field still has the keyboard
    int hover;                           // the key under the pointer (row * 16 + col), -1
    uint32_t ring_seen;                  // the key with the ring when it was last drawn
    const void *win, *seen_win;
    uint32_t fid, seen_fid;
    uint8_t seen_hub;                    // Artemis's search was typing in
    const slsk_font_t *key_f, *small_f, *hint_f, *btn_f, *caps_f;
    // an app's field: its line as the keyboard shows it, and its label (else the app's name)
    char line[160];
    uint32_t caret;
    char app[64];
    // dictation (phase 7): there when the service and its model are
    // (peos/dictation.h); its state, the connection to the service
    uint8_t dict_there;
    const slsk_entry_t *mic_g, *mic20_g;
    const slsk_entry_t *shift_g, *shift_on_g, *back_g;
} g_ok = { .hover = -1 };

static uint32_t ok_sc(const ok_layout_t *L, uint32_t v) {
    return (v * L->s + 512u) / 1024u;
}

static int ok_fonts(sl_ctx_t *ctx) {
    static uint32_t seen;   // the skin of the lookups (sl_skin_stale)
    if (sl_skin_stale(&seen)) g_ok.key_f = NULL;
    if (g_ok.key_f) return 1;
    if (!ctx->skin_loaded) return 0;
    const char *names[5] = { "ui-24", "ui-17", "ui-16", "ui-13-semi", "ui-13" };
    const slsk_font_t *f[5];
    for (int i = 0; i < 5; i++) {
        const slsk_entry_t *e = sl_skin_find(&ctx->skin, names[i]);
        if (!e) return 0;
        f[i] = sl_skin_font(&ctx->skin, e);
    }
    g_ok.key_f = f[0];
    g_ok.small_f = f[1];
    g_ok.hint_f = f[2];
    g_ok.btn_f = f[3];
    g_ok.caps_f = f[4];
    g_ok.shift_g = sl_skin_find(&ctx->skin, "kb-shift");
    g_ok.mic_g = sl_skin_find(&ctx->skin, "kb-mic");
    g_ok.mic20_g = sl_skin_find(&ctx->skin, "kb-mic-20");
    g_ok.shift_on_g = sl_skin_find(&ctx->skin, "kb-shift-on");
    g_ok.back_g = sl_skin_find(&ctx->skin, "kb-back");
    return 1;
}

// A key's label in the chosen layout (empty: the layout has nothing there).
static size_t ok_label(const ok_key_t *k, uint8_t shift, char *out, size_t cap) {
    out[0] = '\0';
    size_t n = sl_keyboard_translate(k->code, (k->shift || shift) ? SL_KEYMOD_SHIFT : 0u, out, cap - 1u);
    out[n] = '\0';
    if (n == 1u && (unsigned char)out[0] < 0x20u) {   // a control character: nothing to show
        out[0] = '\0';
        n = 0u;
    }
    return n;
}

static void ok_row_add(ok_layout_t *L, uint32_t r, uint16_t code, uint16_t w, uint8_t kind, uint8_t shift) {
    if (L->nrow[r] >= OK_COLS) return;
    ok_key_t k = { code, w, kind, shift };
    if (kind == K_CHAR) {
        char b[16];
        if (!ok_label(&k, 0u, b, sizeof(b))) return;
    }
    L->key[r][L->nrow[r]++] = k;
}

// --- dictation (docs/gamepad-desktop-plan.md, phase 7; dictate.c) ------------
// The key and R2 are there only when the service and its model are; the
// dictation itself is dictate.c's (Caps+V starts one too). From here its
// state shows in the field's row.

static void ok_dirty(sl_ctx_t *ctx);

static int ok_dict_on(void) {
    return g_ok.target != T_NONE && g_ok.dict_there;   // an app's field, the app manager's or Artemis's search
}

static void ok_dict_start(sl_ctx_t *ctx, const sl_window_t *front) {
    if (!ok_dict_on()) return;
    int t = g_ok.target == T_HUB ? SL_DICT_T_HUB : g_ok.target == T_SEARCH ? SL_DICT_T_SEARCH : SL_DICT_T_APP;
    (void)sl_dict_start(ctx, t, (sl_window_t *)front, 1);
}

void sl_osk_dictation_changed(sl_ctx_t *ctx) {
    if (g_ok.open) ok_dirty(ctx);
}

static void ok_layout(const sl_ctx_t *ctx, ok_layout_t *L) {
    memset(L, 0, sizeof(*L));
    uint32_t room = ctx->fb.width > 96u ? ctx->fb.width - 96u : ctx->fb.width;
    L->s = room >= OK_PANEL_W ? 1024u : room * 1024u / OK_PANEL_W;
    if (g_ok.page == 0u) {
        for (uint16_t c = 0x10u; c <= 0x19u; c++) ok_row_add(L, 0u, c, 84u, K_CHAR, 0u);
        for (uint16_t c = 0x1Eu; c <= 0x26u; c++) ok_row_add(L, 1u, c, 84u, K_CHAR, 0u);
        ok_row_add(L, 2u, 0u, 96u, K_SHIFT, 0u);
        for (uint16_t c = 0x2Cu; c <= 0x32u; c++) ok_row_add(L, 2u, c, 84u, K_CHAR, 0u);
        ok_row_add(L, 2u, 0u, 96u, K_BACK, 0u);
        ok_row_add(L, 3u, 0u, 110u, K_PAGE, 0u);
        if (ok_dict_on()) ok_row_add(L, 3u, 0u, 84u, K_MIC, 0u);
        ok_row_add(L, 3u, 0x33u, 84u, K_CHAR, 0u);
        ok_row_add(L, 3u, 0u, 420u, K_SPACE, 0u);
        ok_row_add(L, 3u, 0x34u, 84u, K_CHAR, 0u);
        ok_row_add(L, 3u, 0u, 150u, K_ENTER, 0u);
    } else {
        // the digits, the same keys with Shift, the keys beside the letters
        for (uint16_t c = 0x02u; c <= 0x0Bu; c++) ok_row_add(L, 0u, c, 84u, K_CHAR, 0u);
        for (uint16_t c = 0x02u; c <= 0x0Bu; c++) ok_row_add(L, 1u, c, 84u, K_CHAR, 1u);
        static const uint16_t side[] = { 0x0Cu, 0x0Du, 0x1Au, 0x1Bu, 0x27u, 0x28u, 0x2Bu, 0x35u };
        for (size_t i = 0u; i < sizeof(side) / sizeof(side[0]); i++) ok_row_add(L, 2u, side[i], 84u, K_CHAR, 0u);
        ok_row_add(L, 2u, 0u, 96u, K_BACK, 0u);
        ok_row_add(L, 3u, 0u, 110u, K_PAGE, 0u);
        if (ok_dict_on()) ok_row_add(L, 3u, 0u, 84u, K_MIC, 0u);
        ok_row_add(L, 3u, 0x33u, 84u, K_CHAR, 1u);
        ok_row_add(L, 3u, 0u, 420u, K_SPACE, 0u);
        ok_row_add(L, 3u, 0x34u, 84u, K_CHAR, 1u);
        ok_row_add(L, 3u, 0u, 150u, K_ENTER, 0u);
    }
    L->kh = ok_sc(L, OK_KEY_H);
    uint32_t gap = ok_sc(L, OK_KEY_GAP), rgap = ok_sc(L, OK_ROW_GAP);
    L->pw = ok_sc(L, OK_PANEL_W);
    L->ph = 2u * ok_sc(L, OK_PAD_Y) + OK_ROWS * L->kh + (OK_ROWS - 1u) * rgap;
    // an app's field: at the top, its text (the field itself may be under
    // the keyboard; design "La tastiera sopra un campo di un'app")
    uint32_t line = g_ok.target == T_APP ? ok_sc(L, OK_LINE_H) + rgap : 0u;
    L->ph += line;
    L->px = (ctx->fb.width - L->pw) / 2u;
    uint32_t bottom = ok_sc(L, OK_BOTTOM);
    L->py = ctx->fb.height > L->ph + bottom ? ctx->fb.height - bottom - L->ph : 0u;
    for (uint32_t r = 0u; r < OK_ROWS; r++) {
        uint32_t rw = 0u;
        for (uint32_t c = 0u; c < L->nrow[r]; c++) rw += ok_sc(L, L->key[r][c].w) + (c ? gap : 0u);
        uint32_t x = L->px + (L->pw > rw ? (L->pw - rw) / 2u : 0u);
        L->ky[r] = L->py + ok_sc(L, OK_PAD_Y) + line + r * (L->kh + rgap);
        if (r == 0u && line) {   // as wide as the first row of keys
            L->lx = x;
            L->lw = rw;
            L->ly = L->py + ok_sc(L, OK_PAD_Y);
            L->lh = ok_sc(L, OK_LINE_H);
        }
        for (uint32_t c = 0u; c < L->nrow[r]; c++) {
            L->kx[r][c] = x;
            L->kw[r][c] = ok_sc(L, L->key[r][c].w);
            x += L->kw[r][c] + gap;
        }
    }
    uint32_t hb = ok_sc(L, OK_HINT_BOTTOM);
    L->hint_cy = ctx->fb.height > hb + OK_HINT_BTN / 2u ? ctx->fb.height - hb - OK_HINT_BTN / 2u : 0u;
}

// --- the hints' row: what the buttons do ------------------------------------

typedef struct {
    sl_pad_hint_t btn;    // the key (pad_hint.h: the same symbols everywhere)
    const char *what;     // String.lang key
} ok_hint_t;

static const ok_hint_t k_hints[] = {
    { SL_PAD_HINT_CONFIRM, "osk.type" }, { SL_PAD_HINT_BACK, "osk.delete" }, { SL_PAD_HINT_WEST, "osk.space_hint" },
    { SL_PAD_HINT_L2, "osk.shift" }, { SL_PAD_HINT_R2, "osk.dictate" }, { SL_PAD_HINT_MENU, "osk.enter_hint" },
    { SL_PAD_HINT_NORTH, "osk.hide" },
};
#define OK_NHINTS (sizeof(k_hints) / sizeof(k_hints[0]))
// R2 (dictate) only where dictation is
#define OK_HINT_SKIP(i) (k_hints[i].btn == SL_PAD_HINT_R2 && !ok_dict_on())

static uint32_t ok_hint_btn_w(sl_pad_hint_t btn) {
    return sl_pad_hint_width(btn);
}

static uint32_t ok_hints_width(void) {
    uint32_t w = 0u;
    for (size_t i = 0u, n = 0u; i < OK_NHINTS; i++)
        if (!OK_HINT_SKIP(i) && ++n) w += ok_hint_btn_w(k_hints[i].btn) + 10u + sl_text_width(g_ok.hint_f, sl_tr(k_hints[i].what)) + (n > 1u ? OK_HINT_GAP : 0u);
    return w;
}

static void ok_hint_pill(const sl_ctx_t *ctx, ok_layout_t *L) {
    uint32_t w = ok_hints_width() + 2u * 18u;
    uint32_t right = ctx->fb.width > ok_sc(L, OK_HINT_RIGHT) ? ctx->fb.width - ok_sc(L, OK_HINT_RIGHT) : ctx->fb.width;
    L->hint_w = w;
    L->hint_x = right > w ? right - w : 0u;
}

// --- input -------------------------------------------------------------------

static void ok_dirty(sl_ctx_t *ctx) {
    ok_layout_t L;
    ok_layout(ctx, &L);
    uint32_t top = L.py > 32u ? L.py - 32u : 0u;
    sl_dirty_add(ctx, 0u, top, ctx->fb.width, ctx->fb.height - top);
}

static void ok_set_open(sl_ctx_t *ctx, int open, uint8_t target) {
    if ((uint8_t)(open ? 1u : 0u) == g_ok.open) return;
    if (!open && sl_dict_state() != SL_DICT_OFF) sl_dict_cancel(ctx, "cancelled (the keyboard closed)");
    ok_dirty(ctx);   // its place: before it shows, or all it covered (the field's row too)
    g_ok.line[0] = '\0';
    g_ok.app[0] = '\0';
    g_ok.open = open ? 1u : 0u;
    g_ok.target = open ? target : (uint8_t)T_NONE;
    g_ok.page = 0u;
    g_ok.shift = 0u;
    g_ok.hover = -1;
    g_ok.press_in = 0u;
    g_ok.recheck = 0u;
    if (open) g_ok.dict_there = (uint8_t)sl_dict_available();
    sl_gamepad_set_osk(open);
    ok_dirty(ctx);
    printf("starlight: osk: %s\n", !open ? "closed" : target == T_SEARCH ? "open (app search)"
                                     : target == T_HUB    ? "open (artemis search)" : "open (app field)");
}

int sl_osk_open(void) {
    return g_ok.open;
}

static void ok_add(sl_input_frame_t *in, uint16_t code, uint8_t pressed) {
    if (in->key_event_count >= 16u) return;
    peos_input_event_t *e = &in->key_events[in->key_event_count++];
    memset(e, 0, sizeof(*e));
    e->code = code;
    e->pressed = pressed;
    e->time_ns = peos_time_ns();
}

static void ok_press(sl_ctx_t *ctx, sl_input_frame_t *in, const ok_key_t *k) {
    char label[16];
    switch (k->kind) {
    case K_SHIFT:
        g_ok.shift ^= 1u;
        printf("starlight: osk: key shift %s\n", g_ok.shift ? "on" : "off");
        ok_dirty(ctx);
        return;
    case K_PAGE:
        g_ok.page ^= 1u;
        g_ok.shift = 0u;
        printf("starlight: osk: key %s\n", g_ok.page ? "123" : "ABC");
        ok_dirty(ctx);
        return;
    case K_BACK: ok_add(in, PEOS_KEY_BACKSPACE, 1u); ok_add(in, PEOS_KEY_BACKSPACE, 0u); printf("starlight: osk: key delete\n"); return;
    case K_SPACE: ok_add(in, PEOS_KEY_SPACE, 1u); ok_add(in, PEOS_KEY_SPACE, 0u); printf("starlight: osk: key space\n"); return;
    case K_ENTER: ok_add(in, PEOS_KEY_ENTER, 1u); ok_add(in, PEOS_KEY_ENTER, 0u); printf("starlight: osk: key enter\n"); return;
    case K_MIC:   // pressed: it listens; pressed again: what was said goes in
        if (sl_dict_state() == SL_DICT_OFF) ok_dict_start(ctx, sl_window_get_focused());
        else sl_dict_stop(ctx);
        return;
    default: break;
    }
    uint8_t shift = (uint8_t)(k->shift || g_ok.shift);
    (void)ok_label(k, g_ok.shift, label, sizeof(label));
    if (shift) ok_add(in, PEOS_KEY_LSHIFT, 1u);
    ok_add(in, k->code, 1u);
    ok_add(in, k->code, 0u);
    if (shift) ok_add(in, PEOS_KEY_LSHIFT, 0u);
    printf("starlight: osk: key %s\n", label);
    if (g_ok.shift && !k->shift) {   // a capital, then small letters again
        g_ok.shift = 0u;
        ok_dirty(ctx);
    }
}

static int ok_hit(const ok_layout_t *L, uint32_t x, uint32_t y) {
    for (uint32_t r = 0u; r < OK_ROWS; r++) {
        if (y < L->ky[r] || y >= L->ky[r] + L->kh) continue;
        for (uint32_t c = 0u; c < L->nrow[r]; c++)
            if (x >= L->kx[r][c] && x < L->kx[r][c] + L->kw[r][c]) return (int)(r * 16u + c);
    }
    return -1;
}

static int ok_in(const ok_layout_t *L, uint32_t x, uint32_t y) {
    if (x >= L->px && x < L->px + L->pw && y >= L->py && y < L->py + L->ph) return 1;
    return x >= L->hint_x && x < L->hint_x + L->hint_w && y + OK_HINT_BTN / 2u + 8u >= L->hint_cy &&
           y < L->hint_cy + OK_HINT_BTN / 2u + 8u;
}

void sl_osk_input(sl_ctx_t *ctx, sl_input_frame_t *in) {
    if (!ctx || !in || !ok_fonts(ctx)) return;
    uint8_t lt = 0u, hide = 0u;
    sl_gamepad_take_osk(&lt, &hide);
    int talk = sl_gamepad_take_osk_talk();   // R2: held dictates, let go stops

    // what has the keyboard now: a field of the app in front, the app manager's search
    sl_window_t *front = sl_window_get_focused();
    const void *fw = (front && !front->minimized && front->task) ? (const void *)front : NULL;
    uint32_t fid = (fw && front->task->userdata) ? sl_app_host_text_focus(front->task->userdata) : 0u;
    uint32_t sx = 0u, sy = 0u, sw = 0u, sh = 0u;
    int search = sl_launcher_search_rect(ctx, &sx, &sy, &sw, &sh);
    if (search) fid = 0u;   // the app manager over the app: its search has the keys
    int pad = sl_gamepad_last_used();
    int hub = sl_hub_typing();

    if (g_ok.open) {
        int lost = g_ok.target == T_APP ? (!fid || fw != g_ok.win || fid != g_ok.fid)
                 : g_ok.target == T_HUB ? !hub : !search;
        if (lost || hide) ok_set_open(ctx, 0, T_NONE);
    } else if (pad) {
        if (hub && !g_ok.seen_hub) {
            ok_set_open(ctx, 1, T_HUB);
        } else if (fid && (fw != g_ok.seen_win || fid != g_ok.seen_fid || g_ok.recheck)) {
            ok_set_open(ctx, 1, T_APP);
            g_ok.win = fw;
            g_ok.fid = fid;
        } else if (search && in->mouse_left_pressed && ctx->cursor_x >= sx && ctx->cursor_x < sx + sw &&
                   ctx->cursor_y >= sy && ctx->cursor_y < sy + sh) {
            ok_set_open(ctx, 1, T_SEARCH);
        } else if (in->mouse_left_pressed) {
            g_ok.recheck = 3u;   // a click on the field that already has the keyboard: open it again
        }
    }
    if (g_ok.recheck && !g_ok.open) g_ok.recheck--;
    g_ok.seen_hub = (uint8_t)hub;
    g_ok.seen_win = fw;
    g_ok.seen_fid = fid;
    if (!g_ok.open) return;

    if (lt) {
        g_ok.shift ^= 1u;
        ok_dirty(ctx);
    }
    if (g_ok.target == T_APP && front && front->task && front->task->userdata) {   // the field's text changed: its row again
        char line[160], label[64];
        uint32_t caret = 0u;
        if (!sl_app_host_text_line(front->task->userdata, line, sizeof(line), &caret, label, sizeof(label)))
            line[0] = label[0] = '\0';
        if (!label[0]) snprintf(label, sizeof(label), "%s", front->title);   // no label over it: the app's name
        if (strcmp(line, g_ok.line) != 0 || caret != g_ok.caret || strcmp(label, g_ok.app) != 0) {
            snprintf(g_ok.line, sizeof(g_ok.line), "%s", line);
            snprintf(g_ok.app, sizeof(g_ok.app), "%s", label);
            printf("starlight: osk: field label %s\n", label);
            g_ok.caret = caret;
            printf("starlight: osk: field line, %u bytes\n", (unsigned)strlen(line));   // never the text itself
            ok_dirty(ctx);
        }
    }
    if (talk == 1) ok_dict_start(ctx, front);
    else if (talk == 2) sl_dict_stop(ctx);
    // the ring moved to another key: both drawn again
    uint32_t ring = sl_focus_current();
    if (ring != g_ok.ring_seen) {
        if ((ring >> 16) == SL_FOCUS_SRC_OSK || (g_ok.ring_seen >> 16) == SL_FOCUS_SRC_OSK) ok_dirty(ctx);
        g_ok.ring_seen = ring;
    }

    ok_layout_t L;
    ok_layout(ctx, &L);
    ok_hint_pill(ctx, &L);
    if (in->mouse_left_pressed && ok_in(&L, ctx->cursor_x, ctx->cursor_y)) {
        int k = ok_hit(&L, ctx->cursor_x, ctx->cursor_y);
        in->mouse_left_pressed = 0u;
        g_ok.press_in = 1u;
        if (k >= 0) ok_press(ctx, in, &L.key[k / 16][k % 16]);
    }
    if (g_ok.press_in) {
        in->mouse_buttons &= (uint8_t)~1u;
        if (in->mouse_left_released) {
            in->mouse_left_released = 0u;
            g_ok.press_in = 0u;
        }
    }
}

int sl_osk_cursor(sl_ctx_t *ctx, uint32_t x, uint32_t y) {
    if (!ctx || !g_ok.open || !ok_fonts(ctx)) return -1;
    ok_layout_t L;
    ok_layout(ctx, &L);
    ok_hint_pill(ctx, &L);
    int in = ok_in(&L, x, y);
    int k = in ? ok_hit(&L, x, y) : -1;
    if (k != g_ok.hover) {
        g_ok.hover = k;
        ok_dirty(ctx);
    }
    if (!in) return -1;
    return k >= 0 ? SL_CUR_HAND : SL_CUR_ARROW;
}

int sl_osk_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l) {
    if (!ctx || !l || !g_ok.open) return 0;
    ok_layout_t L;
    ok_layout(ctx, &L);
    for (uint32_t r = 0u; r < OK_ROWS; r++)
        for (uint32_t c = 0u; c < L.nrow[r]; c++)
            sl_focus_add(l, (int32_t)L.kx[r][c], (int32_t)L.ky[r], L.kw[r][c], L.kh, ok_sc(&L, OK_KEY_R), 5u,
                         SL_FOCUS_ID(SL_FOCUS_SRC_OSK, r * 16u + c));
    return 1;
}

// --- drawing -------------------------------------------------------------------

// Text and glyphs centred on the line cy with the font's ascent and descent.
static void ok_text(sl_target_t *t, const slsk_font_t *f, int32_t cx, int32_t cy, const char *s, uint8_t r, uint8_t g,
                    uint8_t b) {
    int32_t w = (int32_t)sl_text_width(f, s);
    sl_text_draw(t, f, cx - w / 2, cy + (f->ascent - f->descent) / 2, s, r, g, b);
}

static void ok_mask(sl_ctx_t *ctx, sl_target_t *t, const slsk_entry_t *e, int32_t cx, int32_t cy, uint8_t r, uint8_t g,
                    uint8_t b) {
    if (!e) return;
    sl_blit_mask(t, sl_skin_data(&ctx->skin, e), e->width, e->height, e->width, cx - (int32_t)e->width / 2,
                 cy - (int32_t)e->height / 2, r, g, b, 255u);
}

#define OK_RGB(tok) sl_ui_runtime_color(tok)->r, sl_ui_runtime_color(tok)->g, sl_ui_runtime_color(tok)->b

static void ok_draw_key(sl_ctx_t *ctx, sl_target_t *t, const ok_layout_t *L, uint32_t r, uint32_t c, uint32_t ring) {
    const ok_key_t *k = &L->key[r][c];
    uint32_t x = L->kx[r][c], y = L->ky[r], w = L->kw[r][c], h = L->kh, rad = ok_sc(L, OK_KEY_R);
    int id = (int)(r * 16u + c);
    int ringed = ring == SL_FOCUS_ID(SL_FOCUS_SRC_OSK, (uint32_t)id);
    int lit = k->kind == K_MIC && sl_dict_state() != SL_DICT_OFF;   // it listens or writes
    int dark = ringed || lit || k->kind == K_ENTER || (k->kind == K_SHIFT && g_ok.shift);
    sl_ui_surf_kind_t surf = ringed ? SL_UI_SURF_NIGHT_FLAT : dark ? SL_UI_SURF_NIGHT
                              : g_ok.hover == id ? SL_UI_SURF_RAISED_HI : SL_UI_SURF_RAISED;
    sl_ui_ctx_surface(ctx, surf, x, y, w, h, rad);
    uint8_t cr, cg, cb;
    if (ringed || lit || (k->kind == K_SHIFT && g_ok.shift)) {
        cr = sl_ui_runtime_color(SL_UI_COLOR_NEON)->r;
        cg = sl_ui_runtime_color(SL_UI_COLOR_NEON)->g;
        cb = sl_ui_runtime_color(SL_UI_COLOR_NEON)->b;
    } else if (dark) {
        cr = 0xE8u; cg = 0xF4u; cb = 0xFFu;
    } else {
        cr = sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY)->r;
        cg = sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY)->g;
        cb = sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY)->b;
    }
    int32_t cx = (int32_t)(x + w / 2u), cy = (int32_t)(y + h / 2u);
    char label[16];
    switch (k->kind) {
    case K_SHIFT: ok_mask(ctx, t, g_ok.shift ? g_ok.shift_on_g : g_ok.shift_g, cx, cy, cr, cg, cb); return;
    case K_BACK: ok_mask(ctx, t, g_ok.back_g, cx, cy, cr, cg, cb); return;
    case K_MIC: ok_mask(ctx, t, g_ok.mic_g, cx, cy, cr, cg, cb); return;
    case K_PAGE: ok_text(t, g_ok.small_f, cx, cy, g_ok.page ? "ABC" : "123", cr, cg, cb); return;
    case K_SPACE: ok_text(t, g_ok.small_f, cx, cy, sl_tr("osk.space"), cr, cg, cb); return;
    case K_ENTER: ok_text(t, g_ok.key_f, cx, cy, sl_tr("osk.enter"), cr, cg, cb); return;
    default: break;
    }
    (void)ok_label(k, g_ok.shift, label, sizeof(label));
    ok_text(t, g_ok.key_f, cx, cy, label, cr, cg, cb);
}

static void ok_draw_hints(sl_ctx_t *ctx, sl_target_t *t, const ok_layout_t *L) {
    uint32_t ph = OK_HINT_BTN + 16u;
    sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, L->hint_x, L->hint_cy - ph / 2u, L->hint_w, ph, ph / 2u);
    int32_t x = (int32_t)L->hint_x + 18, cy = (int32_t)L->hint_cy;
    for (size_t i = 0u; i < OK_NHINTS; i++) {
        if (OK_HINT_SKIP(i)) continue;
        x += (int32_t)sl_pad_hint_draw(ctx, t, k_hints[i].btn, x, cy) + 10;
        const char *what = sl_tr(k_hints[i].what);
        int32_t tw = (int32_t)sl_text_width(g_ok.hint_f, what);
        ok_text(t, g_ok.hint_f, x + tw / 2, cy, what, OK_RGB(SL_UI_COLOR_TEXT_SECONDARY));
        x += tw + (int32_t)OK_HINT_GAP;
    }
}

// The accent's 2 px line around the field's row (as a field with the keys).
static void ok_draw_outline(sl_target_t *t, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t r) {
    static uint8_t *mask;
    static uint32_t mw, mh;
    uint32_t W = w + 4u, H = h + 4u;
    if (!mask || mw != W || mh != H) {
        free(mask);
        mask = (uint8_t *)malloc((size_t)W * H);
        if (!mask) return;
        mw = W, mh = H;
        float hx = (float)w / 2.0f, hy = (float)h / 2.0f, rad = (float)r;
        for (uint32_t j = 0u; j < H; j++) {
            for (uint32_t i = 0u; i < W; i++) {
                float qx = fabsf((float)i + 0.5f - (float)W / 2.0f) - (hx - rad);
                float qy = fabsf((float)j + 0.5f - (float)H / 2.0f) - (hy - rad);
                float ox = qx > 0.0f ? qx : 0.0f, oy = qy > 0.0f ? qy : 0.0f;
                float in = qx > qy ? qx : qy;
                float d = sqrtf(ox * ox + oy * oy) + (in < 0.0f ? in : 0.0f) - rad;   // 0 on the field's edge
                float a = d + 0.5f < 2.5f - d ? d + 0.5f : 2.5f - d;
                mask[(size_t)j * W + i] = (uint8_t)(a <= 0.0f ? 0.0f : a >= 1.0f ? 255.0f : a * 255.0f + 0.5f);
            }
        }
    }
    sl_ui_color_t n = *sl_ui_runtime_color(SL_UI_COLOR_NEON);
    sl_blit_mask(t, mask, W, H, W, x - 2, y - 2, n.r, n.g, n.b, 255u);
}

// The field's row: its label in capitals (else the app's name), its text and the caret.
static void ok_draw_line(sl_ctx_t *ctx, sl_target_t *t, const ok_layout_t *L) {
    if (!L->lh) return;
    sl_ui_ctx_surface(ctx, SL_UI_SURF_INSET, L->lx, L->ly, L->lw, L->lh, L->lh / 2u);
    ok_draw_outline(t, (int32_t)L->lx, (int32_t)L->ly, L->lw, L->lh, L->lh / 2u);
    int32_t cy = (int32_t)(L->ly + L->lh / 2u);
    int32_t x = (int32_t)(L->lx + ok_sc(L, OK_LINE_PAD));
    sl_ui_color_t sub = *sl_ui_runtime_color(SL_UI_COLOR_TEXT_SECONDARY), ink = *sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY);
    const slsk_font_t *cf = g_ok.caps_f, *f = g_ok.key_f;
    char ch[8];
    for (size_t i = 0u; g_ok.app[i];) {   // capitals, a tenth of their size apart (as the design's caps)
        size_t n = 1u, k = 0u;
        unsigned char b = (unsigned char)g_ok.app[i];
        n = b >= 0xF0u ? 4u : b >= 0xE0u ? 3u : b >= 0xC0u ? 2u : 1u;
        for (; k < n && g_ok.app[i + k]; k++) ch[k] = g_ok.app[i + k];
        ch[k] = '\0';
        if (k == 1u && ch[0] >= 'a' && ch[0] <= 'z') ch[0] = (char)(ch[0] - 32);
        sl_text_draw(t, cf, x, cy + (cf->ascent - cf->descent) / 2, ch, sub.r, sub.g, sub.b);
        x += (int32_t)sl_text_width(cf, ch) + 1;
        i += k;
    }
    x += (int32_t)ok_sc(L, OK_LINE_GAP) - 1;
    // long: what is before the caret goes, as much as it must
    int32_t right = (int32_t)(L->lx + L->lw - ok_sc(L, OK_LINE_PAD));
    const char *s = g_ok.line;
    uint32_t caret = g_ok.caret;
    while (*s && x + (int32_t)sl_text_width(f, s) > right && caret > 0u) {
        size_t n = 1u;
        while (s[n] && ((unsigned char)s[n] & 0xC0u) == 0x80u) n++;
        s += n;
        caret = caret > n ? caret - (uint32_t)n : 0u;
    }
    sl_text_draw(t, f, x, cy + (f->ascent - f->descent) / 2, s, ink.r, ink.g, ink.b);
    char head[160];
    snprintf(head, sizeof(head), "%.*s", (int)caret, s);
    int32_t kx = x + (int32_t)sl_text_width(f, head) + 2;
    uint32_t kh = ok_sc(L, 28u);
    sl_fill_rect(ctx, (uint32_t)kx, (uint32_t)(cy - (int32_t)kh / 2), 2u, kh, ink.r, ink.g, ink.b);
    if (sl_dict_state() == SL_DICT_OFF) return;
    // dictation: "Listening..." with the microphone (speak now), "Writing..." with the accent's dot
    const char *st = sl_tr(sl_dict_state() == SL_DICT_WRITING ? "osk.writing" : "osk.listening");
    int32_t sw = (int32_t)sl_text_width(g_ok.small_f, st);
    int32_t sx = right - sw;
    sl_text_draw(t, g_ok.small_f, sx, cy + (g_ok.small_f->ascent - g_ok.small_f->descent) / 2, st, sub.r, sub.g, sub.b);
    if (sl_dict_state() != SL_DICT_WRITING) {
        ok_mask(ctx, t, g_ok.mic20_g, sx - 10 - 10, cy, sub.r, sub.g, sub.b);
    } else {
        sl_ui_ctx_surface(ctx, SL_UI_SURF_NEON_HI, (uint32_t)(sx - 10 - 10), (uint32_t)(cy - 5), 10u, 10u, 5u);
    }
}

static void ok_draw_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    sl_clip_set(ctx, x, y, w, h);
    sl_target_t t = sl_target_from_ctx(ctx);
    ok_layout_t L;
    ok_layout(ctx, &L);
    ok_hint_pill(ctx, &L);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, L.px, L.py, L.pw, L.ph, ok_sc(&L, OK_PANEL_R));
    ok_draw_line(ctx, &t, &L);
    uint32_t ring = sl_focus_current();
    for (uint32_t r = 0u; r < OK_ROWS; r++)
        for (uint32_t c = 0u; c < L.nrow[r]; c++) ok_draw_key(ctx, &t, &L, r, c, ring);
    ok_draw_hints(ctx, &t, &L);
    sl_clip_clear(ctx);
}

void sl_osk_render(sl_ctx_t *ctx) {
    if (!ctx || !g_ok.open || !ok_fonts(ctx)) return;
    ok_layout_t L;
    ok_layout(ctx, &L);
    uint32_t top = L.py > 32u ? L.py - 32u : 0u;
    sl_dirty_for_each_intersection(0u, top, ctx->fb.width, ctx->fb.height - top, ok_draw_rect, ctx);
}
