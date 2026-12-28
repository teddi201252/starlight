#include "render/skin_metrics.h"
#include "desktop.h"

#include "starlight_internal.h"
#include "render/blit.h"
#include "render/pixels.h"
#include "render/surface.h"
#include "peos/net.h"
#include "peos/tz.h"
#include "ui_sdk.h"
#include "notify.h"
#include "music.h"
#include "volpop.h"
#include "water.h"
#include "focus.h"
#include "widgets.h"
#include "i18n.h"
#include "peos/audio.h"
#include "peos/calendar_file.h"
#include "peos/notify.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>

#define SL_DESK_BAR_H SL_DESK_BAR_HEIGHT
uint32_t g_sl_bar_h = 44u;
void sl_skin_metrics_bar(const sl_skin_t *skin) {
    static const sl_mbind_t b[] = { { "h", &g_sl_bar_h, 44, 0 } };
    sl_metrics_bind(skin, "bar", b, 1u);
}

// The desk's measures (docs/skin-colors-plan.md, phase 14): soft's, or the
// skin's "metrics desk" when it has them (sl_skin_metrics_desk).
static struct {
    uint32_t left;
    uint32_t clock_w;
    uint32_t clock_top;
    uint32_t cal_w;
    uint32_t cal_gap;
    uint32_t vol_w;
    uint32_t vol_h;
    uint32_t cpu_s;
    uint32_t net_w;
    uint32_t net_h;
    int32_t shadow;
    int32_t shadow_reach;
    int32_t cal_pad;
    int32_t cal_pad_br;
    uint32_t cal_card_max_h;
} g_m_desk = { 172u, 300u, 72u, 330u, 48u, 112u, 270u, 112u, 340u, 170u, 30, 50, 20, 40, 306u };
void sl_skin_metrics_desk(const sl_skin_t *skin) {
    static const sl_mbind_t b[] = {
        { "left", &g_m_desk.left, 172, 0 },
        { "clock_w", &g_m_desk.clock_w, 300, 0 },
        { "clock_top", &g_m_desk.clock_top, 72, 0 },
        { "cal_w", &g_m_desk.cal_w, 330, 0 },
        { "cal_gap", &g_m_desk.cal_gap, 48, 0 },
        { "vol_w", &g_m_desk.vol_w, 112, 0 },
        { "vol_h", &g_m_desk.vol_h, 270, 0 },
        { "cpu_s", &g_m_desk.cpu_s, 112, 0 },
        { "net_w", &g_m_desk.net_w, 340, 0 },
        { "net_h", &g_m_desk.net_h, 170, 0 },
        { "shadow", &g_m_desk.shadow, 30, 1 },
        { "shadow_reach", &g_m_desk.shadow_reach, 50, 1 },
        { "cal_pad", &g_m_desk.cal_pad, 20, 1 },
        { "cal_pad_br", &g_m_desk.cal_pad_br, 40, 1 },
        { "cal_card_max_h", &g_m_desk.cal_card_max_h, 306, 0 },
    };
    sl_metrics_bind(skin, "desk", b, sizeof(b) / sizeof(b[0]));
}

#define SL_DESK_LEFT g_m_desk.left   // widgets start right of the dock and its fin
#define SL_DESK_CLOCK_W g_m_desk.clock_w
#define SL_DESK_CLOCK_TOP g_m_desk.clock_top
#define SL_DESK_CAL_W g_m_desk.cal_w
#define SL_DESK_CAL_GAP g_m_desk.cal_gap
#define SL_DESK_POLL_MS 2000u
// The widgets of PeOS (tavola Desktop). Which ones are on the desktop, and
// where, is the list of widgets.c (docs/release-1.0.0-plan.md, phase 18).
#define SL_DESK_VOL_W g_m_desk.vol_w
#define SL_DESK_VOL_H g_m_desk.vol_h
#define SL_DESK_CPU_S g_m_desk.cpu_s
#define SL_DESK_NET_W g_m_desk.net_w
#define SL_DESK_NET_H g_m_desk.net_h
#define SL_DESK_SHADOW g_m_desk.shadow   // the room a widget needs past it to be shown
// What the shadows reach past a widget: under the mouse the light one goes
// 12 + 37 px up and left, the dark one as far down and right (see
// sl_desk_raised_style; reach = 3 box radii + 1, render/surface.c).
#define SL_DESK_SHADOW_REACH g_m_desk.shadow_reach
#define SL_DESK_CAL_CARD_MAX_H g_m_desk.cal_card_max_h   // six weeks (sl_desk_draw_calendar)
#define SL_DESK_NET_BARS 7u

typedef sl_wg_rect_t sl_desk_rect_t;

// What the widgets show, as last drawn.
static struct {
    uint8_t ready;
    const slsk_font_t *bar, *bar_bold, *digits, *day, *date, *cal_title, *cal, *cal_bold;
    const slsk_entry_t *logo, *wifi, *volume, *globe;
    const slsk_entry_t *topbar;   // the skin's own top bar ("topbar-a", "topbar-n-a"), or none: the wallpaper
    uint8_t bar_caps;             // metrics bar caps=yes: its texts in capitals (phase 17)
    int32_t bar_track;            // metrics bar track=: px more between their letters
    // the network in the top bar (design: "La rete nella barra in alto")
    const slsk_entry_t *wifi_off, *cable, *cable_off;
    const slsk_entry_t *battery[5], *battery_charge;   // bar-battery-0..4 (empty .. full), charging
    const slsk_font_t *w_label, *w_value, *w_small, *mono, *mono_small;
    sl_desk_rect_t bar_r;
    int8_t hot, pressed;                  // widget under the mouse / held down (its place in g_sl_wg, -1 none)
    uint8_t dragging;                     // the pressed widget follows the mouse (the volume)
    int32_t local_volume;                 // set from the desktop, until the poller reads it back
    int32_t unmute_volume;                // the level before the mute key (-1: not muted)
    uint64_t local_volume_until;
    int32_t shown_volume, shown_cpu;      // last drawn
    int32_t vol_x0, vol_x1;               // the symbol and the number in the bar (x1 0: not shown)
    sl_water_t water;                     // the volume widget's (water.h)
    uint64_t water_ns;                    // its last step
    int32_t hand_x;                       // the mouse on it, for the wave to start there (-1: elsewhere)
    uint32_t shown_net;                   // feed version of the network card
    uint8_t dark_bar;                // the wallpaper under it is dark: light text
    uint32_t cal_h;                  // the calendar's card as last drawn (its month)
    uint8_t dark[SL_WG_MAX];         // the same under each widget (the clock has no card)
    int64_t minute, day_no;          // last drawn
    const void *focus_task;
    char focus_title[64];
    uint8_t editing;                 // the bar says "Edit desktop" instead
    uint32_t data_version;
    uint32_t music_version;          // of the music pill, as last drawn
} g_desk;

// Filled by the poller thread: netd and the audio config can be slow or
// absent, and the frame loop never waits for them.
static struct {
    volatile uint32_t version;       // odd while being written
    uint8_t ip[4];
    uint8_t has_ip;
    // The cards (netd, docs/multi-netif-plan.md): the media of the one in
    // use (1 cable, 2 Wi-Fi, 0 none), whether one has its link and waits for
    // an address, whether there is a Wi-Fi card at all.
    uint8_t media, asking, have_wifi;
    int32_t volume;                  // -1 unknown
    int32_t cpu;                     // load 0..100 over the last poll, -1 unknown
    uint64_t rx_rate, tx_rate;       // bytes a second over the last poll
    uint64_t hist[SL_DESK_NET_BARS]; // rx + tx a second, oldest first
    uint32_t net_version;            // bumped when the rates move
    int32_t battery;                 // percent, -1 no battery
    uint32_t battery_flags;          // PEOS_BATTERY_*
} g_feed = { .battery = -1 };
static uint8_t g_poller_stack[16384] __attribute__((aligned(16)));
static uint8_t g_poller_started;

// Day and month names: date.day.<0-6, Sunday first>, date.month.<0-11>,
// date.week.<0-6, Monday first> in the language's sentences.
static const char *sl_desk_day(int wday) {
    static const char *const k[7] = { "date.day.0", "date.day.1", "date.day.2", "date.day.3", "date.day.4",
                                      "date.day.5", "date.day.6" };
    return sl_tr(k[wday % 7]);
}

static const char *sl_desk_month(int month) {
    static const char *const k[12] = { "date.month.0", "date.month.1", "date.month.2", "date.month.3",
                                       "date.month.4", "date.month.5", "date.month.6", "date.month.7",
                                       "date.month.8", "date.month.9", "date.month.10", "date.month.11" };
    return sl_tr(k[month % 12]);
}

static const char *const k_week[7] = { "date.week.0", "date.week.1", "date.week.2", "date.week.3",
                                       "date.week.4", "date.week.5", "date.week.6" };

// ------------------------------------------------------------------ poller

// The poller's view of the last sample, to turn counters into rates.
static struct {
    uint8_t have;
    uint64_t busy, idle, rx, tx, ns;
} g_prev;

// The battery every 5 s, so the charger shows soon after it is plugged in
// (the kernel reads the whole battery at most every 20 s, and in between
// only the charger, one SMC key, at most every 4 s).
#define SL_DESK_BATTERY_POLLS (5000u / SL_DESK_POLL_MS)

static void sl_desk_poller(void *arg) {
    (void)arg;
    uint32_t battery_wait = 0u;
    int32_t battery = -1;
    uint32_t battery_flags = 0u;
    for (;;) {
        uint8_t battery_moved = 0u;
        if (battery_wait == 0u) {
            peos_battery_t b;
            int32_t pct = -1;
            uint32_t fl = 0u;
            if (peos_battery(&b) == 0 && (b.flags & PEOS_BATTERY_PRESENT)) {
                pct = (int32_t)b.percent;
                fl = b.flags;
            }
            battery_moved = pct != battery || fl != battery_flags;
            battery = pct;
            battery_flags = fl;
            battery_wait = SL_DESK_BATTERY_POLLS;
        }
        battery_wait--;
        peos_netcfg_t cfg;
        memset(&cfg, 0, sizeof(cfg));
        uint8_t has_ip = (net_config_get(&cfg) == NET_OK && (cfg.ip[0] | cfg.ip[1] | cfg.ip[2] | cfg.ip[3])) ? 1u : 0u;
        // Which card is in use (its symbol in the bar), and whether one with
        // its link is still asking for an address.
        uint8_t media = 0u, asking = 0u, have_wifi = 0u, asking_media = 0u;
        for (uint32_t i = 0u; i < 4u; i++) {
            net_iface_t nif;
            memset(&nif, 0, sizeof(nif));
            if (net_if_get(i, &nif) != NET_OK) break;
            uint8_t addr = (nif.cfg.ip[0] | nif.cfg.ip[1] | nif.cfg.ip[2] | nif.cfg.ip[3]) ? 1u : 0u;
            if (nif.media == 2u) have_wifi = 1u;
            if (nif.in_use && addr) media = nif.media ? nif.media : 1u;
            if (nif.link_up && !addr && !asking_media) asking_media = nif.media ? nif.media : 1u;
        }
        if (!has_ip && asking_media) {
            asking = 1u;
            media = asking_media;
        }
        if (has_ip && !media) media = have_wifi ? 2u : 1u;   // netd of before: no interfaces
        // The kernel's volume and CPU time (no capability needed), netd's bytes.
        peos_sysinfo_t si;
        memset(&si, 0, sizeof(si));
        uint8_t have_si = peos_sysinfo(&si) >= 0;
        net_stats_t ns;
        memset(&ns, 0, sizeof(ns));
        uint8_t have_ns = net_stats(&ns) == NET_OK;
        uint64_t now = peos_time_ns();

        int32_t vol = have_si ? (int32_t)si.volume : -1;
        int32_t cpu = g_feed.cpu;
        uint64_t rx_rate = g_feed.rx_rate, tx_rate = g_feed.tx_rate;
        uint8_t net_moved = 0u;
        if (g_prev.have && have_si) {
            uint64_t db = si.cpu_busy_cycles - g_prev.busy, di = si.cpu_idle_cycles - g_prev.idle;
            cpu = (db + di) ? (int32_t)((db * 100u + (db + di) / 2u) / (db + di)) : 0;
        }
        if (g_prev.have && have_ns && now > g_prev.ns) {
            uint64_t dt = now - g_prev.ns;
            rx_rate = (ns.bytes_rx - g_prev.rx) * 1000000000ull / dt;
            tx_rate = (ns.bytes_tx - g_prev.tx) * 1000000000ull / dt;
            net_moved = 1u;
        }
        if (have_si) {
            g_prev.busy = si.cpu_busy_cycles;
            g_prev.idle = si.cpu_idle_cycles;
        }
        if (have_ns) {
            g_prev.rx = ns.bytes_rx;
            g_prev.tx = ns.bytes_tx;
            g_prev.ns = now;
        }
        g_prev.have = have_si || have_ns;

        if (has_ip != g_feed.has_ip || vol != g_feed.volume || memcmp(cfg.ip, g_feed.ip, 4) != 0 ||
            media != g_feed.media || asking != g_feed.asking || have_wifi != g_feed.have_wifi ||
            cpu != g_feed.cpu || net_moved || battery_moved) {
            __atomic_add_fetch(&g_feed.version, 1u, __ATOMIC_RELEASE);
            g_feed.battery = battery;
            g_feed.battery_flags = battery_flags;
            memcpy(g_feed.ip, cfg.ip, 4);
            g_feed.has_ip = has_ip;
            g_feed.media = media;
            g_feed.asking = asking;
            g_feed.have_wifi = have_wifi;
            g_feed.volume = vol;
            g_feed.cpu = cpu;
            if (net_moved) {
                g_feed.rx_rate = rx_rate;
                g_feed.tx_rate = tx_rate;
                memmove(g_feed.hist, g_feed.hist + 1, sizeof(g_feed.hist) - sizeof(g_feed.hist[0]));
                g_feed.hist[SL_DESK_NET_BARS - 1u] = rx_rate + tx_rate;
                g_feed.net_version++;
            }
            __atomic_add_fetch(&g_feed.version, 1u, __ATOMIC_RELEASE);
            sl_wake_signal();   // the desktop, waiting, draws it
        }
        peos_sleep(SL_DESK_POLL_MS);
    }
}

// A consistent copy of the feed; 0 if the poller is writing right now.
static int sl_desk_feed(uint8_t ip[4], uint8_t *has_ip, int32_t *volume, uint32_t *version) {
    uint32_t v0 = __atomic_load_n(&g_feed.version, __ATOMIC_ACQUIRE);
    if (v0 & 1u) return 0;
    memcpy(ip, g_feed.ip, 4);
    *has_ip = g_feed.has_ip;
    *volume = g_feed.volume;
    if (__atomic_load_n(&g_feed.version, __ATOMIC_ACQUIRE) != v0) return 0;
    *version = v0;
    if (g_desk.local_volume >= 0 && peos_time_ns() < g_desk.local_volume_until) *volume = g_desk.local_volume;
    return 1;
}

// The widgets' share of the feed, consistent like the above.
typedef struct {
    int32_t volume, cpu;
    uint64_t rx_rate, tx_rate, hist[SL_DESK_NET_BARS];
    uint32_t net_version;
    uint8_t ip[4], has_ip;
} sl_desk_widgets_feed_t;

static int sl_desk_widgets_feed(sl_desk_widgets_feed_t *out) {
    uint32_t v0 = __atomic_load_n(&g_feed.version, __ATOMIC_ACQUIRE);
    if (v0 & 1u) return 0;
    out->volume = g_feed.volume;
    out->cpu = g_feed.cpu;
    out->rx_rate = g_feed.rx_rate;
    out->tx_rate = g_feed.tx_rate;
    memcpy(out->hist, g_feed.hist, sizeof(out->hist));
    out->net_version = g_feed.net_version;
    memcpy(out->ip, g_feed.ip, 4);
    out->has_ip = g_feed.has_ip;
    if (g_desk.local_volume >= 0 && peos_time_ns() < g_desk.local_volume_until) out->volume = g_desk.local_volume;
    return __atomic_load_n(&g_feed.version, __ATOMIC_ACQUIRE) == v0;
}

void sl_desk_battery(int32_t *pct, uint32_t *flags) {
    *pct = g_feed.battery;   // words, each read whole
    *flags = g_feed.battery_flags;
}

// ------------------------------------------------------------------ setup

static const slsk_font_t *sl_desk_font(const sl_ctx_t *ctx, const char *name) {
    const slsk_entry_t *e = sl_skin_find(&ctx->skin, name);
    return e ? sl_skin_font(&ctx->skin, e) : NULL;
}

static int sl_desk_ready(sl_ctx_t *ctx) {
    static uint32_t seen;   // the skin of the lookups (sl_skin_stale)
    if (sl_skin_stale(&seen)) g_desk.ready = 0u;
    if (g_desk.ready) return g_desk.ready == 1u;
    g_desk.ready = 2u;
    if (!ctx->skin_loaded) return 0;
    // the top bar's fonts: the skin's own for it (bar-text, bar-text-bold), else the interface's
    g_desk.bar = sl_desk_font(ctx, "bar-text");
    g_desk.bar_bold = sl_desk_font(ctx, "bar-text-bold");
    if (!g_desk.bar) g_desk.bar = sl_desk_font(ctx, "ui-14");
    if (!g_desk.bar_bold) g_desk.bar_bold = sl_desk_font(ctx, "ui-15-mid");
    g_desk.topbar = sl_skin_find(&ctx->skin, sl_ui_runtime_night() ? "topbar-n-a" : "topbar-a");
    if (!g_desk.topbar && sl_ui_runtime_night()) g_desk.topbar = sl_skin_find(&ctx->skin, "topbar-a");
    g_desk.bar_caps = !strcmp(sl_skin_metric_word(&ctx->skin, "bar", "caps", "no"), "yes");
    g_desk.bar_track = sl_skin_metric_int(&ctx->skin, "bar", "track", 0);
    if (g_desk.bar_track < 0 || g_desk.bar_track > 8) g_desk.bar_track = 0;
    g_desk.digits = sl_desk_font(ctx, "clock-136");
    g_desk.day = sl_desk_font(ctx, "mono-32");
    g_desk.date = sl_desk_font(ctx, "mono-30-light");
    g_desk.cal_title = sl_desk_font(ctx, "mono-24");
    g_desk.cal = sl_desk_font(ctx, "mono-16");
    g_desk.cal_bold = sl_desk_font(ctx, "mono-16-bold");
    g_desk.logo = sl_skin_find(&ctx->skin, "bar-logo");
    g_desk.wifi = sl_skin_find(&ctx->skin, "bar-wifi");
    g_desk.wifi_off = sl_skin_find(&ctx->skin, "bar-wifi-off");
    g_desk.cable = sl_skin_find(&ctx->skin, "bar-cable");
    g_desk.cable_off = sl_skin_find(&ctx->skin, "bar-cable-off");
    g_desk.volume = sl_skin_find(&ctx->skin, "bar-volume");
    for (int i = 0; i < 5; i++) {
        char name[20];
        snprintf(name, sizeof(name), "bar-battery-%d", i);
        g_desk.battery[i] = sl_skin_find(&ctx->skin, name);
    }
    g_desk.battery_charge = sl_skin_find(&ctx->skin, "bar-battery-charge");
    g_desk.globe = sl_skin_find(&ctx->skin, "globe-40");
    g_desk.w_label = sl_desk_font(ctx, "ui-15");
    g_desk.w_value = sl_desk_font(ctx, "ui-22-mid");
    g_desk.w_small = sl_desk_font(ctx, "ui-14");
    g_desk.mono = sl_desk_font(ctx, "mono-16");
    g_desk.mono_small = sl_desk_font(ctx, "mono-13");
    if (!g_desk.bar || !g_desk.bar_bold || !g_desk.digits || !g_desk.day || !g_desk.date || !g_desk.cal_title ||
        !g_desk.cal || !g_desk.cal_bold || !g_desk.logo || !g_desk.wifi || !g_desk.volume || !g_desk.globe ||
        !g_desk.w_label || !g_desk.w_value || !g_desk.w_small || !g_desk.mono || !g_desk.mono_small) {
        peos_puts("starlight: skin lacks the desktop widgets\n");
        return 0;
    }
    g_feed.volume = -1;
    g_feed.cpu = -1;
    g_desk.hot = g_desk.pressed = -1;
    g_desk.local_volume = -1;
    g_desk.hand_x = -1;
    g_desk.unmute_volume = -1;
    g_desk.ready = 1u;
    return 1;
}

// Where the widgets are drawn: the desktop's layer, or, while one is dragged
// or shown in the panel, the frame or a picture (sl_desk_item_draw).
static struct {
    uint8_t *px;
    size_t stride;
} g_dst;

static sl_target_t sl_desk_target(const sl_ctx_t *ctx, const sl_desk_rect_t *clip) {
    sl_target_t t;
    memset(&t, 0, sizeof(t));
    t.px = g_dst.px ? g_dst.px : ctx->desk_frame;
    t.stride = g_dst.px ? g_dst.stride : ctx->bg_frame_stride;
    t.bpp = ctx->bytespp;
    t.clip_x0 = clip->x < 0 ? 0 : clip->x;
    t.clip_y0 = clip->y < 0 ? 0 : clip->y;
    t.clip_x1 = clip->x + (int32_t)clip->w;
    t.clip_y1 = clip->y + (int32_t)clip->h;
    if (t.clip_x1 > (int32_t)ctx->fb.width) t.clip_x1 = (int32_t)ctx->fb.width;
    if (t.clip_y1 > (int32_t)ctx->fb.height) t.clip_y1 = (int32_t)ctx->fb.height;
    return t;
}

// Average luminance of the background under r, 0..255.
static uint32_t sl_desk_luma(const sl_ctx_t *ctx, const sl_desk_rect_t *r) {
    uint64_t sum = 0u, n = 0u;
    for (uint32_t y = (uint32_t)r->y; y < (uint32_t)r->y + r->h && y < ctx->fb.height; y += 4u) {
        for (uint32_t x = (uint32_t)r->x; x < (uint32_t)r->x + r->w && x < ctx->fb.width; x += 4u) {
            const uint8_t *p = ctx->bg_frame + (size_t)y * ctx->bg_frame_stride + (size_t)x * ctx->bytespp;
            sum += (uint64_t)p[2] * 54u + (uint64_t)p[1] * 183u + (uint64_t)p[0] * 19u;
            n += 256u;
        }
    }
    return n ? (uint32_t)(sum / n) : 255u;
}

// Back to the plain background, then mark the region dirty on screen.
static void sl_desk_clear(sl_ctx_t *ctx, const sl_desk_rect_t *r) {
    int64_t x0 = r->x < 0 ? 0 : r->x, y0 = r->y < 0 ? 0 : r->y;
    int64_t x1 = (int64_t)r->x + r->w, y1 = (int64_t)r->y + r->h;
    if (x1 > (int64_t)ctx->fb.width) x1 = ctx->fb.width;
    if (y1 > (int64_t)ctx->fb.height) y1 = ctx->fb.height;
    if (x1 <= x0 || y1 <= y0 || !ctx->bg_frame || !ctx->desk_frame) return;
    size_t off = (size_t)x0 * ctx->bytespp, bytes = (size_t)(x1 - x0) * ctx->bytespp;
    for (int64_t y = y0; y < y1; y++) {
        memcpy(ctx->desk_frame + (size_t)y * ctx->bg_frame_stride + off,
               ctx->bg_frame + (size_t)y * ctx->bg_frame_stride + off, bytes);
    }
    sl_dirty_add(ctx, (uint32_t)x0, (uint32_t)y0, (uint32_t)(x1 - x0), (uint32_t)(y1 - y0));
}

// How big a widget of PeOS is. The clock has no card: as wide as its
// longest line, the hours or the day's name in this language.
void sl_desk_widget_size(int kind, uint32_t *w, uint32_t *h) {
    *w = *h = 0u;
    if (g_desk.ready != 1u) return;
    switch (kind) {
    case SL_DW_CLOCK: {
        uint32_t most = sl_text_width(g_desk.digits, "00");
        for (int d = 0; d < 7; d++) {
            uint32_t dw = sl_text_width(g_desk.day, sl_desk_day(d));
            if (dw > most) most = dw;
        }
        *w = most + 8u < SL_DESK_CLOCK_W ? most + 8u : SL_DESK_CLOCK_W;
        *h = 356u;
        return;
    }
    case SL_DW_CAL: *w = SL_DESK_CAL_W; *h = SL_DESK_CAL_CARD_MAX_H; return;
    case SL_DW_VOL: *w = SL_DESK_VOL_W; *h = SL_DESK_VOL_H; return;
    case SL_DW_CPU: *w = SL_DESK_CPU_S; *h = SL_DESK_CPU_S; return;
    case SL_DW_NET: *w = SL_DESK_NET_W; *h = SL_DESK_NET_H; return;
    default: return;
    }
}

// The desktop as it comes, before anyone changes it (tavola Desktop): the
// calendar under the clock, or beside it if the screen is not tall enough
// (six weeks at most); the volume and the processor in a column 60 px right
// of the clock, the network right of the calendar, or, with the calendar
// beside the clock, the column right of the calendar and the network under it.
uint32_t sl_desk_widgets_default(const sl_ctx_t *ctx, sl_wg_item_t *items) {
    static const char *const k_ids[SL_DW_COUNT] = { SL_WG_PEOS "clock", SL_WG_PEOS "calendar", SL_WG_PEOS "volume",
                                                    SL_WG_PEOS "cpu", SL_WG_PEOS "network" };
    const int32_t left = (int32_t)SL_DESK_LEFT, clock_w = (int32_t)SL_DESK_CLOCK_W, cal_w = (int32_t)SL_DESK_CAL_W;
    uint8_t tall = ctx->fb.height >= 824u;
    int32_t cal_x = tall ? left : left + clock_w + (int32_t)SL_DESK_CAL_GAP;
    int32_t col = tall ? left + clock_w + 60 : cal_x + cal_w + 30;
    uint32_t w, h;
    sl_desk_widget_size(SL_DW_CLOCK, &w, &h);
    const int32_t at[SL_DW_COUNT][2] = {
        { left + clock_w - (int32_t)w, (int32_t)SL_DESK_CLOCK_TOP },
        { cal_x, tall ? 484 : 72 },
        { col, 84 },
        { col, 394 },
        { tall ? left + cal_w + 198 : cal_x, tall ? 600 : 430 },
    };
    for (uint32_t i = 0u; i < SL_DW_COUNT; i++) {
        memset(&items[i], 0, sizeof(items[i]));
        snprintf(items[i].id, sizeof(items[i].id), "%s", k_ids[i]);
        items[i].inst = i + 1u;
        items[i].size = SL_WG_MEDIUM;
        items[i].x = at[i][0];
        items[i].y = at[i][1];
    }
    return SL_DW_COUNT;
}

// Where widgets may be: right of the dock, under the bar, with the room of
// their shadows at the screen's edges.
void sl_desk_widget_room(const sl_ctx_t *ctx, sl_wg_rect_t *r) {
    int32_t x = (int32_t)SL_DESK_LEFT, y = (int32_t)SL_DESK_BAR_H + 20;
    int32_t w = (int32_t)ctx->fb.width - SL_DESK_SHADOW - x, h = (int32_t)ctx->fb.height - SL_DESK_SHADOW - y;
    *r = (sl_wg_rect_t){ x, y, w > 0 ? (uint32_t)w : 0u, h > 0 ? (uint32_t)h : 0u };
}

static void sl_desk_layout(sl_ctx_t *ctx) {
    g_desk.bar_r = (sl_desk_rect_t){ 0, 0, ctx->fb.width, SL_DESK_BAR_H };
    sl_widgets_place(ctx);
    if (g_desk.hot >= (int32_t)g_sl_wg_n) g_desk.hot = -1;
    if (g_desk.pressed >= (int32_t)g_sl_wg_n) g_desk.pressed = -1;
    g_desk.shown_volume = g_desk.shown_cpu = -2;
    g_desk.shown_net = 0xFFFFFFFFu;
    g_desk.dark_bar = sl_desk_luma(ctx, &g_desk.bar_r) < 128u;
    for (uint32_t i = 0u; i < g_sl_wg_n; i++)
        g_desk.dark[i] = g_sl_wg[i].at.w && sl_desk_luma(ctx, &g_sl_wg[i].at) < 128u;
}

// ------------------------------------------------------------------ regions

static void sl_desk_colors(uint8_t dark, uint8_t ink[3], uint8_t muted[3]) {
    static const uint8_t light_ink[3] = { 0xEA, 0xF4, 0xFF }, light_muted[3] = { 0xB8, 0xC6, 0xE0 };
    static const uint8_t day_ink[3] = { 0x1A, 0x1D, 0x26 }, day_muted[3] = { 0x5A, 0x60, 0x6E };
    memcpy(ink, dark ? light_ink : day_ink, 3);
    memcpy(muted, dark ? light_muted : day_muted, 3);
}

static int32_t sl_desk_mask(const sl_ctx_t *ctx, sl_target_t *t, const slsk_entry_t *m, int32_t x, int32_t cy,
                            const uint8_t c[3]) {
    sl_blit_mask(t, sl_skin_data(&ctx->skin, m), m->width, m->height, m->width, x, cy - (int32_t)m->height / 2,
                 c[0], c[1], c[2], 255u);
    return x + (int32_t)m->width;
}

static int32_t g_desk_bar_left;

int32_t sl_desk_bar_left(void) {
    return g_desk_bar_left;
}

static uint32_t g_desk_time_x;   // the time's left edge in the bar (0: not drawn)

uint32_t sl_desk_time_x(void) {
    return g_desk_time_x;
}

static void sl_desk_draw_bar(sl_ctx_t *ctx, const struct tm *now) {
    sl_desk_clear(ctx, &g_desk.bar_r);
    sl_target_t t = sl_desk_target(ctx, &g_desk.bar_r);
    uint8_t ink[3], muted[3];
    const slsk_entry_t *tb = g_desk.topbar;
    if (tb) {   // the skin's bar over the wallpaper; its text as the mode (a light bar by day)
        sl_blit_sprite(&t, tb, sl_skin_data(&ctx->skin, tb), g_desk.bar_r.x - tb->pad_l, g_desk.bar_r.y - tb->pad_t,
                       g_desk.bar_r.w + tb->pad_l + tb->pad_r, g_desk.bar_r.h + tb->pad_t + tb->pad_b);
        sl_desk_colors(sl_ui_runtime_night(), ink, muted);
    } else {
        sl_desk_colors(g_desk.dark_bar, ink, muted);
    }
    sl_skin_ink("bar-ink", ink);   // the skin's, if it says (phase 17)
    sl_skin_ink("bar-muted", muted);
    int32_t cy = (int32_t)SL_DESK_BAR_H / 2;
    int32_t text_base = cy + 5;

    // Left: the PeOS logo, STARLIGHT, the app in front. Right of the dock when
    // the dock reaches up into the bar.
    int32_t x = ctx->fb.height < 800u ? (int32_t)SL_DESK_LEFT : 40;
    x = sl_desk_mask(ctx, &t, g_desk.logo, x, cy, ink) + 14;
    x = sl_text_draw_ex(&t, g_desk.bar_bold, x, text_base, "STARLIGHT", ink[0], ink[1], ink[2], g_desk.bar_caps, g_desk.bar_track) + 14;
    const char *title = sl_widgets_editing() ? sl_tr("wg.edit") : g_desk.focus_title;   // the windows are away meanwhile
    if (title[0]) sl_text_draw_ex(&t, g_desk.bar, x, text_base, title, muted[0], muted[1], muted[2], g_desk.bar_caps, g_desk.bar_track);

    // Right, from the edge leftwards: the time, the volume, the address.
    char clock[8], vol[8], ip[20];
    snprintf(clock, sizeof(clock), "%02d:%02d", now->tm_hour, now->tm_min);
    int32_t r = (int32_t)ctx->fb.width - 40;
    r -= (int32_t)sl_text_width_ex(g_desk.bar_bold, clock, g_desk.bar_caps, g_desk.bar_track);
    sl_text_draw_ex(&t, g_desk.bar_bold, r, text_base, clock, ink[0], ink[1], ink[2], g_desk.bar_caps, g_desk.bar_track);
    g_desk_time_x = r > 0 ? (uint32_t)r : 0u;
    uint8_t addr[4] = { 0, 0, 0, 0 }, has_ip = 0u;
    int32_t volume = -1;
    uint32_t version = 0u;
    (void)sl_desk_feed(addr, &has_ip, &volume, &version);
    int32_t battery = g_feed.battery;   // a word: read whole
    uint32_t bflags = g_feed.battery_flags;
    if (battery >= 0) {   // a laptop: the battery left of the time
        char pct[8];
        snprintf(pct, sizeof(pct), "%d%%", (int)battery);
        r -= 22 + (int32_t)sl_text_width_ex(g_desk.bar, pct, g_desk.bar_caps, g_desk.bar_track);
        sl_text_draw_ex(&t, g_desk.bar, r, text_base, pct, ink[0], ink[1], ink[2], g_desk.bar_caps, g_desk.bar_track);
        // the charger's icon whenever it is plugged in (a full battery, or one
        // the Mac holds near full, is not charging: 2026-11-16, the MacBook at
        // 97% with the charger showed the plain icon); neon while charging
        const slsk_entry_t *icon = (bflags & (PEOS_BATTERY_AC | PEOS_BATTERY_CHARGING))
                                       ? g_desk.battery_charge
                                       : g_desk.battery[(battery + 12) / 25 > 4 ? 4 : (battery + 12) / 25];
        if (icon) {
            r -= 6 + (int32_t)icon->width;
            const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
            static const uint8_t low[3] = { 0xE5, 0x48, 0x4D };
            uint8_t c[3] = { ink[0], ink[1], ink[2] };
            if (bflags & PEOS_BATTERY_CHARGING) c[0] = n->r, c[1] = n->g, c[2] = n->b;
            else if (battery <= 10 && !(bflags & PEOS_BATTERY_AC)) memcpy(c, low, 3);
            (void)sl_desk_mask(ctx, &t, icon, r, cy, c);
        }
        static uint8_t said;   // once, for the log (make test-laptop)
        if (!said) {
            said = 1u;
            char line[64];
            snprintf(line, sizeof(line), "starlight: battery shown, %d%%%s\n", (int)battery,
                     (bflags & PEOS_BATTERY_CHARGING) ? " charging" : (bflags & PEOS_BATTERY_AC) ? " on the charger" : "");
            peos_puts(line);
        }
    }
    g_desk.vol_x1 = 0;
    if (volume >= 0) {
        snprintf(vol, sizeof(vol), "%d", (int)volume);
        g_desk.vol_x1 = r - 22;
        r -= 22 + (int32_t)sl_text_width_ex(g_desk.bar, vol, g_desk.bar_caps, g_desk.bar_track);
        sl_text_draw_ex(&t, g_desk.bar, r, text_base, vol, ink[0], ink[1], ink[2], g_desk.bar_caps, g_desk.bar_track);
        r -= 8 + (int32_t)g_desk.volume->width;
        (void)sl_desk_mask(ctx, &t, g_desk.volume, r, cy, ink);
        g_desk.vol_x0 = r;
    }
    // One symbol, the card in use (design: "La rete nella barra in alto"):
    // the cable or the Wi-Fi with the address; grey while one asks for an
    // address; none: the card there is (the Wi-Fi if any) crossed out.
    uint8_t media = g_feed.media, asking = g_feed.asking, have_wifi = g_feed.have_wifi;
    const slsk_entry_t *net_icon;
    if (has_ip) {
        snprintf(ip, sizeof(ip), "%u.%u.%u.%u", addr[0], addr[1], addr[2], addr[3]);
        net_icon = media == 1u ? g_desk.cable : g_desk.wifi;
    } else if (asking) {
        snprintf(ip, sizeof(ip), "%s", sl_tr("desk.asking"));
        net_icon = media == 2u ? g_desk.wifi : g_desk.cable;
    } else {
        snprintf(ip, sizeof(ip), "%s", sl_tr("desk.offline"));
        net_icon = have_wifi || !g_desk.cable_off ? g_desk.wifi_off : g_desk.cable_off;
    }
    if (!net_icon) net_icon = g_desk.wifi;   // a skin of before
    // the design's grey: #5A606E by day, #9FB4D8 at night
    uint8_t grey[3] = { muted[0], muted[1], muted[2] };
    if (g_desk.dark_bar) grey[0] = 0x9F, grey[1] = 0xB4, grey[2] = 0xD8;
    const uint8_t *net_ink = has_ip ? ink : grey;
    r -= 22 + (int32_t)sl_text_width_ex(g_desk.bar, ip, g_desk.bar_caps, g_desk.bar_track);
    sl_text_draw_ex(&t, g_desk.bar, r, text_base, ip, net_ink[0], net_ink[1], net_ink[2], g_desk.bar_caps, g_desk.bar_track);
    r -= 8 + (int32_t)net_icon->width;
    (void)sl_desk_mask(ctx, &t, net_icon, r, cy, net_ink);
    // What plays (design/orfeus): a pill left of the network; a click opens the mini player.
    g_desk.music_version = sl_music_version();
    int32_t left = sl_music_draw_pill(ctx, &t, r - 22, cy, g_desk.dark_bar);
    g_desk_bar_left = left < r - 22 ? left : r;
}

// Digits stacked: hours over minutes, right-aligned; then day and date.
static void sl_desk_draw_clock(const sl_ctx_t *ctx, const struct tm *now, const sl_desk_rect_t *rect, int state, uint8_t dark,
                               const sl_desk_rect_t *clip) {
    sl_target_t t = sl_desk_target(ctx, clip);
    uint8_t ink[3], muted[3];
    sl_desk_colors(dark, ink, muted);
    sl_skin_ink("clock-ink", ink);
    sl_skin_ink("clock-muted", muted);
    int32_t right = rect->x + (int32_t)rect->w;
    char hh[4], mm[4], date[8];
    snprintf(hh, sizeof(hh), "%02d", now->tm_hour);
    snprintf(mm, sizeof(mm), "%02d", now->tm_min);
    snprintf(date, sizeof(date), "%02d/%02d", now->tm_mday, now->tm_mon + 1);
    int32_t base = rect->y + 110;
    sl_text_draw(&t, g_desk.digits, right - (int32_t)sl_text_width(g_desk.digits, hh), base, hh, ink[0], ink[1], ink[2]);
    base += 122;
    sl_text_draw(&t, g_desk.digits, right - (int32_t)sl_text_width(g_desk.digits, mm), base, mm, ink[0], ink[1], ink[2]);
    const char *day = sl_desk_day(now->tm_wday);
    base += 68;
    if (state) {   // under the mouse: the day in the accent
        const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
        sl_text_draw(&t, g_desk.day, right - (int32_t)sl_text_width(g_desk.day, day), base, day, n->r, n->g, n->b);
    } else {
        sl_text_draw(&t, g_desk.day, right - (int32_t)sl_text_width(g_desk.day, day), base, day, ink[0], ink[1], ink[2]);
    }
    base += 46;
    sl_text_draw(&t, g_desk.date, right - (int32_t)sl_text_width(g_desk.date, date), base, date, muted[0], muted[1],
                 muted[2]);
}

static void sl_desk_surface(sl_ctx_t *ctx, sl_target_t *t, const sl_surf_style_t *st, int32_t x, int32_t y, uint32_t w,
                            uint32_t h, uint32_t r) {
    const sl_surf_t *s = sl_surf_get(st, w, h, r);
    if (!s) return;
    slsk_entry_t e;
    memset(&e, 0, sizeof(e));
    e.kind = SLSK_KIND_PREMUL;
    e.width = (uint16_t)s->w;
    e.height = (uint16_t)s->h;
    (void)ctx;
    sl_blit_sprite(t, &e, s->px, x - (int32_t)s->pad_l, y - (int32_t)s->pad_t, s->w, s->h);
}

enum { SL_DESK_REST = 0, SL_DESK_HOT = 1, SL_DESK_DOWN = 2 };

// A widget's look by its state: under the mouse it rises (raised ones) or
// lights up in the accent (night ones); held down it sinks.
// The night cards' black shadow fades with the theme's shadow_dark: a
// transparent one takes every shadow away (docs/skin-colors-plan.md).
static uint8_t sl_desk_shade(uint8_t a) {
    const sl_ui_color_t *dk = sl_ui_runtime_color(SL_UI_COLOR_SHADOW_DARK);
    return (uint8_t)(((uint32_t)a * dk->a + 127u) / 255u);
}

static sl_surf_style_t sl_desk_night_card_style(int state) {
    if (state == SL_DESK_DOWN) {
        sl_surf_style_t st = { 0x0D, 0x11, 0x1E, 1, { { 2, 2, 6, 0, 0x00, 0x00, 0x00, sl_desk_shade(90) } } };
        sl_skin_style("desk-night-card-down", &st);
        return st;
    }
    if (state) {
        const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
        sl_surf_style_t st = { 0x11, 0x16, 0x26, 2,
                               { { 0, 0, 14, 0, n->r, n->g, n->b, 120 },
                                 { 8, 8, 20, 0, 0x00, 0x00, 0x00, sl_desk_shade(120) } } };
        sl_skin_style("desk-night-card-hi", &st);
        return st;
    }
    sl_surf_style_t st = { 0x11, 0x16, 0x26, 1, { { 6, 6, 18, 0, 0x00, 0x00, 0x00, sl_desk_shade(110) } } };
    sl_skin_style("desk-night-card", &st);
    return st;
}

static int sl_desk_days_in(int month, int year) {
    static const int d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month == 1 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) return 29;
    return d[month];
}

// How the month of now lies on the calendar: the blanks before the 1st
// (weeks from Monday), its days, and so how tall the card is.
#define SL_DESK_CAL_ROW 32u
static uint32_t sl_desk_cal_card_h(const struct tm *now, int *lead, int *days) {
    int first_wday = (now->tm_wday - (now->tm_mday - 1) % 7 + 7) % 7;   // weekday of the 1st, 0 = Sunday
    *lead = (first_wday + 6) % 7;
    *days = sl_desk_days_in(now->tm_mon, now->tm_year + 1900);
    return 24u + 30u + 14u + (uint32_t)((*lead + *days + 6) / 7 + 1) * SL_DESK_CAL_ROW - 12u + 26u;
}

// The month on a night card, weeks from Monday, today in neon.
static void sl_desk_draw_calendar(sl_ctx_t *ctx, const struct tm *now, const sl_desk_rect_t *rect, int state,
                                  const sl_desk_rect_t *clip) {
    sl_target_t t = sl_desk_target(ctx, clip);
    int month = now->tm_mon, lead, days;
    const uint32_t row = SL_DESK_CAL_ROW, h = sl_desk_cal_card_h(now, &lead, &days);
    int32_t x0 = rect->x, y0 = rect->y;
    g_desk.cal_h = h;
    sl_surf_style_t card = sl_desk_night_card_style(state);
    sl_desk_surface(ctx, &t, &card, x0, y0, SL_DESK_CAL_W, h, 34u);

    uint8_t text[3] = { 0xE8, 0xF4, 0xFF }, head[3] = { 0x9F, 0xB4, 0xD8 };
    sl_skin_ink("desk-card-ink", text);   // the night cards' texts: the skin's, if it says
    sl_skin_ink("desk-card-muted", head);
    const char *title = sl_desk_month(month);
    int32_t base = y0 + 24 + 22;
    sl_text_draw(&t, g_desk.cal_title, x0 + ((int32_t)SL_DESK_CAL_W - (int32_t)sl_text_width(g_desk.cal_title, title)) / 2,
                 base, title, text[0], text[1], text[2]);
    int32_t gx = x0 + 22, cw = ((int32_t)SL_DESK_CAL_W - 44) / 7;
    base += 14 + 26;
    for (int c = 0; c < 7; c++) {
        int32_t cx = gx + c * cw + cw / 2;
        sl_text_draw(&t, g_desk.cal, cx - (int32_t)sl_text_width(g_desk.cal, sl_tr(k_week[c])) / 2, base, sl_tr(k_week[c]), head[0],
                     head[1], head[2]);
    }
    const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    sl_surf_style_t today = { n->r, n->g, n->b, 1, { { 0, 0, 10, 0, n->r, n->g, n->b, 160 } } };
    sl_skin_style("desk-today", &today);
    for (int d = 1; d <= days; d++) {
        int cell = lead + d - 1;
        int32_t cx = gx + (cell % 7) * cw + cw / 2;
        int32_t b = base + (int32_t)row * (1 + cell / 7);
        char num[4];
        snprintf(num, sizeof(num), "%d", d);
        int32_t tw = (int32_t)sl_text_width(d == now->tm_mday ? g_desk.cal_bold : g_desk.cal, num);
        if (d == now->tm_mday) {
            sl_desk_surface(ctx, &t, &today, cx - 15, b - 21, 30u, 30u, 15u);
            sl_text_draw(&t, g_desk.cal_bold, cx - tw / 2, b, num, 0x11, 0x16, 0x26);
        } else {
            sl_text_draw(&t, g_desk.cal, cx - tw / 2, b, num, text[0], text[1], text[2]);
        }
    }
}

// ------------------------------------------------------------------ widgets

// A widget's area with its shadow: what is cleared and redrawn.
static sl_desk_rect_t sl_desk_widget_area_reach(const sl_desk_rect_t *r, uint32_t reach) {
    sl_desk_rect_t a = { r->x - (int32_t)reach, r->y - (int32_t)reach, r->w + 2u * reach, r->h + 2u * reach };
    // The top bar is not the widgets': its text stays. One row apart from it,
    // or the damage of both (the volume's number is in the bar) would merge
    // into one band as wide as the screen.
    int32_t top = (int32_t)SL_DESK_BAR_H + 1;
    if (a.y < top) {
        a.h -= (uint32_t)(top - a.y);
        a.y = top;
    }
    return a;
}

// Whatever the widget's state: a state that changes, or a neighbour's shadow.
static sl_desk_rect_t sl_desk_widget_area(const sl_desk_rect_t *r) {
    return sl_desk_widget_area_reach(r, SL_DESK_SHADOW_REACH);
}

// The reach of widget i's shadows as it is now (sl_desk_raised_style,
// sl_desk_night_style): only its value changed, so that is where its old
// shadow was too. Pressed (a volume being dragged) it is nearly flat.
static sl_desk_rect_t sl_desk_widget_area_now(const sl_desk_rect_t *r, int i) {
    uint32_t reach = g_desk.pressed == i ? 14u : g_desk.hot == i ? (uint32_t)SL_DESK_SHADOW_REACH : 38u;
    return sl_desk_widget_area_reach(r, reach);
}

// The theme's raised (day pearl, night navy) or night surface.
static sl_surf_style_t sl_desk_raised_style(int state) {
    const sl_ui_color_t *bg = sl_ui_runtime_color(SL_UI_COLOR_BG_CANVAS);
    const sl_ui_color_t *dk = sl_ui_runtime_color(SL_UI_COLOR_SHADOW_DARK);
    const sl_ui_color_t *lt = sl_ui_runtime_color(SL_UI_COLOR_SHADOW_LIGHT);
    int8_t d = 9, blur = 20;
    if (state == SL_DESK_DOWN) d = 3, blur = 8;          // sunk, nearly flat
    else if (state) d = 12, blur = 26;       // a little higher
    sl_surf_style_t st = { bg->r, bg->g, bg->b, 2,
                           { { d, d, (uint8_t)blur, 0, dk->r, dk->g, dk->b, dk->a },
                             { (int8_t)-d, (int8_t)-d, (uint8_t)blur, 0, lt->r, lt->g, lt->b, lt->a } } };
    // without shadows the pearl card would vanish into the desktop: its outline
    const sl_ui_color_t *o = sl_ui_runtime_color(SL_UI_COLOR_OUTLINE);
    uint8_t a = sl_ui_outline_alpha(o, dk, lt);
    if (a) st.shadows[st.shadow_count++] = (sl_surf_shadow_t){ 0, 0, 0, SL_SURF_OUTLINE, o->r, o->g, o->b, a };
    sl_skin_style(state == SL_DESK_DOWN ? "desk-raised-down" : state ? "desk-raised-hi" : "desk-raised", &st);
    return st;
}

static sl_surf_style_t sl_desk_night_style(int state) {
    if (state) return sl_desk_night_card_style(state);
    const sl_ui_color_t *dk = sl_ui_runtime_color(SL_UI_COLOR_SHADOW_DARK);
    const sl_ui_color_t *lt = sl_ui_runtime_color(SL_UI_COLOR_SHADOW_LIGHT);
    sl_surf_style_t st = { 0x11, 0x16, 0x26, 2,
                           { { 9, 9, 20, 0, dk->r, dk->g, dk->b, dk->a }, { -6, -6, 16, 0, lt->r, lt->g, lt->b, lt->a } } };
    sl_skin_style("desk-night", &st);
    return st;
}

// What the widgets need of libm, which Starlight does not have: precise to
// far less than a pixel at their sizes.
static inline float sl_desk_sqrtf(float v) {
    float r;
    __asm__("sqrtss %1, %0" : "=x"(r) : "x"(v));
    return r;
}

static float sl_desk_sinf(float x) {
    const float PI = 3.14159265f;
    while (x > PI) x -= 2.0f * PI;
    while (x < -PI) x += 2.0f * PI;
    if (x > PI / 2.0f) x = PI - x;           // sin(x) = sin(pi - x)
    else if (x < -PI / 2.0f) x = -PI - x;
    float x2 = x * x;
    return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f)));
}

static float sl_desk_atan2f(float y, float x) {
    const float PI = 3.14159265f;
    float ax = fabsf(x), ay = fabsf(y);
    if (ax == 0.0f && ay == 0.0f) return 0.0f;
    float z = ax > ay ? ay / ax : ax / ay;
    float a = z * (PI / 4.0f) + 0.273f * z * (1.0f - z);   // atan(z) on [0, 1]
    if (ay > ax) a = PI / 2.0f - a;
    if (x < 0.0f) a = PI - a;
    return y < 0.0f ? -a : a;
}

static inline float sl_desk_clampf(float v) {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

// The region being repainted: the widgets' own pixels stay inside it.
static sl_desk_rect_t g_desk_clip;

// Blend colour c with coverage a (0..1) over the desk layer at x,y.
static inline void sl_desk_put(sl_ctx_t *ctx, int32_t x, int32_t y, const uint8_t c[3], float a) {
    if (a <= 0.0f || x < 0 || y < 0 || (uint32_t)x >= ctx->fb.width || (uint32_t)y >= ctx->fb.height) return;
    if (x < g_desk_clip.x || y < g_desk_clip.y || x >= g_desk_clip.x + (int32_t)g_desk_clip.w ||
        y >= g_desk_clip.y + (int32_t)g_desk_clip.h) return;
    uint8_t *p = g_dst.px + (size_t)y * g_dst.stride + (size_t)x * ctx->bytespp;
    uint32_t k = (uint32_t)(a * 256.0f + 0.5f);
    if (k > 256u) k = 256u;
    p[0] = (uint8_t)((p[0] * (256u - k) + c[2] * k) >> 8);
    p[1] = (uint8_t)((p[1] * (256u - k) + c[1] * k) >> 8);
    p[2] = (uint8_t)((p[2] * (256u - k) + c[0] * k) >> 8);
}

static void sl_desk_text_centered(sl_target_t *t, const slsk_font_t *f, int32_t cx, int32_t base, const char *s,
                                  const uint8_t c[3]) {
    sl_text_draw(t, f, cx - (int32_t)sl_text_width(f, s) / 2, base, s, c[0], c[1], c[2]);
}

// Blend colour c with 8-bit coverage k over the desk layer at x,y.
static inline void sl_desk_put8(sl_ctx_t *ctx, int32_t x, int32_t y, const uint8_t c[3], uint32_t k) {
    if (k == 0u) return;
    if (x < g_desk_clip.x || y < g_desk_clip.y || x >= g_desk_clip.x + (int32_t)g_desk_clip.w ||
        y >= g_desk_clip.y + (int32_t)g_desk_clip.h) return;
    if (x < 0 || y < 0 || (uint32_t)x >= ctx->fb.width || (uint32_t)y >= ctx->fb.height) return;
    uint8_t *p = g_dst.px + (size_t)y * g_dst.stride + (size_t)x * ctx->bytespp;
    k += k >> 7;   // 0..256
    p[0] = (uint8_t)((p[0] * (256u - k) + c[2] * k) >> 8);
    p[1] = (uint8_t)((p[1] * (256u - k) + c[1] * k) >> 8);
    p[2] = (uint8_t)((p[2] * (256u - k) + c[0] * k) >> 8);
}

// The widgets' shapes, worked out once: the inner capsule's coverage, and
// the CPU ring's coverage and the angle of each of its pixels.
#define SL_DESK_CAP_W 84   // the masks of this size are made once (not from the skin)
#define SL_DESK_CAP_H 240   // the masks of this size are made once (not from the skin)
#define SL_DESK_RING 88   // the masks of this size are made once (not from the skin)
static uint8_t g_cap_mask[SL_DESK_CAP_H][SL_DESK_CAP_W];
static uint8_t g_ring_mask[SL_DESK_RING][SL_DESK_RING];
static uint16_t g_ring_angle[SL_DESK_RING][SL_DESK_RING];   // 0..65535 for 0..2pi, clockwise from the top
static uint8_t g_shapes_ready;

static void sl_desk_shapes(void) {
    if (g_shapes_ready) return;
    g_shapes_ready = 1u;
    const float R = (float)SL_DESK_CAP_W / 2.0f;
    for (int32_t y = 0; y < SL_DESK_CAP_H; y++) {
        for (int32_t x = 0; x < SL_DESK_CAP_W; x++) {
            float px = (float)x + 0.5f, py = (float)y + 0.5f;
            float sy = py < R ? R : (py > (float)SL_DESK_CAP_H - R ? (float)SL_DESK_CAP_H - R : py);
            float d = sl_desk_sqrtf((px - R) * (px - R) + (py - sy) * (py - sy)) - R;
            g_cap_mask[y][x] = (uint8_t)(sl_desk_clampf(0.5f - d) * 255.0f + 0.5f);
        }
    }
    const float C = (float)SL_DESK_RING / 2.0f, RR = 36.0f, half = 3.5f, PI2 = 6.2831853f;
    for (int32_t y = 0; y < SL_DESK_RING; y++) {
        for (int32_t x = 0; x < SL_DESK_RING; x++) {
            float dx = (float)x + 0.5f - C, dy = (float)y + 0.5f - C;
            float dist = sl_desk_sqrtf(dx * dx + dy * dy);
            g_ring_mask[y][x] = (uint8_t)(sl_desk_clampf(half - fabsf(dist - RR) + 0.5f) * 255.0f + 0.5f);
            float ang = sl_desk_atan2f(dx, -dy);
            if (ang < 0.0f) ang += PI2;
            g_ring_angle[y][x] = (uint16_t)(ang / PI2 * 65535.0f);
        }
    }
}

// The volume: a raised capsule holding a night one, filled from the bottom
// by water up to the level (water.h: it moves when the level does, then is
// flat), the value in neon (tavola Desktop).
static void sl_desk_draw_volume(sl_ctx_t *ctx, int32_t volume, const sl_desk_rect_t *r, int state,
                                const sl_desk_rect_t *clip) {
    sl_desk_shapes();
    sl_target_t t = sl_desk_target(ctx, clip);
    sl_surf_style_t raised = sl_desk_raised_style(state);
    sl_desk_surface(ctx, &t, &raised, r->x, r->y, r->w, r->h, r->w / 2u);

    // The night capsule, then the wave over it below its edge (smooth on
    // the edge row), both through the capsule's coverage.
    const int32_t ix = r->x + 14, iy = r->y + 15;
    static const uint8_t night[3] = { 0x11, 0x16, 0x26 }, wave[3] = { 0x1C, 0x24, 0x40 };
    for (int32_t x = 0; x < SL_DESK_CAP_W; x++) {
        float wy = (float)SL_DESK_CAP_H - (g_desk.water.ready ? sl_water_at(&g_desk.water, (float)x + 0.5f) : 0.0f);
        if (wy < 0.0f) wy = 0.0f;
        if (wy > (float)SL_DESK_CAP_H) wy = (float)SL_DESK_CAP_H;
        int32_t edge = (int32_t)wy;
        uint32_t frac = (uint32_t)((wy - (float)(int32_t)wy) * 255.0f);   // the edge row's share of night
        for (int32_t y = 0; y < SL_DESK_CAP_H; y++) {
            uint32_t k = g_cap_mask[y][x];
            if (!k) continue;
            sl_desk_put8(ctx, ix + x, iy + y, night, k);
            if (y > edge) sl_desk_put8(ctx, ix + x, iy + y, wave, k);
            else if (y == edge) sl_desk_put8(ctx, ix + x, iy + y, wave, k * (255u - frac) / 255u);
        }
    }
    const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    uint8_t neon[3] = { n->r, n->g, n->b };
    char val[8];
    if (volume >= 0) snprintf(val, sizeof(val), "%d%%", (int)volume);
    else snprintf(val, sizeof(val), "--");
    int32_t cx = r->x + (int32_t)r->w / 2, base = iy + SL_DESK_CAP_H - 36;
    sl_desk_text_centered(&t, g_desk.w_value, cx, base, val, neon);
    sl_desk_text_centered(&t, g_desk.w_label, cx, base - 28, sl_tr("desk.volume"), neon);
}

// A round end of the arc: an anti-aliased disc of radius 3.5 at cx,cy.
static void sl_desk_cap(sl_ctx_t *ctx, int32_t ox, int32_t oy, float cx, float cy, const uint8_t c[3]) {
    for (int32_t y = (int32_t)(cy - 5.0f); y <= (int32_t)(cy + 5.0f); y++) {
        for (int32_t x = (int32_t)(cx - 5.0f); x <= (int32_t)(cx + 5.0f); x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
            float cov = sl_desk_clampf(3.5f - sl_desk_sqrtf(dx * dx + dy * dy) + 0.5f);
            if (cov > 0.0f) sl_desk_put(ctx, ox + x, oy + y, c, cov);
        }
    }
}

// The CPU: a ring on a raised square, the load as a neon arc from the top.
static void sl_desk_draw_cpu(sl_ctx_t *ctx, int32_t cpu, const sl_desk_rect_t *r, int state, const sl_desk_rect_t *clip) {
    sl_desk_shapes();
    sl_target_t t = sl_desk_target(ctx, clip);
    sl_surf_style_t raised = sl_desk_raised_style(state);
    sl_desk_surface(ctx, &t, &raised, r->x, r->y, r->w, r->h, 30u);

    const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    const sl_ui_color_t *lt = sl_ui_runtime_color(SL_UI_COLOR_SHADOW_LIGHT);
    uint8_t neon[3] = { n->r, n->g, n->b };
    uint8_t track[3] = { (uint8_t)((lt->r * 3u + 0xE3u) / 4u), (uint8_t)((lt->g * 3u + 0xE6u) / 4u),
                         (uint8_t)((lt->b * 3u + 0xECu) / 4u) };   // #F4F5F8 by day
    uint32_t end = cpu <= 0 ? 0u : (uint32_t)cpu * 65535u / 100u;
    int32_t ox = r->x + 12, oy = r->y + 12;
    for (int32_t y = 0; y < SL_DESK_RING; y++) {
        for (int32_t x = 0; x < SL_DESK_RING; x++) {
            uint32_t k = g_ring_mask[y][x];
            if (!k) continue;
            sl_desk_put8(ctx, ox + x, oy + y, track, k);
            if (g_ring_angle[y][x] < end) sl_desk_put8(ctx, ox + x, oy + y, neon, k);
        }
    }
    if (end) {   // round ends, as stroke-linecap round
        const float C = (float)SL_DESK_RING / 2.0f, a = (float)end / 65535.0f * 6.2831853f;
        sl_desk_cap(ctx, ox, oy, C, C - 36.0f, neon);
        sl_desk_cap(ctx, ox, oy, C + 36.0f * sl_desk_sinf(a), C - 36.0f * sl_desk_sinf(a + 1.5707963f), neon);
    }
    const sl_ui_color_t *ink = sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY);
    const sl_ui_color_t *mu = sl_ui_runtime_color(SL_UI_COLOR_TEXT_SECONDARY);
    uint8_t ic[3] = { ink->r, ink->g, ink->b }, mc[3] = { mu->r, mu->g, mu->b };
    char val[8];
    if (cpu >= 0) snprintf(val, sizeof(val), "%d%%", (int)cpu);
    else snprintf(val, sizeof(val), "--");
    sl_desk_text_centered(&t, g_desk.mono, ox + 44, oy + 47, val, ic);
    sl_desk_text_centered(&t, g_desk.mono_small, ox + 44, oy + 62, "CPU", mc);
}

// "6,9 MB/s": one decimal under ten, comma as the decimal point.
static void sl_desk_rate(char *out, size_t cap, const char *arrow, uint64_t bps) {
    static const char *const unit[] = { "B/s", "KB/s", "MB/s", "GB/s" };
    uint64_t v10 = bps * 10u;
    int u = 0;
    while (v10 >= 10240u && u < 3) {
        v10 /= 1024u;
        u++;
    }
    if (v10 < 100u && u > 0) snprintf(out, cap, "%s %u,%u %s", arrow, (unsigned)(v10 / 10u), (unsigned)(v10 % 10u), unit[u]);
    else snprintf(out, cap, "%s %u %s", arrow, (unsigned)(v10 / 10u), unit[u]);
}

// The network: a night card with netd's address, the traffic of the last
// polls as bars, and the rates now.
static void sl_desk_draw_net(sl_ctx_t *ctx, const sl_desk_widgets_feed_t *f, const sl_desk_rect_t *r, int state,
                             const sl_desk_rect_t *clip) {
    sl_target_t t = sl_desk_target(ctx, clip);
    sl_surf_style_t night = sl_desk_night_style(state);
    sl_desk_surface(ctx, &t, &night, r->x, r->y, r->w, r->h, 40u);

    const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    uint8_t head[3] = { 0x9F, 0xB4, 0xD8 }, text[3] = { 0xE8, 0xF4, 0xFF };
    sl_skin_ink("desk-card-ink", text);
    sl_skin_ink("desk-card-muted", head);
    int32_t x0 = r->x + 30, y0 = r->y + 24;
    const slsk_entry_t *g = g_desk.globe;
    sl_blit_mask(&t, sl_skin_data(&ctx->skin, g), g->width, g->height, g->width, x0, y0, n->r, n->g, n->b, 255u);
    char ip[20];
    if (f->has_ip) snprintf(ip, sizeof(ip), "%u.%u.%u.%u", f->ip[0], f->ip[1], f->ip[2], f->ip[3]);
    else snprintf(ip, sizeof(ip), "%s", sl_tr("desk.offline"));
    sl_text_draw(&t, g_desk.w_small, x0 + 56, y0 + 15, sl_tr("desk.network"), head[0], head[1], head[2]);
    sl_text_draw(&t, g_desk.w_value, x0 + 56, y0 + 40, ip, text[0], text[1], text[2]);

    // Bars: the busiest poll is full height; older ones dimmer.
    uint64_t peak = 1u;
    for (uint32_t i = 0; i < SL_DESK_NET_BARS; i++) if (f->hist[i] > peak) peak = f->hist[i];
    int32_t bottom = r->y + (int32_t)r->h - 24;
    for (uint32_t i = 0; i < SL_DESK_NET_BARS; i++) {
        uint32_t h = 6u + (uint32_t)((f->hist[i] * 34u) / peak);
        uint32_t k = i < 3u ? 110u + i * 40u : 255u;   // dimmer to the left
        sl_surf_style_t bar = { (uint8_t)((n->r * k + 0x11u * (255u - k)) / 255u),
                                (uint8_t)((n->g * k + 0x16u * (255u - k)) / 255u),
                                (uint8_t)((n->b * k + 0x26u * (255u - k)) / 255u), 0, { { 0 } } };
        sl_desk_surface(ctx, &t, &bar, x0 + (int32_t)(i * 11u), bottom - (int32_t)h, 6u, h, 3u);
    }
    char down[32], up[32];
    sl_desk_rate(down, sizeof(down), "\xE2\x86\x93", f->rx_rate);
    sl_desk_rate(up, sizeof(up), "\xE2\x86\x91", f->tx_rate);
    int32_t right = r->x + (int32_t)r->w - 30;
    sl_text_draw(&t, g_desk.w_label, right - (int32_t)sl_text_width(g_desk.w_label, down), bottom - 22, down,
                 text[0], text[1], text[2]);
    sl_text_draw(&t, g_desk.w_label, right - (int32_t)sl_text_width(g_desk.w_label, up), bottom, up,
                 text[0], text[1], text[2]);
}

static int sl_desk_overlap(const sl_desk_rect_t *a, const sl_desk_rect_t *b) {
    return a->w && b->w && a->x < b->x + (int32_t)b->w && b->x < a->x + (int32_t)a->w &&
           a->y < b->y + (int32_t)b->h && b->y < a->y + (int32_t)a->h;
}

// Where widget i is, as it looks: the calendar's card is as tall as its month.
static sl_desk_rect_t sl_desk_item_rect(uint32_t i, const struct tm *now) {
    sl_desk_rect_t r = g_sl_wg[i].at;
    int lead, days;
    if (r.w && sl_widgets_kind(&g_sl_wg[i]) == SL_DW_CAL) r.h = sl_desk_cal_card_h(now, &lead, &days);
    return r;
}

static void sl_desk_draw_one(sl_ctx_t *ctx, const sl_wg_item_t *it, const sl_desk_rect_t *r, int state, uint8_t dark,
                             const struct tm *now, const sl_desk_widgets_feed_t *f, const sl_desk_rect_t *clip) {
    switch (sl_widgets_kind(it)) {
    case SL_DW_CLOCK: sl_desk_draw_clock(ctx, now, r, state, dark, clip); break;
    case SL_DW_CAL: sl_desk_draw_calendar(ctx, now, r, state, clip); break;
    case SL_DW_VOL: sl_desk_draw_volume(ctx, f->volume, r, state, clip); break;
    case SL_DW_CPU: sl_desk_draw_cpu(ctx, f->cpu, r, state, clip); break;
    case SL_DW_NET: sl_desk_draw_net(ctx, f, r, state, clip); break;
    default: {   // an app's: its card, then what it draws in it (widgets.c)
        sl_target_t t = sl_desk_target(ctx, clip);
        sl_surf_style_t st = sl_widgets_night(it) ? sl_desk_night_style(state) : sl_desk_raised_style(state);
        sl_desk_surface(ctx, &t, &st, r->x, r->y, r->w, r->h, sl_widgets_radius(it));
        sl_widgets_app_draw(ctx, it, g_dst.px, g_dst.stride, r, clip);
        break;
    }
    }
}

// Repaint a region of the layer: back to the wallpaper, then every widget
// that reaches into it, bottom to top, clipped to it. Cards' shadows overlap
// (the design puts them 30-40 px apart): repainting one must not cut the
// shadow of its neighbour.
static void sl_desk_paint(sl_ctx_t *ctx, const sl_desk_rect_t *area, const struct tm *now,
                          const sl_desk_widgets_feed_t *f) {
    if (area->w == 0u || area->h == 0u) return;
    sl_desk_clear(ctx, area);
    g_desk_clip = *area;
    g_dst.px = ctx->desk_frame;
    g_dst.stride = ctx->bg_frame_stride;
    for (uint32_t i = 0u; i < g_sl_wg_n; i++) {
        if (!g_sl_wg[i].at.w || sl_widgets_lifted(i)) continue;
        sl_desk_rect_t r = sl_desk_item_rect(i, now), reach = sl_desk_widget_area(&r);
        if (!sl_desk_overlap(area, &reach)) continue;
        int state = g_desk.pressed == (int)i ? SL_DESK_DOWN : g_desk.hot == (int)i ? SL_DESK_HOT : SL_DESK_REST;
        sl_desk_draw_one(ctx, &g_sl_wg[i], &r, state, g_desk.dark[i], now, f, area);
    }
    g_dst.px = NULL;   // the layer may be another buffer next time
}

// The water goes where the volume is: from the hand on the widget, else from
// a side, so that it swings.
static void sl_desk_water_to(sl_ctx_t *ctx, int32_t volume) {
    if (volume < 0) return;   // not known yet
    float level = (float)(volume * SL_DESK_CAP_H) / 100.0f;
    if (!g_desk.water.ready || !ctx->animations_enabled) {
        sl_water_still(&g_desk.water, level);
        return;
    }
    if (!g_desk.water.moving) g_desk.water_ns = sl_frame_time_ns();
    sl_water_to(&g_desk.water, level, g_desk.hand_x >= 0 ? (float)g_desk.hand_x : 0.3f * (float)SL_DESK_CAP_W);
}

// The last feed, for a repaint while the poller writes a new one.
static void sl_desk_feed_or_last(sl_desk_widgets_feed_t *f) {
    if (sl_desk_widgets_feed(f)) return;
    memset(f, 0, sizeof(*f));
    f->volume = g_desk.shown_volume < 0 ? g_feed.volume : g_desk.shown_volume;
    f->cpu = g_desk.shown_cpu < 0 ? g_feed.cpu : g_desk.shown_cpu;
}

// Repaint the widgets whose value moved since they were drawn (force: all).
static void sl_desk_draw_widgets(sl_ctx_t *ctx, const struct tm *now, uint8_t force) {
    sl_desk_widgets_feed_t f;
    if (!sl_desk_widgets_feed(&f)) {
        if (!force) return;
        memset(&f, 0, sizeof(f));
        f.volume = g_feed.volume;
        f.cpu = g_feed.cpu;
    }
    uint8_t vol = f.volume != g_desk.shown_volume, cpu = f.cpu != g_desk.shown_cpu, net = f.net_version != g_desk.shown_net;
    g_desk.shown_volume = f.volume;
    if (vol) sl_desk_water_to(ctx, f.volume);
    g_desk.shown_cpu = f.cpu;
    g_desk.shown_net = f.net_version;
    if (force) {   // all of them, in one go: no neighbour twice
        sl_desk_rect_t all = { 0, (int32_t)SL_DESK_BAR_H, ctx->fb.width, ctx->fb.height - SL_DESK_BAR_H };
        sl_desk_paint(ctx, &all, now, &f);
        return;
    }
    for (uint32_t i = 0u; i < g_sl_wg_n; i++) {
        int k = sl_widgets_kind(&g_sl_wg[i]);
        if (!g_sl_wg[i].at.w || !((k == SL_DW_VOL && vol) || (k == SL_DW_CPU && cpu) || (k == SL_DW_NET && net))) continue;
        sl_desk_rect_t a = sl_desk_widget_area_now(&g_sl_wg[i].at, (int)i);
        sl_desk_paint(ctx, &a, now, &f);
    }
}

// The widgets of one kind again (the clock at its minute, the calendar at midnight).
static void sl_desk_draw_kind(sl_ctx_t *ctx, const struct tm *now, int kind) {
    sl_desk_widgets_feed_t f;
    sl_desk_feed_or_last(&f);
    for (uint32_t i = 0u; i < g_sl_wg_n; i++) {
        if (!g_sl_wg[i].at.w || sl_widgets_kind(&g_sl_wg[i]) != kind) continue;
        // the clock has no shadow; the calendar at its tallest (a month of six weeks before this one)
        sl_desk_rect_t a = sl_desk_widget_area_reach(&g_sl_wg[i].at, kind == SL_DW_CLOCK ? 8u : (uint32_t)SL_DESK_SHADOW_REACH);
        sl_desk_paint(ctx, &a, now, &f);
    }
}

// ------------------------------------------------------------------ public

// Local time: the zone of settings.cfg (peos/tz.h).
static int64_t sl_desk_offset(const sl_ctx_t *ctx, int64_t utc) {
    return peos_tz_offset_at(ctx->timezone, utc);
}

static int64_t sl_desk_local_seconds(const sl_ctx_t *ctx) {
    int64_t utc = (int64_t)time(NULL);
    return utc + sl_desk_offset(ctx, utc);
}

static void sl_desk_now(const sl_ctx_t *ctx, struct tm *out) {
    time_t local = (time_t)sl_desk_local_seconds(ctx);
    *out = *gmtime(&local);   // already local: only the fields
}

int sl_desk_net_text(char *out, size_t cap) {
    uint8_t addr[4] = { 0, 0, 0, 0 }, has_ip = 0u;
    int32_t volume = -1;
    uint32_t version = 0u;
    (void)sl_desk_feed(addr, &has_ip, &volume, &version);
    if (has_ip) snprintf(out, cap, "%u.%u.%u.%u", addr[0], addr[1], addr[2], addr[3]);
    else snprintf(out, cap, "%s", sl_tr(g_feed.asking ? "desk.asking" : "desk.offline"));
    return has_ip;
}

void sl_desk_local_tm(const sl_ctx_t *ctx, struct tm *out) {
    sl_desk_now(ctx, out);
}

void sl_desk_local_hhmm(const sl_ctx_t *ctx, char *out, size_t cap) {
    struct tm now;
    sl_desk_now(ctx, &now);
    snprintf(out, cap, "%02d:%02d", now.tm_hour, now.tm_min);
}

void sl_desk_build(sl_ctx_t *ctx) {
    if (!ctx || !ctx->bg_frame || !sl_desk_ready(ctx)) return;
    size_t bytes = ctx->bg_frame_stride * ctx->fb.height;
    if (!ctx->desk_frame) {
        ctx->desk_frame = (uint8_t *)malloc(bytes);
        if (!ctx->desk_frame) return;
    }
    memcpy(ctx->desk_frame, ctx->bg_frame, bytes);
    if (!g_poller_started) {
        g_poller_started = 1u;
        (void)peos_thread_spawn(sl_desk_poller, NULL, g_poller_stack + sizeof(g_poller_stack));
    }
    sl_desk_layout(ctx);
    struct tm now;
    sl_desk_now(ctx, &now);
    g_desk.minute = sl_desk_local_seconds(ctx) / 60;
    g_desk.day_no = g_desk.minute / 1440;
    sl_desk_draw_bar(ctx, &now);
    sl_desk_draw_widgets(ctx, &now, 1u);
}

// The calendar's reminders (Soft UI plan, phase 13): every minute the events
// of the Calendario app are read, and a reminder due since the last look is
// sent as a notification, the app open or not. After a long gap (a suspended
// machine) only the last 10 minutes count, so they do not come in a flood.
static cal_store_t g_cal_store;
static int64_t g_cal_checked = -1;

static void sl_desk_calendar_reminders(sl_ctx_t *ctx, int64_t minute) {
    if (g_cal_checked < 0 || minute - g_cal_checked > 10) g_cal_checked = minute - 1;
    if (minute <= g_cal_checked) return;
    if (cal_store_load(&g_cal_store, CAL_FILE_PATH)) {
        for (uint32_t i = 0u; i < g_cal_store.count; i++) {
            const cal_event_t *e = &g_cal_store.events[i];
            if (e->all_day || e->remind_min == 0u) continue;
            int64_t at = e->day * 1440 + (int64_t)e->start_min - (int64_t)e->remind_min;
            if (at <= g_cal_checked || at > minute) continue;
            char text[PEOS_NOTIFY_TEXT_MAX];
            if (e->remind_min == 60u) {
                snprintf(text, sizeof(text), sl_tr("cal.remind_hour"), e->title,
                         (unsigned)(e->start_min / 60u), (unsigned)(e->start_min % 60u));
            } else {
                snprintf(text, sizeof(text), sl_tr("cal.remind_min"), (unsigned)e->remind_min, e->title,
                         (unsigned)(e->start_min / 60u), (unsigned)(e->start_min % 60u));
            }
            printf("[CAL] reminder: %s\n", text);
            const char *cal = sl_windows_app_title("calendario");
            sl_notify_post(ctx, cal ? cal : sl_tr("desk.app.calendario"), text);
        }
    }
    g_cal_checked = minute;
}

// The first start (release 0.11.0, phase 2): one notification, "Nuovo su
// PeOS? Apri Consigli", a few seconds after the desktop shows, and nothing
// else. consigli.cfg says it was sent (the app keeps there the topics seen);
// if it cannot be written nothing is sent, not to say it at every start.
static uint64_t g_tips_since;
static uint8_t g_tips_done;

static void sl_desk_tips_hello(sl_ctx_t *ctx) {
    if (g_tips_done) return;
    uint64_t now = peos_time_ns() / 1000000000ull;
    if (!g_tips_since) g_tips_since = now ? now : 1u;
    if (now < g_tips_since + 3u) return;
    g_tips_done = 1u;
    // The first start of an installed system: Welcome is open, and it opens
    // Consigli itself at its end. No "New to PeOS?" over it.
    FILE *first = fopen(SL_FIRSTBOOT_FILE, "r");
    if (first) {
        fclose(first);
        return;
    }
    const char *app = sl_windows_app_title("consigli");
    if (!app) return;   // not installed
    FILE *f = fopen(SL_RESOURCE_TIPS_FILE, "r");
    if (f) {
        fclose(f);
        return;
    }
    f = fopen(SL_RESOURCE_TIPS_FILE, "w");
    if (!f) return;
    (void)fputs("# Consigli: the topics already seen.\nseen=\n", f);
    fclose(f);
    char text[PEOS_NOTIFY_TEXT_MAX];
    snprintf(text, sizeof(text), sl_tr("tips.hello"), app);
    sl_notify_post(ctx, app, text);
}

static void sl_desk_pill_tick(sl_ctx_t *ctx);

// The water while it moves: the capsule again, nothing around it, at most 60
// times a second. Under a window in full screen (a game), or with the
// animations turned off, it goes straight to its level.
#define SL_DESK_WATER_NS 16000000ull
static void sl_desk_water_tick(sl_ctx_t *ctx) {
    if (!g_desk.water.moving) return;
    uint64_t now = sl_frame_time_ns();
    uint8_t still = !ctx->animations_enabled || sl_windows_fullscreen(ctx) != NULL;
    if (!still && now < g_desk.water_ns + SL_DESK_WATER_NS) return;
    if (still) sl_water_still(&g_desk.water, g_desk.water.target);
    else (void)sl_water_step(&g_desk.water, now > g_desk.water_ns ? (float)(now - g_desk.water_ns) / 1e9f : 0.0f);
    g_desk.water_ns = now;
    struct tm tm;
    sl_desk_now(ctx, &tm);
    sl_desk_widgets_feed_t f;
    sl_desk_feed_or_last(&f);
    for (uint32_t i = 0u; i < g_sl_wg_n; i++) {
        if (!g_sl_wg[i].at.w || sl_widgets_kind(&g_sl_wg[i]) != SL_DW_VOL) continue;
        if (sl_widgets_lifted(i)) {
            sl_widgets_hand_dirty(ctx);
            continue;
        }
        sl_desk_rect_t a = { g_sl_wg[i].at.x + 14, g_sl_wg[i].at.y + 15, SL_DESK_CAP_W, SL_DESK_CAP_H };
        sl_desk_paint(ctx, &a, &tm, &f);
    }
}

void sl_desk_water_shake(sl_ctx_t *ctx, int32_t dx, int32_t dy) {
    if (!ctx || !g_desk.water.ready || !ctx->animations_enabled || (!dx && !dy)) return;
    if (!g_desk.water.moving) g_desk.water_ns = sl_frame_time_ns();
    sl_water_side(&g_desk.water, (float)-dx);   // the vessel goes, the water stays behind
    sl_water_bob(&g_desk.water, (float)dy);
}

void sl_desk_tick(sl_ctx_t *ctx) {
    // no background (a reload freed it, the next frame bakes it): nothing to paint from
    if (!ctx || !ctx->desk_frame || !ctx->bg_frame || g_desk.ready != 1u) return;
    sl_desk_tips_hello(ctx);
    sl_desk_pill_tick(ctx);
    sl_desk_water_tick(ctx);
    int64_t minute = sl_desk_local_seconds(ctx) / 60;
    uint8_t ip[4], has_ip;
    int32_t volume;
    uint32_t version = g_desk.data_version;
    (void)sl_desk_feed(ip, &has_ip, &volume, &version);
    sl_window_t *focused = sl_window_get_focused();
    const void *task = (focused && !focused->minimized) ? (const void *)focused->task : NULL;

    uint8_t bar = 0u;
    // a new window on top, or its title changed (the language)
    if (task != g_desk.focus_task || (task && strncmp(focused->title, g_desk.focus_title, sizeof(g_desk.focus_title) - 1u) != 0)) {
        g_desk.focus_task = task;
        snprintf(g_desk.focus_title, sizeof(g_desk.focus_title), "%s", task ? focused->title : "");
        bar = 1u;
    }
    uint8_t widgets = 0u;
    if (version != g_desk.data_version) {
        g_desk.data_version = version;
        bar = 1u;
        widgets = 1u;
    }
    if (g_desk.editing != sl_widgets_editing()) {   // the bar says it
        g_desk.editing = (uint8_t)sl_widgets_editing();
        bar = 1u;
    }
    if (sl_music_version() != g_desk.music_version) bar = 1u;   // what plays changed
    if (minute == g_desk.minute && !bar) return;   // nothing changed: no work

    struct tm now;
    sl_desk_now(ctx, &now);
    if (widgets) sl_desk_draw_widgets(ctx, &now, 0u);
    if (widgets) sl_volpop_changed(ctx);
    if (widgets || minute != g_desk.minute) sl_widgets_hand_dirty(ctx);
    sl_desk_draw_bar(ctx, &now);
    if (minute != g_desk.minute) {
        g_desk.minute = minute;
        sl_desk_calendar_reminders(ctx, minute);
        sl_desk_draw_kind(ctx, &now, SL_DW_CLOCK);
        if (minute / 1440 != g_desk.day_no) {
            g_desk.day_no = minute / 1440;
            sl_desk_draw_kind(ctx, &now, SL_DW_CAL);
        }
    }
}

// The list changed (a widget added, moved, taken away; an app installed):
// places again, all of it drawn again.
void sl_desk_relayout(sl_ctx_t *ctx) {
    if (!ctx || !ctx->desk_frame || !ctx->bg_frame || g_desk.ready != 1u) return;
    sl_desk_layout(ctx);
    struct tm now;
    sl_desk_now(ctx, &now);
    sl_desk_draw_widgets(ctx, &now, 1u);
}

// A part of the layer drawn again (where a widget was, or is now).
void sl_desk_repaint_rect(sl_ctx_t *ctx, const sl_wg_rect_t *r) {
    if (!ctx || !ctx->desk_frame || !ctx->bg_frame || g_desk.ready != 1u) return;
    struct tm now;
    sl_desk_now(ctx, &now);
    sl_desk_widgets_feed_t f;
    sl_desk_feed_or_last(&f);
    sl_desk_rect_t a = sl_desk_widget_area(r);
    sl_desk_paint(ctx, &a, &now, &f);
}

void sl_desk_item_shape(const sl_wg_item_t *it, sl_wg_rect_t *r, uint32_t *radius) {
    static const uint8_t k_r[SL_DW_COUNT] = { 20u, 34u, 56u, 30u, 40u };
    int k = sl_widgets_kind(it);
    *r = it->at;
    if (k == SL_DW_CAL && g_desk.cal_h && g_desk.cal_h < r->h) r->h = g_desk.cal_h;
    *radius = k < SL_DW_COUNT ? k_r[k] : sl_widgets_radius(it);
}

// One widget into another picture of the screen's size (the frame while it is
// dragged, the panel's previews) at r, inside clip; dark: light texts where a
// widget has no card of its own (-1: as the wallpaper under r wants).
void sl_desk_item_draw(sl_ctx_t *ctx, const sl_wg_item_t *it, uint8_t *px, size_t stride, const sl_wg_rect_t *r,
                       const sl_wg_rect_t *clip, int dark) {
    if (!ctx || !px || g_desk.ready != 1u || !r->w || !clip->w || !clip->h) return;
    struct tm now;
    sl_desk_now(ctx, &now);
    sl_desk_widgets_feed_t f;
    sl_desk_feed_or_last(&f);
    g_dst.px = px;
    g_dst.stride = stride;
    g_desk_clip = *clip;
    if (dark < 0) dark = sl_desk_luma(ctx, r) < 128u;
    sl_desk_draw_one(ctx, it, r, SL_DESK_REST, (uint8_t)dark, &now, &f, clip);
    g_dst.px = NULL;
}

void sl_desk_free(sl_ctx_t *ctx) {
    if (!ctx) return;
    free(ctx->desk_frame);
    ctx->desk_frame = NULL;
}

// ------------------------------------------------------------- the mouse

// The widgets' own reactions; anything else a click does is its shortcut.
static void sl_desk_volume_at(sl_ctx_t *ctx, int32_t y);
static void sl_desk_volume_save(void);
static void sl_desk_volume_step(sl_ctx_t *ctx, int32_t delta);
static void sl_desk_clock_click(sl_ctx_t *ctx);

typedef struct {
    const char *name;
    // Pressed: may start a drag (1). Dragged: follows the mouse. Released.
    uint8_t (*press)(sl_ctx_t *ctx, int32_t x, int32_t y);
    void (*drag)(sl_ctx_t *ctx, int32_t x, int32_t y);
    void (*release)(sl_ctx_t *ctx);
    void (*wheel)(sl_ctx_t *ctx, int32_t delta);
    // A click: this function, or else open the app of this bundle id (a
    // notification says so when it is not installed yet).
    void (*click)(sl_ctx_t *ctx);
    const char *app;
    const char *app_name;   // the String.lang key of that app's name
} sl_desk_widget_t;

// The hand on the capsule, from its left edge.
static int32_t sl_desk_hand_at(int32_t x) {
    if (g_desk.pressed < 0 || g_desk.pressed >= (int32_t)g_sl_wg_n) return -1;
    x -= g_sl_wg[g_desk.pressed].at.x + 14;
    return x < 0 ? 0 : x > SL_DESK_CAP_W ? SL_DESK_CAP_W : x;
}

static uint8_t sl_desk_volume_press(sl_ctx_t *ctx, int32_t x, int32_t y) {
    g_desk.hand_x = sl_desk_hand_at(x);
    sl_desk_volume_at(ctx, y);
    return 1u;
}

static void sl_desk_volume_drag(sl_ctx_t *ctx, int32_t x, int32_t y) {
    int32_t was = g_desk.hand_x;
    g_desk.hand_x = sl_desk_hand_at(x);
    if (was >= 0 && g_desk.hand_x != was && ctx->animations_enabled) {   // the hand takes the water with it
        if (!g_desk.water.moving) g_desk.water_ns = sl_frame_time_ns();
        sl_water_side(&g_desk.water, (float)(g_desk.hand_x - was));
    }
    sl_desk_volume_at(ctx, y);
}

static void sl_desk_volume_release(sl_ctx_t *ctx) {
    (void)ctx;
    g_desk.hand_x = -1;
    sl_desk_volume_save();
}

// The registry: a new widget is a row here (and its rectangle and drawing).
static const sl_desk_widget_t k_widgets[SL_DW_COUNT] = {
    [SL_DW_CLOCK] = { "orologio", NULL, NULL, NULL, NULL, sl_desk_clock_click, NULL, NULL },
    [SL_DW_CAL] = { "calendario", NULL, NULL, NULL, NULL, NULL, "calendario", "desk.app.calendario" },
    [SL_DW_VOL] = { "volume", sl_desk_volume_press, sl_desk_volume_drag, sl_desk_volume_release, sl_desk_volume_step,
                    NULL, NULL, NULL },
    [SL_DW_CPU] = { "cpu", NULL, NULL, NULL, NULL, NULL, "monitor", "desk.app.monitor" },
    [SL_DW_NET] = { "rete", NULL, NULL, NULL, NULL, NULL, "impostazioni", "desk.app.impostazioni" },
};

int sl_desk_widget_at(int32_t x, int32_t y) {
    for (int i = (int)g_sl_wg_n - 1; i >= 0; i--) {
        sl_wg_rect_t r;
        uint32_t radius;
        if (!g_sl_wg[i].at.w) continue;
        sl_desk_item_shape(&g_sl_wg[i], &r, &radius);
        if (x >= r.x && y >= r.y && x < r.x + (int32_t)r.w && y < r.y + (int32_t)r.h) return i;
    }
    return -1;
}

// Draw a widget again in its region (its state or its value changed).
static void sl_desk_repaint(sl_ctx_t *ctx, int i) {
    if (i < 0 || i >= (int)g_sl_wg_n || !ctx->desk_frame || g_desk.ready != 1u) return;
    sl_desk_repaint_rect(ctx, &g_sl_wg[i].at);
}

// All those of a kind (the volume set from its keys).
static void sl_desk_repaint_kind(sl_ctx_t *ctx, int kind) {
    for (uint32_t i = 0u; i < g_sl_wg_n; i++)
        if (g_sl_wg[i].at.w && sl_widgets_kind(&g_sl_wg[i]) == kind) sl_desk_repaint(ctx, (int)i);
}

static void sl_desk_set_state(sl_ctx_t *ctx, int hot, int pressed) {
    int old_hot = g_desk.hot, old_pressed = g_desk.pressed;
    if (old_hot == hot && old_pressed == pressed) return;
    g_desk.hot = (int8_t)hot;
    g_desk.pressed = (int8_t)pressed;
    int ids[4] = { old_hot, old_pressed, hot, pressed };
    for (int i = 0; i < 4; i++) {
        int dup = 0;
        for (int k = 0; k < i; k++) dup |= ids[k] == ids[i];
        if (!dup) sl_desk_repaint(ctx, ids[i]);
    }
}

// The volume from the mouse's height on the inner capsule (bottom 0, top
// 100); set in the kernel at once, shown at once.
static void sl_desk_set_volume(sl_ctx_t *ctx, int32_t v) {
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    if (audio_set_volume((uint32_t)v) != 0) {
        // Once a session: a drag on the capsule would fill the queue.
        static uint8_t told;
        if (!told) {
            told = 1u;
            sl_notify_post(ctx, sl_tr("notify.system"), sl_tr("desk.no_audio"));
        }
        return;
    }
    if (v == g_desk.local_volume && peos_time_ns() < g_desk.local_volume_until) return;
    g_desk.local_volume = v;
    g_desk.local_volume_until = peos_time_ns() + 3u * SL_DESK_POLL_MS * 1000000ull;   // the poller catches up
    g_desk.shown_volume = v;
    sl_desk_water_to(ctx, v);
    sl_desk_repaint_kind(ctx, SL_DW_VOL);
    sl_volpop_changed(ctx);
    struct tm now;
    sl_desk_now(ctx, &now);
    sl_desk_draw_bar(ctx, &now);   // the number in the bar too
}

static void sl_desk_volume_at(sl_ctx_t *ctx, int32_t y) {
    g_desk.unmute_volume = -1;   // a level chosen by hand: mute mutes again
    if (g_desk.pressed < 0 || g_desk.pressed >= (int32_t)g_sl_wg_n) return;
    int32_t bottom = g_sl_wg[g_desk.pressed].at.y + 15 + SL_DESK_CAP_H;
    sl_desk_set_volume(ctx, (bottom - y) * 100 / SL_DESK_CAP_H);
}

static int32_t sl_desk_volume_now(void) {
    if (g_desk.local_volume >= 0 && peos_time_ns() < g_desk.local_volume_until) return g_desk.local_volume;
    return g_feed.volume < 0 ? 0 : g_feed.volume;
}

static void sl_desk_volume_step(sl_ctx_t *ctx, int32_t delta) {
    g_desk.unmute_volume = -1;
    sl_desk_set_volume(ctx, sl_desk_volume_now() + delta * 5);
    sl_desk_volume_save();
}

// As setvolume does: the level survives a restart (where the disk can be
// written: not on the live ISO).
// libpeos writes the whole file from the kernel's state: the device and the
// microphone chosen in Settings stay (2026-11-22).
static void sl_desk_volume_save(void) {
    (void)peos_audio_save_config();
}

// ------------------------------------------------------------------- pill
// The pill at the bottom of the screen (docs/system-apps-ux-plan.md,
// Starlight big item 8): the volume or the screen's light after one of their
// keys, with its level, "muted", or that the light cannot be changed here.
// It shows for a moment and goes; nothing is drawn while it is away.
#define SL_PILL_W 320u
#define SL_PILL_H 56u
#define SL_PILL_SHOW_NS 1500000000ull
enum { SL_PILL_VOLUME, SL_PILL_LIGHT };
static struct {
    uint8_t shown;
    uint8_t kind;
    int32_t level;   // 0..100; -1: the light cannot be changed
    uint8_t muted;
    uint64_t until;
} g_pill;

static void sl_desk_pill_rect(const sl_ctx_t *ctx, uint32_t *x, uint32_t *y) {
    *x = ctx->fb.width > SL_PILL_W ? (ctx->fb.width - SL_PILL_W) / 2u : 0u;
    *y = ctx->fb.height > SL_PILL_H + 64u ? ctx->fb.height - SL_PILL_H - 64u : 0u;
}

static void sl_desk_pill_dirty(sl_ctx_t *ctx) {
    uint32_t x, y;
    sl_desk_pill_rect(ctx, &x, &y);
    uint32_t dx = x > 24u ? x - 24u : 0u, dy = y > 24u ? y - 24u : 0u;
    sl_dirty_add(ctx, dx, dy, SL_PILL_W + 48u, SL_PILL_H + 48u);
}

static void sl_desk_pill_show(sl_ctx_t *ctx, uint8_t kind, int32_t level, uint8_t muted) {
    if (g_pill.shown) sl_desk_pill_dirty(ctx);
    g_pill.shown = 1u;
    g_pill.kind = kind;
    g_pill.level = level;
    g_pill.muted = muted;
    g_pill.until = peos_time_ns() + SL_PILL_SHOW_NS;
    sl_desk_pill_dirty(ctx);
    printf("starlight: pill %s %d%s\n", kind == SL_PILL_VOLUME ? "volume" : "light", (int)level, muted ? " muted" : "");
}

static void sl_desk_pill_tick(sl_ctx_t *ctx) {
    if (!g_pill.shown || peos_time_ns() < g_pill.until) return;
    g_pill.shown = 0u;
    sl_desk_pill_dirty(ctx);
}

void sl_desk_wake(const sl_ctx_t *ctx) {
    if (!ctx || g_desk.ready != 1u) return;
    uint64_t now = sl_frame_time_ns();
    int64_t sec = sl_desk_local_seconds(ctx);
    int64_t into = sec % 60;
    if (into < 0) into += 60;
    sl_wake_at(now + (uint64_t)(60 - into) * 1000000000ull);   // the clock's next minute
    if (!g_tips_done) sl_wake_at((g_tips_since + 3u) * 1000000000ull);
    if (g_pill.shown) sl_wake_at(g_pill.until);
    if (g_desk.water.moving) sl_wake_at(g_desk.water_ns + SL_DESK_WATER_NS);
}

static void sl_desk_pill_draw_rect(uint32_t cx, uint32_t cy, uint32_t cw, uint32_t ch, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    sl_clip_set(ctx, cx, cy, cw, ch);
    sl_target_t t = sl_target_from_ctx(ctx);
    uint32_t x, y;
    sl_desk_pill_rect(ctx, &x, &y);
    sl_ui_ctx_surface(ctx, (sl_ui_surf_kind_t)SL_UI_SURF_DARK, x, y, SL_PILL_W, SL_PILL_H, SL_PILL_H / 2u);   // a dark pill
    uint8_t ink[3] = { 0xE8, 0xF4, 0xFF }, muted[3] = { 0x9F, 0xB4, 0xD8 };
    sl_skin_ink("pill-ink", ink);
    sl_skin_ink("pill-muted", muted);
    const sl_ui_color_t *n = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    const slsk_font_t *f = g_desk.bar;
    int32_t base = (int32_t)(y + SL_PILL_H / 2u) + (f->ascent - f->descent) / 2;
    int32_t lx = (int32_t)x + 26;
    const char *label = sl_tr(g_pill.kind == SL_PILL_VOLUME ? "desk.pill.volume" : "desk.pill.light");
    if (g_pill.kind == SL_PILL_VOLUME && g_desk.volume) {
        lx = sl_desk_mask(ctx, &t, g_desk.volume, lx, (int32_t)(y + SL_PILL_H / 2u), ink) + 10;
    }
    int32_t after = sl_text_draw(&t, f, lx, base, label, ink[0], ink[1], ink[2]) + 16;
    char right[48];
    if (g_pill.level < 0) snprintf(right, sizeof(right), "%s", sl_tr("desk.pill.no_light"));
    else if (g_pill.muted) snprintf(right, sizeof(right), "%s", sl_tr("desk.pill.muted"));
    else snprintf(right, sizeof(right), "%d%%", (int)g_pill.level);
    int32_t rw = (int32_t)sl_text_width(f, right);
    int32_t rx = (int32_t)(x + SL_PILL_W) - 26 - rw;
    sl_text_draw(&t, f, rx, base, right, muted[0], muted[1], muted[2]);
    // The track between the label and the number, filled to the level.
    int32_t tx0 = after, tx1 = rx - 16;
    if (g_pill.level >= 0 && tx1 > tx0 + 20) {
        uint32_t tw = (uint32_t)(tx1 - tx0), ty = y + SL_PILL_H / 2u - 3u;
        sl_fill_rect(ctx, (uint32_t)tx0, ty, tw, 6u, 0x23, 0x2B, 0x45);
        uint32_t fill = g_pill.muted ? 0u : tw * (uint32_t)g_pill.level / 100u;
        if (fill) sl_fill_rect(ctx, (uint32_t)tx0, ty, fill, 6u, n->r, n->g, n->b);
    }
    sl_clip_clear(ctx);
}

void sl_desk_pill_render(sl_ctx_t *ctx) {
    if (!ctx || !g_pill.shown || g_desk.ready != 1u || !g_desk.bar) return;
    uint32_t x, y;
    sl_desk_pill_rect(ctx, &x, &y);
    sl_dirty_for_each_intersection(x, y, SL_PILL_W, SL_PILL_H, sl_desk_pill_draw_rect, ctx);
}

int32_t sl_desk_volume_level(void) {
    return sl_desk_volume_now();
}

void sl_desk_volume_mute(sl_ctx_t *ctx) {
    if (g_desk.unmute_volume >= 0) {
        sl_desk_set_volume(ctx, g_desk.unmute_volume);
        g_desk.unmute_volume = -1;
    } else {
        g_desk.unmute_volume = sl_desk_volume_now();
        sl_desk_set_volume(ctx, 0);
    }
    sl_desk_volume_save();
}

uint8_t sl_desk_volume_muted(void) {
    return g_desk.unmute_volume >= 0;
}

int sl_desk_volume_place(int32_t *x0, int32_t *x1) {
    *x0 = g_desk.vol_x0;
    *x1 = g_desk.vol_x1;
    return g_desk.ready == 1u && g_desk.vol_x1 > 0;
}

void sl_desk_volume_set_level(sl_ctx_t *ctx, int32_t v, uint8_t save) {
    g_desk.unmute_volume = -1;   // a level chosen by hand
    sl_desk_set_volume(ctx, v);
    if (save) sl_desk_volume_save();
}

// The laptop's keys (the Touch Bar's on a MacBook, the media keys of a
// keyboard): the volume, mute, the screen's light. Taken here, wherever the
// focus is.
int sl_desk_handle_key(sl_ctx_t *ctx, const peos_input_event_t *ev) {
    if (!ctx || !ev) return 0;
    switch (ev->code) {
    case PEOS_KEY_VOLUME_UP:
    case PEOS_KEY_VOLUME_DOWN:
        if (ev->pressed) {
            if (g_desk.unmute_volume >= 0 && ev->code == PEOS_KEY_VOLUME_UP) {
                sl_desk_set_volume(ctx, g_desk.unmute_volume);
                g_desk.unmute_volume = -1;
            }
            sl_desk_volume_step(ctx, ev->code == PEOS_KEY_VOLUME_UP ? 1 : -1);
            sl_desk_pill_show(ctx, SL_PILL_VOLUME, sl_desk_volume_now(), 0u);
        }
        return 1;
    case PEOS_KEY_MUTE:
        if (ev->pressed) {
            sl_desk_volume_mute(ctx);
            sl_desk_pill_show(ctx, SL_PILL_VOLUME, g_desk.unmute_volume >= 0 ? g_desk.unmute_volume : sl_desk_volume_now(),
                              g_desk.unmute_volume >= 0 ? 1u : 0u);
        }
        return 1;
    case PEOS_KEY_LIGHT_UP:
    case PEOS_KEY_LIGHT_DOWN:
        if (ev->pressed) {   // a sixteenth of the range a press
            int64_t now = peos_backlight_get();
            if (now >= 0) {
                int64_t step = (int64_t)PEOS_BACKLIGHT_MAX / 16;
                int64_t v = now + (ev->code == PEOS_KEY_LIGHT_UP ? step : -step);
                if (v < 0) v = 0;
                if (v > (int64_t)PEOS_BACKLIGHT_MAX) v = PEOS_BACKLIGHT_MAX;
                (void)peos_backlight_set((uint32_t)v);
                int64_t got = peos_backlight_get();
                if (got < 0) got = v;
                sl_desk_pill_show(ctx, SL_PILL_LIGHT, (int32_t)(got * 100 / (int64_t)PEOS_BACKLIGHT_MAX), 0u);
            } else {
                sl_desk_pill_show(ctx, SL_PILL_LIGHT, -1, 0u);   // no light to change here (a VM)
            }
        }
        return 1;
    default:
        return 0;
    }
}

static void sl_desk_clock_click(sl_ctx_t *ctx) {
    sl_notify_toggle_center(ctx);
}

static void sl_desk_activate(sl_ctx_t *ctx, int i) {
    int id = sl_widgets_kind(&g_sl_wg[i]);
    if (id >= SL_DW_COUNT) return;   // an app's: widgets.c
    const sl_desk_widget_t *w = &k_widgets[id];
    if (w->click) {
        w->click(ctx);
        return;
    }
    if (!w->app) return;
    // The network widget: Impostazioni on its Wi-Fi tab, not the first one.
    int opened = id == SL_DW_NET ? sl_windows_open_app_id_with(ctx, w->app, "tab:wifi")
                                 : sl_windows_open_app_id(ctx, w->app);
    if (!opened) {
        char msg[96];
        snprintf(msg, sizeof(msg), sl_tr("desk.not_installed"), w->app_name ? sl_tr(w->app_name) : w->app);
        sl_notify_post(ctx, sl_tr("notify.system"), msg);
    }
}

void sl_desk_open(sl_ctx_t *ctx, int i) {
    if (ctx && i >= 0 && i < (int)g_sl_wg_n) sl_desk_activate(ctx, i);
}

// The handlers of widget i, or NULL when it is an app's.
static const sl_desk_widget_t *sl_desk_handlers(int i) {
    int k = i >= 0 && i < (int)g_sl_wg_n ? sl_widgets_kind(&g_sl_wg[i]) : SL_DW_APP;
    return k < SL_DW_COUNT ? &k_widgets[k] : NULL;
}

void sl_desk_hover(sl_ctx_t *ctx, const sl_input_frame_t *in, uint8_t covered) {
    if (!ctx || g_desk.ready != 1u || g_desk.pressed >= 0) return;
    int was = g_desk.hot, now = covered ? -1 : sl_desk_widget_at((int32_t)ctx->cursor_x, (int32_t)ctx->cursor_y);
    sl_desk_set_state(ctx, now, -1);
    if (was >= 0 && was != now && !sl_desk_handlers(was)) (void)sl_widgets_app_input(ctx, was, in);   // it left
    if (now >= 0 && !sl_desk_handlers(now)) (void)sl_widgets_app_input(ctx, now, in);
}

int sl_desk_press(sl_ctx_t *ctx, const sl_input_frame_t *in) {
    if (!ctx || g_desk.ready != 1u) return 0;
    int32_t x = (int32_t)ctx->cursor_x, y = (int32_t)ctx->cursor_y;
    int i = sl_desk_widget_at(x, y);
    if (i < 0) return 0;
    const sl_desk_widget_t *w = sl_desk_handlers(i);
    if (w) {
        sl_desk_set_state(ctx, i, i);
        g_desk.dragging = w->press ? w->press(ctx, x, y) : 0u;
    } else {
        // on one of the app's own controls the card stays up: the control sinks
        g_desk.dragging = (uint8_t)sl_widgets_app_input(ctx, i, in);
        if (g_desk.dragging) g_desk.hot = g_desk.pressed = (int8_t)i;
        else sl_desk_set_state(ctx, i, i);
    }
    if (in->mouse_left_released) sl_desk_release(ctx, in);   // pressed and let go in the same frame
    return 1;
}

int sl_desk_cursor(uint32_t x, uint32_t y) {
    if (g_desk.ready != 1u) return -1;
    return sl_desk_widget_at((int32_t)x, (int32_t)y) >= 0 ? SL_CUR_HAND : -1;
}

uint8_t sl_desk_held(void) {
    return g_desk.pressed >= 0;
}

void sl_desk_drag(sl_ctx_t *ctx, const sl_input_frame_t *in) {
    if (!ctx || g_desk.pressed < 0) return;
    int i = g_desk.pressed;
    int32_t x = (int32_t)ctx->cursor_x, y = (int32_t)ctx->cursor_y;
    const sl_desk_widget_t *w = sl_desk_handlers(i);
    if (g_desk.dragging) {
        if (!w) (void)sl_widgets_app_input(ctx, i, in);
        else if (w->drag) w->drag(ctx, x, y);
        return;
    }
    // A plain click: sunk while the mouse is on it, up when it leaves.
    int over = sl_desk_widget_at(x, y) == i;
    if (over != (g_desk.hot == i)) sl_desk_set_state(ctx, over ? i : -1, i);
}

void sl_desk_release(sl_ctx_t *ctx, const sl_input_frame_t *in) {
    if (!ctx || g_desk.pressed < 0) return;
    int i = g_desk.pressed;
    uint8_t dragged = g_desk.dragging;
    const sl_desk_widget_t *w = sl_desk_handlers(i);
    g_desk.dragging = 0u;
    int over = sl_desk_widget_at((int32_t)ctx->cursor_x, (int32_t)ctx->cursor_y);
    if (!w) (void)sl_widgets_app_input(ctx, i, in);   // the app had the press: it has this too
    sl_desk_set_state(ctx, over, -1);
    if (dragged && !w) return;   // it was on one of its controls
    if (dragged) {
        if (w->release) w->release(ctx);
        return;
    }
    if (over != i) return;
    if (w) sl_desk_activate(ctx, i);
    else sl_widgets_app_open(ctx, i);
}

int sl_desk_wheel(sl_ctx_t *ctx, const sl_input_frame_t *in) {
    if (!ctx || g_desk.ready != 1u || in->mouse_wheel_y == 0) return 0;
    int i = sl_desk_widget_at((int32_t)ctx->cursor_x, (int32_t)ctx->cursor_y);
    if (i < 0) return 0;
    const sl_desk_widget_t *w = sl_desk_handlers(i);
    if (!w) return 1;   // an app's had it with the hover
    if (!w->wheel) return 0;
    w->wheel(ctx, in->mouse_wheel_y);
    return 1;
}

// The mouse is nobody's now (the desktop starts being changed).
void sl_desk_let_go(sl_ctx_t *ctx) {
    if (!ctx || g_desk.ready != 1u) return;
    g_desk.dragging = 0u;
    sl_desk_set_state(ctx, -1, -1);
}

// The pieces the controller's ring may take (focus.h): the widgets no
// window covers.
void sl_desk_focus_items(sl_ctx_t *ctx, sl_focus_list_t *l) {
    if (!ctx || !l || g_desk.ready != 1u) return;
    for (uint32_t i = 0u; i < g_sl_wg_n; i++) {
        sl_wg_rect_t r;
        uint32_t radius;
        if (!g_sl_wg[i].at.w) continue;
        sl_desk_item_shape(&g_sl_wg[i], &r, &radius);
        uint32_t cx = (uint32_t)(r.x + (int32_t)(r.w / 2u)), cy = (uint32_t)(r.y + (int32_t)(r.h / 2u));
        if (sl_windows_any_at(cx, cy)) continue;
        sl_focus_add(l, r.x, r.y, r.w, r.h, radius, 6u, SL_FOCUS_ID(SL_FOCUS_SRC_DESK, i));
    }
}
