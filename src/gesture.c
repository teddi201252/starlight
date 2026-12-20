// The mouse gestures in Starlight (docs/gesture-plan.md, phase 3; the design
// is design/gesture/: "La scia di giorno", "La scia di notte").
//
// Caps held alone and the pointer moved more than START_PX: a gesture. The
// trail follows the pointer (neon, its glow), only the new piece of screen
// is drawn again; the mouse's moves are the gesture's, not the apps'. Caps
// let go: the trace is read (libpeos, peos/gesture.h) against the starting
// gestures, and a sign says what it was, where it ended, for 0.8 s (the
// trail dimmed; grey and dotted for no gesture). Another key, or Esc,
// cancels. Not in a window that holds the pointer (a game with its pointer
// hidden, a drag) nor in an app with gestures=off in its app.ini.
//
// Nothing runs while nothing moves: the trail grows with the mouse's
// events, the sign goes at a wake.
#include "gesture.h"
#include "starlight_internal.h"
#include "app_host.h"
#include "notify.h"
#include "i18n.h"
#include "ui_sdk.h"
#include "window.h"
#include "render/blit.h"
#include "render/pixels.h"
#include "render/skin.h"
#include "peos/gesture.h"

#include <stdio.h>
#include <string.h>

#define START_PX 12            // the pointer this far from where Caps went down: a gesture
#define POINT_STEP 3           // a new point of the trail every this many pixels
#define POINTS_MAX 2048
#define CORE_R 2.0f            // the trail, 4 px wide
#define GLOW_R 7.0f            // its glow, 14 px wide
#define DOT_R 5.0f             // where it started
#define DOTS_EVERY 12.0f       // no gesture: the trail a dot every 12 px
#define MARGIN 10              // damage around a piece of trail (the glow, rounded)
#define SIGN_H 44u
#define SIGN_ICON 28u
#define SIGN_SHADOW 16u        // the raised surface's shadow, around it (damage)
#define SIGN_BELOW 36          // no gesture: the sign this far under the trail
#define SIGN_SHOW_NS 800000000ull

typedef enum { G_IDLE = 0, G_ARMED, G_DRAWING, G_SHOWN } g_state_t;

static struct {
    g_state_t state;
    int32_t ax, ay;                 // where the pointer was when Caps went down alone
    int32_t pts[2 * POINTS_MAX];    // the trail
    uint32_t n;
    int32_t x0, y0, x1, y1;         // its box
    int which;                      // shown: the gesture it was (in the list), -1 none
    uint64_t shown_ns;
    int32_t sx, sy;                 // the sign
    uint32_t sw;
    char label[96];                 // what the sign says
    const struct stroke *icon;      // its icon (GA_ICON_STROKES strokes)
    uint8_t face_tried;
    const slsk_font_t *face;        // ui-15
} g;

// What a gesture does (phase 4). The windows' act on the one in front, as
// their Caps keys do; a key goes to the window in front (back and forward:
// Alt+Left, Alt+Right, as Pegasus and Curiosity take them); an app opens,
// or its window comes to the front.
typedef enum {
    GA_NONE = 0,
    GA_KEY,           // key, with Alt when alt
    GA_MINIMIZE,
    GA_MAXIMIZE,      // or back from maximized
    GA_CLOSE,
    GA_NEXT_WINDOW,
    GA_APP_MANAGER,   // its search takes what is typed next
    GA_NOTIFICATIONS,
    GA_OPEN_APP,      // the gesture's bundle
} ga_kind_t;

// An icon: up to three strokes in a 14 x 14 box.
#define GA_ICON_STROKES 3
typedef struct stroke {
    uint8_t n;
    float p[10];
} stroke_t;

// The actions by the name gestures.cfg keeps ("open:<bundle>" for an app),
// with what the sign says and its icon.
typedef struct {
    const char *name, *label;
    ga_kind_t kind;
    uint16_t key;
    uint8_t alt;
    stroke_t icon[GA_ICON_STROKES];
} ga_def_t;
static const ga_def_t k_defs[] = {
    { "back", "gesture.back", GA_KEY, PEOS_KEY_LEFT, 1u, { { 2, { 11, 7, 3, 7 } }, { 3, { 6, 4, 3, 7, 6, 10 } } } },
    { "forward", "gesture.forward", GA_KEY, PEOS_KEY_RIGHT, 1u, { { 2, { 3, 7, 11, 7 } }, { 3, { 8, 4, 11, 7, 8, 10 } } } },
    { "minimize", "gesture.minimize", GA_MINIMIZE, 0u, 0u, { { 2, { 7, 3, 7, 11 } }, { 3, { 4, 8, 7, 11, 10, 8 } } } },
    { "maximize", "gesture.maximize", GA_MAXIMIZE, 0u, 0u, { { 2, { 7, 11, 7, 3 } }, { 3, { 4, 6, 7, 3, 10, 6 } } } },
    { "close", "gesture.close", GA_CLOSE, 0u, 0u, { { 2, { 3, 3, 11, 11 } }, { 2, { 11, 3, 3, 11 } } } },
    { "next_window", "gesture.next_window", GA_NEXT_WINDOW, 0u, 0u,   // two windows, one behind
      { { 5, { 2, 5, 9, 5, 9, 12, 2, 12, 2, 5 } }, { 5, { 5, 5, 5, 2, 12, 2, 12, 9, 9, 9 } } } },
    { "app_manager", "gesture.app_manager", GA_APP_MANAGER, 0u, 0u,   // a grid
      { { 5, { 2, 2, 12, 2, 12, 12, 2, 12, 2, 2 } }, { 2, { 7, 2, 7, 12 } }, { 2, { 2, 7, 12, 7 } } } },
    { "notifications", "gesture.notifications", GA_NOTIFICATIONS, 0u, 0u,   // a bell
      { { 5, { 3, 10, 4, 5, 7, 3, 10, 5, 11, 10 } }, { 2, { 2, 10, 12, 10 } }, { 2, { 6, 12, 8, 12 } } } },
    { "open", "gesture.open_app", GA_OPEN_APP, 0u, 0u,   // a box, an arrow out of it
      { { 5, { 6, 3, 3, 3, 3, 11, 11, 11, 11, 8 } }, { 2, { 7, 7, 12, 2 } }, { 3, { 8, 2, 12, 2, 12, 6 } } } },
};
#define GA_DEFS (sizeof(k_defs) / sizeof(k_defs[0]))
static const stroke_t k_folder[GA_ICON_STROKES] = {   // Curiosity: a folder (the design's sign)
    { 4, { 2, 4, 6, 4, 7.5f, 5.5f, 12, 5.5f } }, { 4, { 2, 4, 2, 11, 12, 11, 12, 5.5f } },
};

// The gestures: gestures.cfg's (Settings, phase 5), or the starting ones
// (question 3) when there is none. Read when a gesture starts after a
// change (HOST RELOAD_GESTURES), never while nothing happens.
#define GESTURES_FILE "/starlight/config/gestures.cfg"
#define GESTURES_MAX 32
#define BUNDLE_CHARS 256
typedef struct {
    const ga_def_t *def;
    char bundle[BUNDLE_CHARS];   // GA_OPEN_APP
} gesture_t;
static gesture_t g_list[GESTURES_MAX];
static peos_gesture_shape_t g_shapes[GESTURES_MAX];
static uint32_t g_count;
static uint8_t g_loaded, g_enabled = 1u;

static int set_action(gesture_t *e, const char *a, size_t len) {
    if (len > 5u && strncmp(a, "open:", 5) == 0) {
        if (len - 5u >= sizeof(e->bundle)) return 0;
        memcpy(e->bundle, a + 5, len - 5u);
        e->bundle[len - 5u] = '\0';
        e->def = &k_defs[GA_DEFS - 1u];
        return 1;
    }
    for (size_t i = 0u; i + 1u < GA_DEFS; i++) {
        if (strlen(k_defs[i].name) == len && strncmp(k_defs[i].name, a, len) == 0) {
            e->def = &k_defs[i];
            e->bundle[0] = '\0';
            return 1;
        }
    }
    return 0;
}

static void load_starting(void) {
    static const char *const k_start[PEOS_GESTURE_STARTING] = {
        "back", "forward", "minimize", "maximize", "close", "open:/system/apps/curiosity.app",
    };
    g_count = 0u;
    for (int i = 0; i < PEOS_GESTURE_STARTING; i++) {
        if (peos_gesture_starting(i, &g_shapes[g_count]) && set_action(&g_list[g_count], k_start[i], strlen(k_start[i])))
            g_count++;
    }
}

// One line: "enabled=0|1", or "gesture=<shape>|<action>".
static void load_line(char *line) {
    size_t len = strlen(line);
    while (len && (line[len - 1] == '\r' || line[len - 1] == ' ')) line[--len] = '\0';
    if (strncmp(line, "enabled=", 8) == 0) {
        g_enabled = line[8] != '0';
    } else if (strncmp(line, "gesture=", 8) == 0 && g_count < GESTURES_MAX) {
        char *bar = strchr(line + 8, '|');
        if (!bar) return;
        *bar = '\0';
        if (peos_gesture_parse(line + 8, &g_shapes[g_count]) && set_action(&g_list[g_count], bar + 1, strlen(bar + 1)))
            g_count++;
    }
}

static void load(void) {
    g_loaded = 1u;
    g_enabled = 1u;
    g_count = 0u;
    FILE *f = fopen(GESTURES_FILE, "r");
    if (!f) {
        load_starting();
        printf("starlight: gestures: %u starting ones\n", (unsigned)g_count);
        return;
    }
    static char line[BUNDLE_CHARS + PEOS_GESTURE_TEXT_MAX + 32];
    while (fgets(line, sizeof(line), f)) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        load_line(line);
    }
    fclose(f);
    printf("starlight: gestures: %u from %s, %s\n", (unsigned)g_count, GESTURES_FILE, g_enabled ? "on" : "off");
}

void sl_gesture_reload(void) { g_loaded = 0u; }

// The bundle's name without its folders and ".app": curiosity.
static void bundle_base(const char *bundle, char *out, size_t cap) {
    const char *s = strrchr(bundle, '/');
    s = s ? s + 1 : bundle;
    size_t n = strlen(s);
    if (n > 4u && strcmp(s + n - 4u, ".app") == 0) n -= 4u;
    if (n >= cap) n = cap - 1u;
    memcpy(out, s, n);
    out[n] = '\0';
}

// The name in the log: the action's ("open_curiosity" for an app).
static void action_name(const gesture_t *e, char *out, size_t cap) {
    if (e->def->kind == GA_OPEN_APP) {
        char base[64];
        bundle_base(e->bundle, base, sizeof(base));
        snprintf(out, cap, "open_%s", base);
    } else {
        snprintf(out, cap, "%s", e->def->name);
    }
}

// What the sign says: the action; "Apri <app>" for an app (its name in the
// dock, or the bundle's).
static void action_label(const gesture_t *e, char *out, size_t cap) {
    const char *tr = sl_tr(e->def->label);
    if (e->def->kind != GA_OPEN_APP) {
        snprintf(out, cap, "%s", tr);
        return;
    }
    char base[64];
    const char *title = sl_launcher_title_for_bundle(e->bundle);
    if (!title) {
        bundle_base(e->bundle, base, sizeof(base));
        title = base;
    }
    const char *at = strstr(tr, "%s");
    if (!at) {
        snprintf(out, cap, "%s %s", tr, title);
        return;
    }
    snprintf(out, cap, "%.*s%s%s", (int)(at - tr), tr, title, at + 2);
}

static const stroke_t *action_icon(const gesture_t *e) {
    size_t n = strlen(e->bundle);
    if (e->def->kind == GA_OPEN_APP && n >= 14u && strcmp(e->bundle + n - 14u, "/curiosity.app") == 0) return k_folder;
    return e->def->icon;
}

typedef struct {
    float x1, y1, x2, y2;
} seg_t;

static seg_t g_seg[POINTS_MAX + 16];
static void *recording_app(void);
static uint8_t g_cov[4096];

static int32_t min_i(int32_t a, int32_t b) { return a < b ? a : b; }
static int32_t max_i(int32_t a, int32_t b) { return a > b ? a : b; }

// The distance (squared) from (px, py) to a segment.
static float dist2(const seg_t *s, float px, float py) {
    float dx = s->x2 - s->x1, dy = s->y2 - s->y1, len2 = dx * dx + dy * dy;
    float t = len2 > 0.0f ? ((px - s->x1) * dx + (py - s->y1) * dy) / len2 : 0.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    float qx = s->x1 + t * dx - px, qy = s->y1 + t * dy - py;
    return qx * qx + qy * qy;
}

// sqrt by Newton, from a guess good to a factor of two (no libm here).
static float sqrt_f(float v) {
    if (v <= 0.0f) return 0.0f;
    float x = v > 1.0f ? v * 0.5f : 1.0f;
    for (int i = 0; i < 12; i++) x = 0.5f * (x + v / x);
    return x;
}

// Segments drawn `r` pixels around (a ring: only at `ring` from them when
// ring > 0), antialiased, in r,g,b at `alpha` (0..1), inside the clip
// (cx, cy, cw, ch). Per row only the segments that reach it are measured.
static void blend_segments(sl_ctx_t *ctx, int32_t cx, int32_t cy, int32_t cw, int32_t ch, const seg_t *s, uint32_t ns,
                           float r, float ring, uint8_t cr, uint8_t cg, uint8_t cb, float alpha) {
    float reach = (ring > 0.0f ? ring : 0.0f) + r + 1.0f;
    int32_t bx0 = 1 << 30, by0 = 1 << 30, bx1 = -(1 << 30), by1 = -(1 << 30);
    for (uint32_t i = 0; i < ns; i++) {
        bx0 = min_i(bx0, (int32_t)(s[i].x1 < s[i].x2 ? s[i].x1 : s[i].x2));
        bx1 = max_i(bx1, (int32_t)(s[i].x1 > s[i].x2 ? s[i].x1 : s[i].x2) + 1);
        by0 = min_i(by0, (int32_t)(s[i].y1 < s[i].y2 ? s[i].y1 : s[i].y2));
        by1 = max_i(by1, (int32_t)(s[i].y1 > s[i].y2 ? s[i].y1 : s[i].y2) + 1);
    }
    int32_t x0 = max_i(cx, bx0 - (int32_t)reach), x1 = min_i(cx + cw, bx1 + (int32_t)reach);
    int32_t y0 = max_i(cy, by0 - (int32_t)reach), y1 = min_i(cy + ch, by1 + (int32_t)reach);
    if (x1 <= x0 || y1 <= y0 || x1 - x0 > (int32_t)sizeof(g_cov)) return;
    static uint32_t near[POINTS_MAX + 16];
    for (int32_t y = y0; y < y1; y++) {
        float py = (float)y + 0.5f;
        uint32_t nn = 0;
        float rx0 = 1e9f, rx1 = -1e9f;
        for (uint32_t i = 0; i < ns; i++) {
            float lo = s[i].y1 < s[i].y2 ? s[i].y1 : s[i].y2, hi = s[i].y1 < s[i].y2 ? s[i].y2 : s[i].y1;
            if (py < lo - reach || py > hi + reach) continue;
            near[nn++] = i;
            float a = s[i].x1 < s[i].x2 ? s[i].x1 : s[i].x2, b = s[i].x1 < s[i].x2 ? s[i].x2 : s[i].x1;
            if (a - reach < rx0) rx0 = a - reach;
            if (b + reach > rx1) rx1 = b + reach;
        }
        if (!nn) continue;
        int32_t ax = max_i(x0, (int32_t)rx0), bx = min_i(x1, (int32_t)rx1 + 1);
        if (bx <= ax) continue;
        for (int32_t x = ax; x < bx; x++) {
            float px = (float)x + 0.5f, best = 1e18f;
            for (uint32_t k = 0; k < nn; k++) {
                float d = dist2(&s[near[k]], px, py);
                if (d < best) best = d;
            }
            float d = sqrt_f(best);
            if (ring > 0.0f) d = d > ring ? d - ring : ring - d;
            float c = r + 0.5f - d;
            if (c > 1.0f) c = 1.0f;
            g_cov[x - ax] = c <= 0.0f ? 0u : (uint8_t)(c * alpha * 255.0f + 0.5f);
        }
        sl_blend_coverage_row(ctx, ax, y, g_cov, (uint32_t)(bx - ax), cr, cg, cb);
    }
}

static uint32_t trail_segments(void) {
    uint32_t ns = 0;
    for (uint32_t i = 1; i < g.n; i++)
        g_seg[ns++] = (seg_t){ (float)g.pts[2 * i - 2], (float)g.pts[2 * i - 1], (float)g.pts[2 * i], (float)g.pts[2 * i + 1] };
    return ns;
}

// No gesture: a dot every DOTS_EVERY pixels along the trail.
static uint32_t trail_dots(void) {
    uint32_t ns = 0;
    float to_next = 0.0f;
    for (uint32_t i = 1; i < g.n && ns < POINTS_MAX; i++) {
        float ax = (float)g.pts[2 * i - 2], ay = (float)g.pts[2 * i - 1], bx = (float)g.pts[2 * i], by = (float)g.pts[2 * i + 1];
        float len = sqrt_f((bx - ax) * (bx - ax) + (by - ay) * (by - ay)), at = to_next;
        while (at <= len && ns < POINTS_MAX) {
            float t = len > 0.0f ? at / len : 0.0f, x = ax + t * (bx - ax), y = ay + t * (by - ay);
            g_seg[ns++] = (seg_t){ x, y, x, y };
            at += DOTS_EVERY;
        }
        to_next = at - len;
    }
    return ns;
}

// The box of (ax, ay)-(bx, by), either way round (a trail drawn leftwards
// or upwards too), with the glow's margin.
static void trail_damage(sl_ctx_t *ctx, int32_t ax, int32_t ay, int32_t bx, int32_t by) {
    int32_t x0 = max_i(0, min_i(ax, bx) - MARGIN), y0 = max_i(0, min_i(ay, by) - MARGIN);
    int32_t x1 = max_i(ax, bx) + MARGIN, y1 = max_i(ay, by) + MARGIN;
    if (x1 < x0 || y1 < y0) return;
    sl_dirty_add(ctx, (uint32_t)x0, (uint32_t)y0, (uint32_t)(x1 - x0 + 1), (uint32_t)(y1 - y0 + 1));
}

static void sign_damage(sl_ctx_t *ctx) {
    int32_t x = max_i(0, g.sx - (int32_t)SIGN_SHADOW), y = max_i(0, g.sy - (int32_t)SIGN_SHADOW);
    sl_dirty_add(ctx, (uint32_t)x, (uint32_t)y, g.sw + 2u * SIGN_SHADOW, SIGN_H + 2u * SIGN_SHADOW);
}

static void add_point(int32_t x, int32_t y) {
    if (g.n >= POINTS_MAX) return;
    g.pts[2 * g.n] = x;
    g.pts[2 * g.n + 1] = y;
    g.n++;
    if (g.n == 1) {
        g.x0 = g.x1 = x;
        g.y0 = g.y1 = y;
    }
    g.x0 = min_i(g.x0, x);
    g.x1 = max_i(g.x1, x);
    g.y0 = min_i(g.y0, y);
    g.y1 = max_i(g.y1, y);
}

static void hide(sl_ctx_t *ctx) {
    if (g.state == G_SHOWN) {
        trail_damage(ctx, g.x0, g.y0, g.x1, g.y1);
        sign_damage(ctx);
    }
    g.state = G_IDLE;
    g.n = 0;
}

static const slsk_font_t *sign_face(sl_ctx_t *ctx) {
    static uint32_t seen;   // the skin of the lookups (sl_skin_stale)
    if (sl_skin_stale(&seen)) g.face_tried = 0u;
    if (!g.face_tried && ctx->skin_loaded) {
        g.face_tried = 1u;
        const slsk_entry_t *e = sl_skin_find(&ctx->skin, "ui-15");
        g.face = e ? sl_skin_font(&ctx->skin, e) : NULL;
    }
    return g.face;
}

static const char *sign_text(void) {
    return g.which >= 0 ? g.label : sl_tr("gesture.none");
}

// A key pressed and let go for the window in front, with Alt when asked:
// put in the frame's keys, it goes where typed keys go.
static void send_key(sl_input_frame_t *frame, uint16_t key, uint8_t alt) {
    if (!frame || frame->key_event_count + 4u > 16u) return;
    uint64_t now = peos_time_ns();
    peos_input_event_t ev = { 0 };
    ev.time_ns = now;
    if (alt) {
        ev.code = PEOS_KEY_LALT;
        ev.pressed = 1u;
        frame->key_events[frame->key_event_count++] = ev;
    }
    ev.code = key;
    ev.pressed = 1u;
    frame->key_events[frame->key_event_count++] = ev;
    ev.pressed = 0u;
    frame->key_events[frame->key_event_count++] = ev;
    if (alt) {
        ev.code = PEOS_KEY_LALT;
        frame->key_events[frame->key_event_count++] = ev;
    }
}

// What the gesture does (phase 4).
static void act(sl_ctx_t *ctx, sl_input_frame_t *frame, const gesture_t *e) {
    char name[80];
    action_name(e, name, sizeof(name));
    printf("starlight: gesture action: %s\n", name);
    const ga_def_t *a = e->def;
    switch (a->kind) {
    case GA_KEY: send_key(frame, a->key, a->alt); break;
    case GA_MINIMIZE: sl_windows_key_minimize(ctx); break;
    case GA_MAXIMIZE: sl_windows_toggle_maximize(ctx); break;
    case GA_CLOSE: sl_windows_key_close(ctx); break;
    case GA_NEXT_WINDOW: sl_windows_key_next(ctx); break;
    case GA_APP_MANAGER: sl_launcher_key_toggle(ctx); break;
    case GA_NOTIFICATIONS: sl_notify_toggle_center(ctx); break;
    case GA_OPEN_APP:
        if (!sl_launcher_open_bundle(ctx, e->bundle)) printf("starlight: gesture: no app %s\n", e->bundle);
        break;
    default: break;
    }
}

// Where the trail ended: what it was, and that is done. A gesture's sign
// over the trail's middle; no gesture's under it (the design).
static void finish(sl_ctx_t *ctx, sl_input_frame_t *frame, int done) {
    trail_damage(ctx, g.x0, g.y0, g.x1, g.y1);
    if (!done) {
        printf("starlight: gesture: cancelled (%u points)\n", (unsigned)g.n);
        g.state = G_IDLE;
        g.n = 0;
        return;
    }
    if (!g_loaded) load();
    peos_gesture_shape_t shape;
    int shaped = peos_gesture_shape(g.pts, g.n, &shape);
    void *rec = recording_app();
    if (rec) {   // Settings records it: the shape to it, no action, no sign
        if (shaped) {
            char text[PEOS_GESTURE_TEXT_MAX];
            if (peos_gesture_format(&shape, text, sizeof(text))) sl_app_host_send_gesture(rec, text);
        }
        printf("starlight: gesture: recorded (%u points%s)\n", (unsigned)g.n, shaped ? "" : ", too short");
        g.state = G_IDLE;
        g.n = 0;
        return;
    }
    uint32_t alike = 0u;
    g.which = shaped ? peos_gesture_match(&shape, g_shapes, g_count, &alike) : -1;
    if (g.which >= 0) {
        char name[80];
        action_name(&g_list[g.which], name, sizeof(name));
        action_label(&g_list[g.which], g.label, sizeof(g.label));
        g.icon = action_icon(&g_list[g.which]);
        printf("starlight: gesture: %s (alike %u, %u points)\n", name, (unsigned)alike, (unsigned)g.n);
    } else
        printf("starlight: gesture: none (best %u, %u points)\n", (unsigned)alike, (unsigned)g.n);

    const slsk_font_t *f = sign_face(ctx);
    uint32_t tw = f ? sl_text_width(f, sign_text()) : 8u * (uint32_t)strlen(sign_text());
    g.sw = 12u + SIGN_ICON + 10u + tw + 18u;
    int32_t mid = (g.x0 + g.x1) / 2;
    g.sx = mid - (int32_t)g.sw / 2;
    g.sy = g.which >= 0 ? (g.y0 + g.y1) / 2 - (int32_t)SIGN_H / 2 : g.y1 + SIGN_BELOW;
    int32_t maxx = (int32_t)ctx->fb.width - (int32_t)g.sw - 8, maxy = (int32_t)ctx->fb.height - (int32_t)SIGN_H - 8;
    g.sx = max_i(8, min_i(g.sx, maxx));
    g.sy = max_i(8, min_i(g.sy, maxy));
    g.state = G_SHOWN;
    g.shown_ns = peos_time_ns();
    sign_damage(ctx);
    if (g.which >= 0) act(ctx, frame, &g_list[g.which]);
}

// The window in front records gestures (Settings): its userdata, or NULL.
static void *recording_app(void) {
    sl_window_t *w = sl_window_get_focused();
    if (!w || w->minimized || !w->task || !w->task->userdata) return NULL;
    return sl_app_host_gesture_record(w->task->userdata) ? w->task->userdata : NULL;
}

// The focused window keeps the gestures out: a game holding the pointer,
// an app with gestures=off.
static int gestures_here(void) {
    sl_window_t *w = sl_window_get_focused();
    if (!w || w->minimized || !w->task) return 1;
    if (w->task->userdata && sl_app_host_holds_pointer(w->task->userdata)) return 0;
    return !sl_windows_gestures_off(w);
}

int sl_gesture_input(sl_ctx_t *ctx, sl_input_frame_t *frame) {
    if (!ctx) return 0;
    int32_t cx = (int32_t)ctx->cursor_x, cy = (int32_t)ctx->cursor_y;
    if (g.state == G_DRAWING) {
        int end = sl_input_gesture_end();
        if (end) {
            finish(ctx, frame, end == 1);
            return 2;
        }
        int32_t lx = g.pts[2 * (g.n - 1)], ly = g.pts[2 * (g.n - 1) + 1];
        int32_t dx = cx - lx, dy = cy - ly;
        if (dx * dx + dy * dy >= POINT_STEP * POINT_STEP) {
            add_point(cx, cy);
            trail_damage(ctx, lx, ly, cx, cy);
        }
        return 1;
    }
    if (sl_input_caps_alone()) {
        if (g.state != G_ARMED) {
            if (!g_loaded) load();
            if (!g_enabled && !recording_app()) return 0;   // turned off in Settings
            if (g.state == G_SHOWN) hide(ctx);
            g.state = G_ARMED;
            g.ax = cx;
            g.ay = cy;
            return 0;
        }
        int32_t dx = cx - g.ax, dy = cy - g.ay;
        if (dx * dx + dy * dy > START_PX * START_PX && gestures_here()) {
            sl_input_caps_gesture();
            g.state = G_DRAWING;
            g.n = 0;
            add_point(g.ax, g.ay);
            add_point(cx, cy);
            trail_damage(ctx, g.ax, g.ay, cx, cy);
            printf("starlight: gesture: drawing\n");
            return 1;
        }
        return 0;
    }
    if (g.state == G_ARMED) g.state = G_IDLE;
    return 0;
}

void sl_gesture_tick(sl_ctx_t *ctx) {
    if (g.state == G_SHOWN && peos_time_ns() >= g.shown_ns + SIGN_SHOW_NS) hide(ctx);
}

void sl_gesture_wake(void) {
    if (g.state == G_SHOWN) sl_wake_at(g.shown_ns + SIGN_SHOW_NS);
}

static void draw_trail_rect(uint32_t cx, uint32_t cy, uint32_t cw, uint32_t ch, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    sl_clip_set(ctx, cx, cy, cw, ch);
    const sl_ui_color_t *neon = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    uint8_t night = sl_ui_runtime_night();
    int32_t x = (int32_t)cx, y = (int32_t)cy, w = (int32_t)cw, h = (int32_t)ch;
    if (g.state == G_DRAWING) {
        uint32_t ns = trail_segments();
        blend_segments(ctx, x, y, w, h, g_seg, ns, GLOW_R, 0.0f, neon->r, neon->g, neon->b, night ? 0.35f : 0.28f);
        blend_segments(ctx, x, y, w, h, g_seg, ns, CORE_R, 0.0f, neon->r, neon->g, neon->b, 1.0f);
        seg_t dot = { (float)g.pts[0], (float)g.pts[1], (float)g.pts[0], (float)g.pts[1] };
        blend_segments(ctx, x, y, w, h, &dot, 1u, DOT_R, 0.0f, neon->r, neon->g, neon->b, 1.0f);
    } else if (g.which >= 0) {   // shown, a gesture: the trail dimmed
        blend_segments(ctx, x, y, w, h, g_seg, trail_segments(), CORE_R, 0.0f, neon->r, neon->g, neon->b, 0.35f);
    } else {                     // no gesture: grey dots
        blend_segments(ctx, x, y, w, h, g_seg, trail_dots(), CORE_R, 0.0f, 0x8Au, 0x90u, 0xA0u, night ? 0.5f : 0.45f);
    }
}

static void draw_sign_rect(uint32_t cx, uint32_t cy, uint32_t cw, uint32_t ch, void *userdata) {
    sl_ctx_t *ctx = (sl_ctx_t *)userdata;
    sl_clip_set(ctx, cx, cy, cw, ch);
    int known = g.which >= 0;
    uint32_t x = (uint32_t)g.sx, y = (uint32_t)g.sy;
    sl_ui_ctx_surface(ctx, known ? SL_UI_SURF_NIGHT : SL_UI_SURF_RAISED, x, y, g.sw, SIGN_H, SIGN_H / 2u);
    // the icon: in a dark disc for a gesture, a raised one for none
    uint32_t ix = x + 12u, iy = y + (SIGN_H - SIGN_ICON) / 2u;
    const sl_ui_color_t *neon = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    const sl_ui_color_t *ink = sl_ui_runtime_color(SL_UI_COLOR_TEXT_PRIMARY);
    const sl_ui_color_t *muted = sl_ui_runtime_color(SL_UI_COLOR_TEXT_SECONDARY);
    float ox = (float)ix + 7.0f, oy = (float)iy + 7.0f;   // the 14 x 14 icon in the 28 disc
    seg_t s[12];
    uint32_t ns = 0;
    if (known) {
        seg_t disc = { (float)ix + 14.0f, (float)iy + 14.0f, (float)ix + 14.0f, (float)iy + 14.0f };
        blend_segments(ctx, (int32_t)cx, (int32_t)cy, (int32_t)cw, (int32_t)ch, &disc, 1u, 14.0f, 0.0f, 0x0Bu, 0x10u, 0x20u, 1.0f);
        for (int k = 0; k < GA_ICON_STROKES; k++) {
            const stroke_t *st = &g.icon[k];
            for (int i = 1; i < st->n && ns < 12u; i++)
                s[ns++] = (seg_t){ ox + st->p[2 * i - 2], oy + st->p[2 * i - 1], ox + st->p[2 * i], oy + st->p[2 * i + 1] };
        }
        blend_segments(ctx, (int32_t)cx, (int32_t)cy, (int32_t)cw, (int32_t)ch, s, ns, 0.9f, 0.0f, neon->r, neon->g, neon->b, 1.0f);
    } else {
        sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, ix, iy, SIGN_ICON, SIGN_ICON, SIGN_ICON / 2u);
        seg_t c = { ox + 7.0f, oy + 7.0f, ox + 7.0f, oy + 7.0f };
        blend_segments(ctx, (int32_t)cx, (int32_t)cy, (int32_t)cw, (int32_t)ch, &c, 1u, 0.8f, 5.5f, muted->r, muted->g, muted->b, 1.0f);
        s[0] = (seg_t){ ox + 7.0f, oy + 4.2f, ox + 7.0f, oy + 7.8f };
        s[1] = (seg_t){ ox + 7.0f, oy + 9.8f, ox + 7.0f, oy + 9.9f };
        blend_segments(ctx, (int32_t)cx, (int32_t)cy, (int32_t)cw, (int32_t)ch, s, 2u, 0.8f, 0.0f, muted->r, muted->g, muted->b, 1.0f);
    }
    const slsk_font_t *f = sign_face(ctx);
    if (!f) return;
    sl_target_t t = sl_target_from_ctx(ctx);
    int32_t base = (int32_t)(y + SIGN_H / 2u) + (f->ascent - f->descent) / 2;
    uint8_t tr = known ? 0xE8u : ink->r, tg = known ? 0xF4u : ink->g, tb = known ? 0xFFu : ink->b;
    sl_text_draw(&t, f, (int32_t)(ix + SIGN_ICON + 10u), base, sign_text(), tr, tg, tb);
}

// A gesture's shape drawn in a box of an app (SLUI GESTURE, Settings): the
// larger side of the shape 80% of the height for the small one, 55% for the
// big ones, centred; the trails in the theme's neon, as on the desktop.
void sl_gesture_draw_shape(sl_ctx_t *ctx, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t style,
                           const uint8_t rgb[3], const char *text) {
    peos_gesture_shape_t s;
    if (!ctx || !rgb || !text || w < 4u || h < 4u || !peos_gesture_parse(text, &s)) return;
    float size = (float)h * (style == SL_GESTURE_SHAPE_SMALL ? 0.8f : 0.55f);
    if (size > (float)w * 0.8f) size = (float)w * 0.8f;
    float k = size / 2000.0f, mx = (float)x + (float)w / 2.0f, my = (float)y + (float)h / 2.0f;
    float px[PEOS_GESTURE_POINTS], py[PEOS_GESTURE_POINTS];
    for (int i = 0; i < PEOS_GESTURE_POINTS; i++) {
        px[i] = mx + (float)s.xy[2 * i] * k;
        py[i] = my + (float)s.xy[2 * i + 1] * k;
    }
    seg_t seg[PEOS_GESTURE_POINTS + 2];
    uint32_t ns = 0u;
    int32_t cx = 0, cy = 0, cw = (int32_t)ctx->fb.width, ch = (int32_t)ctx->fb.height;
    if (ctx->clip_enabled) {
        cx = (int32_t)ctx->clip_x;
        cy = (int32_t)ctx->clip_y;
        cw = (int32_t)ctx->clip_w;
        ch = (int32_t)ctx->clip_h;
    }
    if (style == SL_GESTURE_SHAPE_GREY) {   // a dot every DOTS_EVERY pixels
        float to_next = 0.0f;
        for (int i = 1; i < PEOS_GESTURE_POINTS && ns < PEOS_GESTURE_POINTS + 2u; i++) {
            float ax = px[i - 1], ay = py[i - 1], bx = px[i], by = py[i];
            float len = sqrt_f((bx - ax) * (bx - ax) + (by - ay) * (by - ay)), at = to_next;
            while (at <= len && ns < PEOS_GESTURE_POINTS + 2u) {
                float t = len > 0.0f ? at / len : 0.0f;
                seg[ns++] = (seg_t){ ax + t * (bx - ax), ay + t * (by - ay), ax + t * (bx - ax), ay + t * (by - ay) };
                at += DOTS_EVERY;
            }
            to_next = at - len;
        }
        blend_segments(ctx, cx, cy, cw, ch, seg, ns, CORE_R, 0.0f, rgb[0], rgb[1], rgb[2], 1.0f);
        return;
    }
    for (int i = 1; i < PEOS_GESTURE_POINTS; i++) seg[ns++] = (seg_t){ px[i - 1], py[i - 1], px[i], py[i] };
    seg_t dot = { px[0], py[0], px[0], py[0] };
    if (style == SL_GESTURE_SHAPE_SMALL) {   // a line 1.8 px wide, a dot where it starts
        blend_segments(ctx, cx, cy, cw, ch, seg, ns, 0.9f, 0.0f, rgb[0], rgb[1], rgb[2], 1.0f);
        blend_segments(ctx, cx, cy, cw, ch, &dot, 1u, 2.4f, 0.0f, rgb[0], rgb[1], rgb[2], 1.0f);
        return;
    }
    // the trail, in the theme's neon as on the desktop: its glow, the line,
    // the dot where it starts
    const sl_ui_color_t *neon = sl_ui_runtime_color(SL_UI_COLOR_NEON);
    const uint8_t trail_rgb[3] = { neon->r, neon->g, neon->b };
    rgb = trail_rgb;
    if (style == SL_GESTURE_SHAPE_ARROW && !s.loop) {   // the end: an arrow's head (10 px back, 10 aside)
        float dx = px[PEOS_GESTURE_POINTS - 1] - px[PEOS_GESTURE_POINTS - 4];
        float dy = py[PEOS_GESTURE_POINTS - 1] - py[PEOS_GESTURE_POINTS - 4];
        float len = sqrt_f(dx * dx + dy * dy);
        if (len > 0.5f) {
            dx /= len;
            dy /= len;
            float ex = px[PEOS_GESTURE_POINTS - 1], ey = py[PEOS_GESTURE_POINTS - 1];
            seg[ns++] = (seg_t){ ex - 10.0f * dx - 10.0f * dy, ey - 10.0f * dy + 10.0f * dx, ex, ey };
            seg[ns++] = (seg_t){ ex - 10.0f * dx + 10.0f * dy, ey - 10.0f * dy - 10.0f * dx, ex, ey };
        }
    }
    uint32_t glow_n = style == SL_GESTURE_SHAPE_ARROW && !s.loop ? (uint32_t)(PEOS_GESTURE_POINTS - 1) : ns;
    blend_segments(ctx, cx, cy, cw, ch, seg, glow_n, GLOW_R, 0.0f, rgb[0], rgb[1], rgb[2],
                   sl_ui_runtime_night() ? 0.35f : 0.28f);
    blend_segments(ctx, cx, cy, cw, ch, seg, ns, CORE_R, 0.0f, rgb[0], rgb[1], rgb[2], 1.0f);
    blend_segments(ctx, cx, cy, cw, ch, &dot, 1u, 6.0f, 0.0f, rgb[0], rgb[1], rgb[2], 1.0f);
}

void sl_gesture_render(sl_ctx_t *ctx) {
    if (!ctx || (g.state != G_DRAWING && g.state != G_SHOWN) || !g.n) return;
    int32_t x0 = max_i(0, g.x0 - MARGIN), y0 = max_i(0, g.y0 - MARGIN);
    sl_dirty_for_each_intersection((uint32_t)x0, (uint32_t)y0, (uint32_t)(g.x1 + MARGIN - x0 + 1),
                                   (uint32_t)(g.y1 + MARGIN - y0 + 1), draw_trail_rect, ctx);
    if (g.state == G_SHOWN) {
        int32_t sx = max_i(0, g.sx - (int32_t)SIGN_SHADOW), sy = max_i(0, g.sy - (int32_t)SIGN_SHADOW);
        sl_dirty_for_each_intersection((uint32_t)sx, (uint32_t)sy, g.sw + 2u * SIGN_SHADOW, SIGN_H + 2u * SIGN_SHADOW,
                                       draw_sign_rect, ctx);
    }
    sl_clip_clear(ctx);
}
