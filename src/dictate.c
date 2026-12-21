// The dictation (dictate.h): the connection to the service, the text into
// the field, the pill by it. Design: design/starlight-gamepad, "La dettatura:
// sto ascoltando" (the keyboard on the screen) and "La dettatura con la
// tastiera: Caps+V" (the pill).
#include "dictate.h"
#include "peos/peos.h"
#include "peos/event_abi.h"
#include "peos/capability.h"
#include "peos/dictation.h"
#include "app_host.h"
#include "artemis.h"
#include "i18n.h"
#include "osk.h"
#include "render/pixels.h"
#include "starlight_internal.h"
#include "ui_sdk.h"
#include "window.h"

#include <stdio.h>
#include <string.h>

#define DICT_START_NS (20000000000ull)   // the service starting: 20 s at most (QEMU emulated is slow)
#define DICT_TICK_NS (50000000ull)       // while one goes on: the connection looked at this often
#define PILL_H 34u
#define PILL_GAP 8u                      // from the field

static struct {
    uint8_t state;                       // SL_DICT_*
    uint8_t target;                      // SL_DICT_T_*
    uint8_t from_osk;
    uint8_t spawned;                     // the service started once by us
    int64_t fd;
    uint64_t since;
    sl_window_t *win;                    // the app's window (SL_DICT_T_APP)
    // the pill as last drawn: its place is damaged again when it moves or goes
    uint8_t pill_shown;
    uint32_t px, py, pw, ph;
    const slsk_font_t *f;
    const slsk_entry_t *mic;
} g_d;

int sl_dict_available(void) {
    peos_stat_t st;
    return peos_stat(DICTATION_SERVICE_PATH, strlen(DICTATION_SERVICE_PATH), &st, sizeof(st)) == 0 &&
           peos_stat(DICTATION_DIR "/model.bin", strlen(DICTATION_DIR "/model.bin"), &st, sizeof(st)) == 0;
}

int sl_dict_state(void) {
    return g_d.state;
}

static void dict_send(uint32_t op) {
    dictation_req_t r;
    memset(&r, 0, sizeof(r));
    r.magic = DICTATION_MAGIC;
    r.op = op;
    snprintf(r.lang, sizeof(r.lang), "%s", sl_i18n_code());
    peos_channel_msg_t m;
    memset(&m, 0, sizeof(m));
    m.data = &r;
    m.len = sizeof(r);
    (void)peos_channel_send(g_d.fd, &m, PEOS_CHANNEL_NONBLOCK);
}

// --- the pill ----------------------------------------------------------------

static int dict_faces(sl_ctx_t *ctx) {
    static uint32_t seen;   // the skin of the lookups (sl_skin_stale)
    if (sl_skin_stale(&seen)) g_d.f = NULL;
    if (g_d.f) return 1;
    if (!ctx->skin_loaded) return 0;
    const slsk_entry_t *e = sl_skin_find(&ctx->skin, "ui-14");
    g_d.f = e ? sl_skin_font(&ctx->skin, e) : NULL;
    g_d.mic = sl_skin_find(&ctx->skin, "kb-mic-20");
    return g_d.f != NULL;
}

// The field the dictation writes into, on the screen.
static int dict_field_rect(sl_ctx_t *ctx, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (g_d.target == SL_DICT_T_HUB) return sl_hub_search_rect(ctx, x, y, w, h);
    if (g_d.target == SL_DICT_T_SEARCH) return sl_launcher_search_rect(ctx, x, y, w, h);
    sl_window_t *front = sl_window_get_focused();
    if (!front || front != g_d.win || front->minimized || !front->task || !front->task->userdata) return 0;
    return sl_app_host_text_rect(front, x, y, w, h);
}

// Where the pill goes: under the field, its left edge on the field's; above
// it when there is no room under. 0: not shown (from the keyboard on the
// screen, or the field not on the screen).
static int dict_pill_rect(sl_ctx_t *ctx, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    uint32_t fx, fy, fw, fh;
    if (g_d.state == SL_DICT_OFF || g_d.from_osk || !dict_faces(ctx) || !dict_field_rect(ctx, &fx, &fy, &fw, &fh))
        return 0;
    const char *text = sl_tr(g_d.state == SL_DICT_WRITING ? "osk.writing" : "osk.listening");
    // the microphone (20, listening: speak) or the dot (8, writing) and 8 to
    // the text; 12 or 10 before, 14 after
    uint32_t lead = g_d.state == SL_DICT_WRITING ? 10u + 8u + 8u : 12u + 20u + 8u;
    *w = lead + sl_text_width(g_d.f, text) + 14u;
    *h = PILL_H;
    *x = fx;
    if (*x + *w > ctx->fb.width) *x = ctx->fb.width > *w ? ctx->fb.width - *w : 0u;
    *y = fy + fh + PILL_GAP + PILL_H <= ctx->fb.height ? fy + fh + PILL_GAP : (fy > PILL_GAP + PILL_H ? fy - PILL_GAP - PILL_H : 0u);
    return 1;
}

// The pill's box with the glow of its edge, for the damage.
static void dict_damage(sl_ctx_t *ctx, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t m = 4u, l = x > m ? m : x, t = y > m ? m : y;
    sl_dirty_add(ctx, x - l, y - t, w + l + m, h + t + m);
}

// The pill drawn again where it is now, and where it was.
static void dict_pill_update(sl_ctx_t *ctx) {
    uint32_t x = 0u, y = 0u, w = 0u, h = 0u;
    int shown = dict_pill_rect(ctx, &x, &y, &w, &h);
    if (g_d.pill_shown && (!shown || x != g_d.px || y != g_d.py || w != g_d.pw)) dict_damage(ctx, g_d.px, g_d.py, g_d.pw, g_d.ph);
    if (shown) dict_damage(ctx, x, y, w, h);
    g_d.pill_shown = (uint8_t)shown;
    g_d.px = x;
    g_d.py = y;
    g_d.pw = w;
    g_d.ph = h;
}

static void dict_changed(sl_ctx_t *ctx) {
    sl_osk_dictation_changed(ctx);
    dict_pill_update(ctx);
}

static void dict_draw_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    sl_clip_set(ctx, x, y, w, h);
    sl_target_t t = sl_target_from_ctx(ctx);
    uint32_t px = g_d.px, py = g_d.py, pw = g_d.pw, ph = g_d.ph;
    // the "Copiato" pill's look (clipboard.c): night, a neon edge
    sl_ui_ctx_surface(ctx, SL_UI_SURF_NEON_DOT, px - 1u, py - 1u, pw + 2u, ph + 2u, (ph + 2u) / 2u);
    sl_ui_ctx_surface(ctx, (sl_ui_surf_kind_t)SL_UI_SURF_DARK, px, py, pw, ph, ph / 2u);   // a dark pill, apart from the accent
    int32_t cy = (int32_t)(py + ph / 2u), tx;
    if (g_d.state != SL_DICT_WRITING) {   // listening: the microphone, speak now
        if (g_d.mic)
            sl_blit_mask(&t, sl_skin_data(&ctx->skin, g_d.mic), g_d.mic->width, g_d.mic->height, g_d.mic->width,
                         (int32_t)px + 12, cy - (int32_t)g_d.mic->height / 2, 0x59u, 0xD0u, 0xFFu, 255u);
        tx = (int32_t)px + 12 + 20 + 8;
    } else {   // writing: the dot
        sl_ui_ctx_surface(ctx, SL_UI_SURF_NEON_DOT, px + 10u, (uint32_t)(cy - 4), 8u, 8u, 4u);
        tx = (int32_t)px + 10 + 8 + 8;
    }
    const char *text = sl_tr(g_d.state == SL_DICT_WRITING ? "osk.writing" : "osk.listening");
    sl_text_draw(&t, g_d.f, tx, cy + (g_d.f->ascent - g_d.f->descent) / 2, text, 0xE8u, 0xF4u, 0xFFu);
    sl_clip_clear(ctx);
}

void sl_dict_render(sl_ctx_t *ctx) {
    if (!ctx || !g_d.pill_shown || g_d.state == SL_DICT_OFF) return;
    sl_dirty_for_each_intersection(g_d.px > 2u ? g_d.px - 2u : 0u, g_d.py > 2u ? g_d.py - 2u : 0u, g_d.pw + 4u, g_d.ph + 4u,
                                   dict_draw_rect, ctx);
}

// --- the dictation -----------------------------------------------------------

static void dict_end(sl_ctx_t *ctx, const char *why) {
    if (g_d.fd > 0) (void)peos_fclose((uint64_t)g_d.fd);
    g_d.fd = 0;
    if (g_d.state != SL_DICT_OFF) printf("starlight: dictation %s\n", why);
    g_d.state = SL_DICT_OFF;
    dict_changed(ctx);
}

// The service's connection; the service started (once, with only what it
// needs) when nobody answers.
static int dict_connect(void) {
    int64_t fd = peos_svc_connect(DICTATION_SERVICE_NAME);
    if (fd >= 0) return (int)(g_d.fd = fd) > 0;
    if (!g_d.spawned) {
        g_d.spawned = 1u;
        const char path[] = DICTATION_SERVICE_PATH;
        if (peos_cap_set_spawn_mask(PEOS_CAP_MICROPHONE | PEOS_CAP_SERVICE | PEOS_CAP_FS_READ) == 0 &&
            peos_spawnv(path, sizeof(path) - 1u, "", -1, -1, -1) >= 0)
            printf("starlight: dictation service started\n");
    }
    return 0;
}

int sl_dict_start(sl_ctx_t *ctx, int target, sl_window_t *win, int from_osk) {
    if (g_d.state != SL_DICT_OFF || !sl_dict_available()) return 0;
    g_d.state = SL_DICT_STARTING;
    g_d.target = (uint8_t)target;
    g_d.win = win;
    g_d.from_osk = (uint8_t)(from_osk ? 1u : 0u);
    g_d.since = peos_time_ns();
    g_d.fd = 0;
    if (dict_connect()) dict_send(DICTATION_OP_LISTEN);
    printf("starlight: dictation asked (%s)\n", from_osk ? "the keyboard on the screen" : "Caps+V");
    dict_changed(ctx);
    sl_wake_at(peos_time_ns() + DICT_TICK_NS);
    return 1;
}

void sl_dict_stop(sl_ctx_t *ctx) {
    if (g_d.state == SL_DICT_STARTING) {   // let go before it listened: nothing
        dict_end(ctx, "cancelled");
        return;
    }
    if (g_d.state == SL_DICT_LISTENING && g_d.fd > 0) dict_send(DICTATION_OP_STOP);
}

void sl_dict_cancel(sl_ctx_t *ctx, const char *why) {
    if (g_d.state != SL_DICT_OFF) dict_end(ctx, why);
}

// The words into the field: an app's at its caret (a space before them when
// they follow a word), a search's at its end.
static int dict_put(sl_ctx_t *ctx, const char *words) {
    if (g_d.target == SL_DICT_T_HUB) {
        if (!sl_hub_typing()) return 0;
        sl_hub_search_insert(ctx, words);
        return 1;
    }
    if (g_d.target == SL_DICT_T_SEARCH) {
        uint32_t x, y, w, h;
        if (!sl_launcher_search_rect(ctx, &x, &y, &w, &h)) return 0;
        sl_launcher_search_insert(ctx, words);
        return 1;
    }
    sl_window_t *front = sl_window_get_focused();
    if (!front || front != g_d.win || !front->task || !front->task->userdata) return 0;
    char line[160], label[8];
    uint32_t caret = 0u;
    int after_word = sl_app_host_text_line(front->task->userdata, line, sizeof(line), &caret, label, sizeof(label)) &&
                     caret > 0u && line[caret - 1u] != ' ';
    static char text[DICTATION_TEXT_MAX + 2];
    snprintf(text, sizeof(text), "%s%s", after_word ? " " : "", words);
    return sl_app_host_insert_text(front, text);
}

void sl_dict_tick(sl_ctx_t *ctx) {
    if (g_d.state == SL_DICT_OFF) return;
    if (g_d.fd <= 0) {
        if (dict_connect()) dict_send(DICTATION_OP_LISTEN);
        else if (peos_time_ns() - g_d.since > DICT_START_NS) {
            dict_end(ctx, "failed: no service");
            return;
        }
    }
    for (int i = 0; g_d.fd > 0 && i < 8; i++) {
        static dictation_ev_t ev;
        peos_channel_msg_t m;
        memset(&m, 0, sizeof(m));
        m.data = &ev;
        m.len = sizeof(ev);
        int64_t rc = peos_channel_recv(g_d.fd, &m, PEOS_CHANNEL_NONBLOCK);
        if (rc == PEOS_CHANNEL_AGAIN) break;
        if (rc < 0) {
            dict_end(ctx, "ended");
            return;
        }
        if (ev.magic != DICTATION_MAGIC) continue;
        switch (ev.kind) {
        case DICTATION_EV_LISTENING:
            g_d.state = SL_DICT_LISTENING;
            printf("starlight: dictation listening\n");
            dict_changed(ctx);
            break;
        case DICTATION_EV_WORKING:
            g_d.state = SL_DICT_WRITING;
            printf("starlight: dictation writing\n");
            dict_changed(ctx);
            break;
        case DICTATION_EV_TEXT: {
            int put = dict_put(ctx, ev.text);
            printf("starlight: dictation text, %u bytes%s\n", (unsigned)strlen(ev.text), put ? "" : " (no field)");
            dict_end(ctx, "done");
            return;
        }
        case DICTATION_EV_NOTHING: dict_end(ctx, "heard nothing"); return;
        case DICTATION_EV_ERROR: {
            char why[32];
            snprintf(why, sizeof(why), "error %d", (int)ev.error);
            dict_end(ctx, why);
            return;
        }
        default: break;
        }
    }
    dict_pill_update(ctx);   // the field may have moved (its window dragged)
    sl_wake_at(peos_time_ns() + DICT_TICK_NS);
}

// Caps+V (a keyboard): held listens into the field that has the keys, let go
// writes. The keyboard on the screen open: its row shows the state.
void sl_dict_key(sl_ctx_t *ctx, int pressed) {
    if (!pressed) {
        if (g_d.state != SL_DICT_OFF && !g_d.from_osk) sl_dict_stop(ctx);
        return;
    }
    if (g_d.state != SL_DICT_OFF) return;
    int target = 0;
    sl_window_t *win = NULL;
    uint32_t x, y, w, h;
    if (sl_hub_typing()) {
        target = SL_DICT_T_HUB;
    } else if (sl_launcher_search_rect(ctx, &x, &y, &w, &h)) {
        target = SL_DICT_T_SEARCH;
    } else {
        sl_window_t *front = sl_window_get_focused();
        if (front && !front->minimized && front->task && front->task->userdata &&
            sl_app_host_text_focus(front->task->userdata)) {
            target = SL_DICT_T_APP;
            win = front;
        }
    }
    if (!target) {
        printf("starlight: dictation: Caps+V with no field\n");
        return;
    }
    if (!sl_dict_available()) {
        printf("starlight: dictation: Caps+V, not downloaded\n");
        return;
    }
    (void)sl_dict_start(ctx, target, win, 0);
}
