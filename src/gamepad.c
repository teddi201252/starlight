// Game controllers for the apps (docs/gamepad-plan.md, phase 5): see gamepad.h.
#include "gamepad.h"
#include "app_host.h"

#include "energy.h"
#include "i18n.h"
#include "notify.h"
#include "starlight_internal.h"
#include "peos/gamepad.h"
#include "peos/peos.h"

#include <stdio.h>
#include <string.h>

#define SL_PAD_LISTENERS 32u
#define SL_PAD_READ_MAX 32u

typedef struct {
    uint8_t present;
    uint8_t kind;
    uint32_t seq;
    peos_gamepad_info_t info;
    peos_gamepad_state_t state;
} sl_pad_slot_t;

static int64_t g_fd = -1;
static sl_pad_slot_t g_slots[PEOS_GAMEPAD_MAX];
static void *g_listeners[SL_PAD_LISTENERS];   // the apps that said "GAMEPAD 1"
static uint8_t g_announced[SL_PAD_LISTENERS]; // the slots each one was told are there
static void *g_active;    // the app whose window is the active one (listening or not)
static void *g_target;    // g_active, when it listens: who gets the records
static uint32_t g_rumbled;   // the slots g_target made vibrate
static uint32_t g_wakes;     // frames the descriptor had something for (the log of "HOST GAMEPAD")
// The Guide button is Starlight's (docs/gamepad-desktop-plan.md, question 1,
// phase 3): never sent to an app; pressed, it opens or closes the panel
// (guide.c). While the panel is open no app gets the controllers.
static uint8_t g_seen_first;     // the controllers that were there at the start: read
static uint8_t g_news;           // the slots connected since, not told yet (sl_gamepad_notify)
static uint32_t g_guide_prev;   // the slots whose Guide was down
static uint8_t g_guide_pressed;
static uint8_t g_panel;
static uint8_t g_lit;           // the slots whose press only lit the dark screen: nobody gets it until let go
// The keyboard on the screen (osk.c; phase 4): while it is open B, X and
// Menu are Backspace, Space and Enter; LT and Y are its own.
static uint8_t g_osk;
static uint8_t g_osk_shift, g_osk_hide;
static uint8_t g_lt_down[PEOS_GAMEPAD_MAX];
static uint8_t g_rt_down[PEOS_GAMEPAD_MAX];
static uint8_t g_osk_talk;        // R2 on the keyboard: 1 pressed (dictate), 2 let go (stop)
static uint8_t g_pad_last;   // the last command came from a controller (not the mouse, not the keys)
// Artemis shown (artemis.c; phase 5): no pointer, the left stick moves
// the choice as the cross does; LB and RB change its category.
static uint8_t g_hub;
// Settings, Controller, "swap" (settings.cfg pad_swap_ab=1; docs/gamepad-
// desktop-plan.md, question 2): on Starlight's own pieces the key on the
// right confirms and the one under goes back. The apps get the keys as they are.
static uint8_t g_swap;
static int8_t g_hub_stick = -1;   // the direction the left stick is held in, -1
static int8_t g_lbrb;
#define SL_PAD_HUB_ON 20000
#define SL_PAD_HUB_OFF 12000

// --- The desktop (docs/gamepad-desktop-plan.md, phase 1) --------------------
// When no app in front listens, the controllers are a mouse and some keys:
// the left stick moves the pointer, A clicks and X is the right button (the
// pointer mode); the cross hides the pointer (the keys mode) and either
// moves a ring on Starlight's pieces (phase 2, focus.h: A a click there, X
// and Menu the right button) or goes to the app in front (the arrows, A
// Enter); LB and RB swap the two, Y opens the app manager. B is Esc, the
// right stick the wheel. The left stick moved shows the pointer again, so
// does the mouse.
// The keys go through Starlight's keyboard (its repeat included): the frame
// takes them in sl_gamepad_desk_take, with the pointer's motion.

#define SL_PAD_DEAD 8000          // the sticks' dead zone (of 32767)
#define SL_PAD_PTR_PX_S 1400u     // the pointer at full tilt, pixels a second
#define SL_PAD_WHEEL_S 14u        // the wheel at full tilt, notches a second
#define SL_PAD_KEYQ 64u

typedef struct {
    uint32_t prev;          // the buttons last seen for the desktop
    uint8_t a_click;        // A went down as a click (pointer mode): its release is the button's
    uint8_t x_click;        // X or Menu went down as the right button
    uint8_t osk_held;       // the keys it holds on the keyboard on the screen (bits of k_osk_keys)
    int16_t sticks[4];
} sl_pad_desk_slot_t;

static const struct { uint32_t bit; uint16_t key; const char *name; } k_osk_keys[] = {
    {PEOS_GAMEPAD_BTN_B, PEOS_KEY_BACKSPACE, "delete"}, {PEOS_GAMEPAD_BTN_X, PEOS_KEY_SPACE, "space"},
    {PEOS_GAMEPAD_BTN_MENU, PEOS_KEY_ENTER, "enter"},
};

static sl_pad_desk_slot_t g_desk[PEOS_GAMEPAD_MAX];
static peos_input_event_t g_keyq[SL_PAD_KEYQ];
static uint32_t g_keyq_n;
static uint8_t g_desk_buttons;    // the mouse buttons the controllers hold (1 left, 2 right)
// Their changes, one a frame (a press and its release read together are still a click).
static uint8_t g_btnq[16];
static uint32_t g_btnq_n;
static uint8_t g_btn_frame;       // what the frames see now
static uint8_t g_keys_mode;       // the cross was used last: the pointer hidden
static uint8_t g_log_mode = 0xFFu;
static uint64_t g_move_ns;        // the pointer and the wheel are worked out up to here
static int64_t g_acc_x, g_acc_y;  // what is left of a pixel, in 1/65536
static int64_t g_acc_wy;          // what is left of a notch, in 1/65536
static uint8_t g_moving;          // a stick out of its dead zone
static uint8_t g_was_moving;      // the left stick was (its stop is logged)
static uint8_t g_busy;            // something was pressed or moved since the last "still"
static uint8_t g_log_pos;         // sl_gamepad_desk_take: tell the pointer's position

// Phase 2 (focus.h): in the keys mode the cross either moves the ring on
// Starlight's pieces (A a click there, X and Menu the right button) or goes
// to the app in front (the arrows, A Enter). LB and RB swap the two; with no
// window, or a menu or the app manager open, it is the ring.
static uint8_t g_ring_user;       // the user's choice: 1 the ring, 0 the app
static uint8_t g_ring;            // what holds now (worked out each frame, sl_gamepad_desk_take)
static uint8_t g_navq[16];        // the cross's presses for the ring, 0 up 1 down 2 left 3 right
static uint32_t g_navq_n;
static int8_t g_nav_held = -1;    // a direction held: it repeats
static uint64_t g_nav_next_ns;
static uint8_t g_toggle_ring;     // LB or RB pressed: swap at the next frame
static uint8_t g_want_manager;    // Y pressed: the app manager opens or closes
static uint8_t g_want_app_menu;   // Menu on the app in front: its menu from the dock
static uint8_t g_mode_known;      // the keys mode just began: ring or app to be decided
#define SL_PAD_NAV_DELAY_NS 350000000ull
#define SL_PAD_NAV_EVERY_NS 110000000ull

void sl_gamepad_init(void) {
    memset(g_slots, 0, sizeof(g_slots));
    g_fd = peos_gamepad_open();
    if (g_fd < 0) printf("starlight: no game controllers (gamepad: %lld)\n", (long long)g_fd);
}

void sl_gamepad_shutdown(void) {
    if (g_fd >= 0) (void)peos_fclose((uint64_t)g_fd);
    g_fd = -1;
}

int64_t sl_gamepad_fd(void) {
    return g_fd;
}

void sl_gamepad_wake(void) {
    if (g_fd >= 0) sl_wake_fd(g_fd);
    // The desktop's part: keys not taken yet, or a stick that moves the pointer.
    if (g_keyq_n || g_log_pos || g_btnq_n || g_navq_n || g_toggle_ring || g_want_manager || g_guide_pressed ||
        g_osk_shift || g_osk_hide || g_lbrb || g_want_app_menu || g_osk_talk)
        sl_wake_at(peos_time_ns());
    else if (g_nav_held >= 0 && g_ring && !g_target) sl_wake_at(g_nav_next_ns);
    else if (g_moving && !g_target) sl_wake_at(peos_time_ns() + 16000000ull);
}

static int sl_pad_listens(const void *app) {
    for (uint32_t i = 0u; app && i < SL_PAD_LISTENERS; i++) {
        if (g_listeners[i] == app) return 1;
    }
    return 0;
}

static uint8_t *sl_pad_announced(const void *app) {
    for (uint32_t i = 0u; app && i < SL_PAD_LISTENERS; i++) {
        if (g_listeners[i] == app) return &g_announced[i];
    }
    return NULL;
}

static void sl_pad_send(void *app, const char *line, int n) {
    if (app && n > 0) sl_app_host_gamepad_line(app, line, (size_t)n);
}

static void sl_pad_send_connect(void *app, uint32_t slot) {
    const sl_pad_slot_t *s = &g_slots[slot];
    char name[sizeof(s->info.name)];
    size_t k = 0u;
    for (; k + 1u < sizeof(name) && s->info.name[k]; k++) {
        char c = s->info.name[k];
        name[k] = (c < ' ' || c == 0x7F) ? ' ' : c;   // one line
    }
    name[k] = '\0';
    char line[128];
    int n = snprintf(line, sizeof(line), "@SLUI EVENT GAMEPAD %u %u %u %u %u %u %u %u %s\n",
                     (unsigned)PEOS_GAMEPAD_CONNECT, (unsigned)slot, (unsigned)s->kind, (unsigned)s->info.vendor,
                     (unsigned)s->info.product, (unsigned)s->info.bus, (unsigned)s->info.flags,
                     (unsigned)s->info.battery, name);
    if (n > 0 && (size_t)n < sizeof(line)) sl_pad_send(app, line, n);
    uint8_t *a = sl_pad_announced(app);
    if (a) *a |= (uint8_t)(1u << slot);
}

static void sl_pad_send_state(void *app, uint32_t slot, const peos_gamepad_state_t *st) {
    const sl_pad_slot_t *s = &g_slots[slot];
    char line[160];
    int n = snprintf(line, sizeof(line), "@SLUI EVENT GAMEPAD %u %u %u %u %u %u %u %u %u %u %u\n",
                     (unsigned)PEOS_GAMEPAD_STATE, (unsigned)slot, (unsigned)s->kind, (unsigned)s->seq,
                     (unsigned)(st->buttons & ~PEOS_GAMEPAD_BTN_GUIDE), (unsigned)((int32_t)st->sticks[0] + 32768),
                     (unsigned)((int32_t)st->sticks[1] + 32768), (unsigned)((int32_t)st->sticks[2] + 32768),
                     (unsigned)((int32_t)st->sticks[3] + 32768), (unsigned)st->triggers[0],
                     (unsigned)st->triggers[1]);
    if (n > 0 && (size_t)n < sizeof(line)) sl_pad_send(app, line, n);
}

static void sl_pad_send_disconnect(void *app, uint32_t slot) {
    char line[48];
    int n = snprintf(line, sizeof(line), "@SLUI EVENT GAMEPAD %u %u\n", (unsigned)PEOS_GAMEPAD_DISCONNECT,
                     (unsigned)slot);
    if (n > 0 && (size_t)n < sizeof(line)) sl_pad_send(app, line, n);
    uint8_t *a = sl_pad_announced(app);
    if (a) *a &= (uint8_t)~(1u << slot);
}

static void sl_pad_rumble_cmd(uint32_t slot, uint16_t low, uint16_t high, uint16_t lt, uint16_t rt, uint32_t ms) {
    if (g_fd < 0 || slot >= PEOS_GAMEPAD_MAX) return;
    peos_gamepad_cmd_t c;
    memset(&c, 0, sizeof(c));
    c.type = PEOS_GAMEPAD_CMD_RUMBLE;
    c.slot = (uint8_t)slot;
    c.low = low;
    c.high = high;
    c.left_trigger = lt;
    c.right_trigger = rt;
    c.duration_ms = ms;
    (void)peos_fwrite((uint64_t)g_fd, &c, sizeof(c));
}

// The vibrations of the app that was the target, stopped.
static void sl_pad_stop_rumbles(void) {
    for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) {
        if (g_rumbled & (1u << i)) sl_pad_rumble_cmd(i, 0u, 0u, 0u, 0u, 0u);
    }
    g_rumbled = 0u;
}

// Who gets the records now: the old one let go (everything released, its
// vibrations stopped), the new one told what is there.
static void sl_pad_desk_release_all(void);
static void sl_pad_desk_adopt(void);

static void sl_pad_retarget(void) {
    void *next = (!g_panel && g_active && sl_pad_listens(g_active)) ? g_active : NULL;
    if (next == g_target) return;
    if (!g_target && next) sl_pad_desk_release_all();   // the app takes them: nothing stays held
    if (g_target && !next) sl_pad_desk_adopt();        // back to the desktop: held buttons wait for a new press
    void *old = g_target;
    g_target = next;
    if (old) {
        peos_gamepad_state_t rest;
        memset(&rest, 0, sizeof(rest));
        for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) {
            if (g_slots[i].present) sl_pad_send_state(old, i, &rest);
        }
        sl_pad_stop_rumbles();
    }
    if (next) {
        for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) {
            const uint8_t *a = sl_pad_announced(next);
            // Gone while the app was in the background: it is told now.
            if (!g_slots[i].present && a && (*a & (1u << i))) sl_pad_send_disconnect(next, i);
            if (!g_slots[i].present) continue;
            sl_pad_send_connect(next, i);
            sl_pad_send_state(next, i, &g_slots[i].state);
        }
    }
}


// --- The desktop ------------------------------------------------------------

static void sl_pad_key(uint16_t code, uint8_t pressed) {
    if (g_keyq_n >= SL_PAD_KEYQ) return;
    peos_input_event_t *e = &g_keyq[g_keyq_n++];
    memset(e, 0, sizeof(*e));
    e->code = code;
    e->pressed = pressed;
    e->time_ns = peos_time_ns();
}

static void sl_pad_set_mode(uint8_t keys) {
    g_keys_mode = keys;
    if (g_log_mode != keys) {
        g_log_mode = keys;
        printf("starlight: pad: %s\n", keys ? "keys (pointer hidden)" : "pointer (pointer shown)");
    }
}

// Where the motion of the sticks is worked out to: now, with the speeds they had.
static void sl_pad_desk_integrate(uint64_t now) {
    if (!g_move_ns || now <= g_move_ns) {
        if (!g_move_ns) g_move_ns = now;
        return;
    }
    uint64_t dt = now - g_move_ns;
    if (dt > 100000000ull) dt = 100000000ull;   // a frame that came late does not throw the pointer
    g_move_ns = now;
    for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) {
        if (!g_slots[i].present) continue;
        for (uint32_t ax = 0u; ax < 4u; ax++) {
            int32_t v = g_desk[i].sticks[ax];
            int32_t m = v < 0 ? -v : v;
            if (m <= SL_PAD_DEAD) continue;
            // 0..65536 past the dead zone, squared: slow and precise near the centre
            int64_t d = ((int64_t)(m - SL_PAD_DEAD) << 16) / (32767 - SL_PAD_DEAD);
            if (d > 65536) d = 65536;
            d = (d * d) >> 16;
            int64_t per_s = ax < 2u ? (int64_t)SL_PAD_PTR_PX_S : (int64_t)SL_PAD_WHEEL_S;
            int64_t step = d * per_s * (int64_t)dt / 1000000000ll;   // in 1/65536
            if (v < 0) step = -step;
            if (ax == 0u) g_acc_x += step;
            else if (ax == 1u) g_acc_y += step;
            else if (ax == 3u) g_acc_wy -= step;   // up is the wheel forwards
        }
    }
}

static uint8_t sl_pad_any_moving(void) {
    for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) {
        if (!g_slots[i].present) continue;
        for (uint32_t ax = 0u; ax < 4u; ax++) {
            if (ax == 2u) continue;   // the right stick across: nothing yet
            int32_t v = g_desk[i].sticks[ax];
            if (v > SL_PAD_DEAD || v < -SL_PAD_DEAD) return 1u;
        }
    }
    return 0u;
}

static uint8_t sl_pad_left_moving(void) {
    for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) {
        if (!g_slots[i].present) continue;
        for (uint32_t ax = 0u; ax < 2u; ax++) {
            int32_t v = g_desk[i].sticks[ax];
            if (v > SL_PAD_DEAD || v < -SL_PAD_DEAD) return 1u;
        }
    }
    return 0u;
}

static void sl_pad_desk_state(uint32_t slot, const peos_gamepad_state_t *st) {
    sl_pad_desk_slot_t *d = &g_desk[slot];
    uint64_t now = peos_time_ns();
    sl_pad_desk_integrate(now);   // the old speeds up to now, the new ones from here
    for (uint32_t ax = 0u; ax < 4u; ax++) d->sticks[ax] = st->sticks[ax];
    g_moving = sl_pad_any_moving();
    uint8_t left = g_hub ? 0u : sl_pad_left_moving();
    if (g_hub) {   // the left stick: a press of the cross in its direction, repeated while held
        int32_t lx = st->sticks[PEOS_GAMEPAD_AXIS_LX], ly = st->sticks[PEOS_GAMEPAD_AXIS_LY];
        int32_t ax = lx < 0 ? -lx : lx, ay = ly < 0 ? -ly : ly;
        int32_t mag = ax > ay ? ax : ay;
        int8_t dir = g_hub_stick;
        if (mag > SL_PAD_HUB_ON) dir = (int8_t)(ax > ay ? (lx > 0 ? 3 : 2) : (ly > 0 ? 1 : 0));
        else if (mag < SL_PAD_HUB_OFF) dir = -1;
        if (dir != g_hub_stick) {
            if (g_nav_held == g_hub_stick) g_nav_held = -1;
            g_hub_stick = dir;
            if (dir >= 0) {
                if (!g_keys_mode) {
                    sl_pad_set_mode(1u);
                    g_mode_known = 0u;
                }
                if (g_navq_n < sizeof(g_navq)) g_navq[g_navq_n++] = (uint8_t)dir;
                g_nav_held = dir;
                g_nav_next_ns = now + SL_PAD_NAV_DELAY_NS;
                g_busy = 1u;
                g_pad_last = 1u;
            }
        }
    }
    if (left) {
        sl_pad_set_mode(0u);
        g_was_moving = 1u;
        g_busy = 1u;
    } else if (g_was_moving) {
        g_was_moving = 0u;
        g_log_pos = 1u;   // the frame tells where the pointer stopped
    }
    if (g_moving) g_busy = 1u;

    uint32_t now_b = st->buttons, was = d->prev;
    if (g_swap) {   // A and B change places
        uint32_t ab = now_b & (PEOS_GAMEPAD_BTN_A | PEOS_GAMEPAD_BTN_B);
        now_b &= ~(uint32_t)(PEOS_GAMEPAD_BTN_A | PEOS_GAMEPAD_BTN_B);
        if (ab & PEOS_GAMEPAD_BTN_A) now_b |= PEOS_GAMEPAD_BTN_B;
        if (ab & PEOS_GAMEPAD_BTN_B) now_b |= PEOS_GAMEPAD_BTN_A;
    }
    uint32_t down = now_b & ~was, up = was & ~now_b;
    d->prev = now_b;
    if (down | up) g_busy = 1u;
    if (down | up || left) g_pad_last = 1u;
    {
        uint8_t lt = st->triggers[PEOS_GAMEPAD_TRIGGER_L] > 32768u ? 1u : 0u;
        if (lt && !g_lt_down[slot]) {
            g_pad_last = 1u;
            if (g_osk) g_osk_shift = 1u;
        }
        g_lt_down[slot] = lt;
        uint8_t rt = st->triggers[PEOS_GAMEPAD_TRIGGER_R] > 32768u ? 1u : 0u;
        if (rt != g_rt_down[slot]) {   // held: the keyboard dictates; let go: it stops
            g_pad_last = 1u;
            if (g_osk) g_osk_talk = rt ? 1u : 2u;
        }
        g_rt_down[slot] = rt;
    }
    // What it held on the keyboard on the screen, let go: also when the
    // keyboard closed meanwhile (Enter opened an app: it repeated for good).
    for (uint32_t i = 0u; i < 3u; i++) {
        if (!(up & k_osk_keys[i].bit) || !(d->osk_held & (1u << i))) continue;
        sl_pad_key(k_osk_keys[i].key, 0u);
        d->osk_held &= (uint8_t)~(1u << i);
        up &= ~k_osk_keys[i].bit;
    }
    if (g_osk) {   // the keyboard on the screen: these buttons are its keys
        for (uint32_t i = 0u; i < 3u; i++) {
            if (!(down & k_osk_keys[i].bit)) continue;
            sl_pad_key(k_osk_keys[i].key, 1u);
            d->osk_held |= (uint8_t)(1u << i);
            printf("starlight: osk: pad %s\n", k_osk_keys[i].name);   // the tests (the key's own line is the drawn key's)
        }
        if (down & PEOS_GAMEPAD_BTN_Y) g_osk_hide = 1u;
        down &= ~(uint32_t)(PEOS_GAMEPAD_BTN_B | PEOS_GAMEPAD_BTN_X | PEOS_GAMEPAD_BTN_MENU | PEOS_GAMEPAD_BTN_Y);
        up &= ~(uint32_t)(PEOS_GAMEPAD_BTN_B | PEOS_GAMEPAD_BTN_X | PEOS_GAMEPAD_BTN_MENU | PEOS_GAMEPAD_BTN_Y);
    }
    static const struct { uint32_t bit; uint16_t key; } arrows[] = {
        {PEOS_GAMEPAD_BTN_UP, PEOS_KEY_UP}, {PEOS_GAMEPAD_BTN_DOWN, PEOS_KEY_DOWN},
        {PEOS_GAMEPAD_BTN_LEFT, PEOS_KEY_LEFT}, {PEOS_GAMEPAD_BTN_RIGHT, PEOS_KEY_RIGHT},
    };
    if ((down & (PEOS_GAMEPAD_BTN_UP | PEOS_GAMEPAD_BTN_DOWN | PEOS_GAMEPAD_BTN_LEFT | PEOS_GAMEPAD_BTN_RIGHT |
                 PEOS_GAMEPAD_BTN_LB | PEOS_GAMEPAD_BTN_RB)) && !g_keys_mode) {
        sl_pad_set_mode(1u);
        g_mode_known = 0u;   // the frame decides: the ring, or the app in front
    }
    for (uint32_t i = 0u; i < 4u; i++) {
        if (down & arrows[i].bit) {
            if (g_ring || !g_mode_known) {
                if (g_navq_n < sizeof(g_navq)) g_navq[g_navq_n++] = (uint8_t)i;
                g_nav_held = (int8_t)i;
                g_nav_next_ns = now + SL_PAD_NAV_DELAY_NS;
            } else {
                sl_pad_key(arrows[i].key, 1u);
            }
        }
        if (up & arrows[i].bit) {
            if (g_nav_held == (int8_t)i) g_nav_held = -1;
            sl_pad_key(arrows[i].key, 0u);   // a release without its press is nothing
        }
    }
    if (down & PEOS_GAMEPAD_BTN_A) {
        d->a_click = (!g_keys_mode || g_ring) ? 1u : 0u;
        if (d->a_click) g_desk_buttons |= 1u;
        else sl_pad_key(PEOS_KEY_ENTER, 1u);
    }
    if (up & PEOS_GAMEPAD_BTN_A) {
        if (d->a_click) g_desk_buttons &= (uint8_t)~1u;
        else sl_pad_key(PEOS_KEY_ENTER, 0u);
    }
    if (down & (PEOS_GAMEPAD_BTN_X | PEOS_GAMEPAD_BTN_MENU)) {
        d->x_click = (!g_keys_mode || g_ring) ? 1u : 0u;
        if (d->x_click) g_desk_buttons |= 2u;
        // the cross on the app: Menu opens the app's menu (the one of its
        // dock tile, the same for every app: plan, question 13)
        else if ((down & PEOS_GAMEPAD_BTN_MENU) && !g_hub) g_want_app_menu = 1u;
    }
    if ((up & (PEOS_GAMEPAD_BTN_X | PEOS_GAMEPAD_BTN_MENU)) &&
        !(now_b & (PEOS_GAMEPAD_BTN_X | PEOS_GAMEPAD_BTN_MENU)) && d->x_click) {
        d->x_click = 0u;
        g_desk_buttons &= (uint8_t)~2u;
    }
    if (down & PEOS_GAMEPAD_BTN_B) sl_pad_key(PEOS_KEY_ESC, 1u);
    if (up & PEOS_GAMEPAD_BTN_B) sl_pad_key(PEOS_KEY_ESC, 0u);
    if (g_hub && (down & (PEOS_GAMEPAD_BTN_LB | PEOS_GAMEPAD_BTN_RB))) g_lbrb = (down & PEOS_GAMEPAD_BTN_RB) ? 1 : -1;
    else if (down & (PEOS_GAMEPAD_BTN_LB | PEOS_GAMEPAD_BTN_RB)) g_toggle_ring = 1u;
    if (down & PEOS_GAMEPAD_BTN_Y) g_want_manager = 1u;
    if (down & PEOS_GAMEPAD_BTN_A) printf("starlight: pad: A (%s)\n", d->a_click ? "click" : "Enter");
    uint8_t last = g_btnq_n ? g_btnq[g_btnq_n - 1u] : g_btn_frame;
    if (g_desk_buttons != last && g_btnq_n < sizeof(g_btnq)) g_btnq[g_btnq_n++] = g_desk_buttons;

    // Everything let go after some use: in the log, with how often the
    // controllers woke Starlight (a test checks that a still one wakes nothing).
    uint32_t held = 0u;
    for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) held |= g_desk[i].prev;
    if (g_busy && !held && !g_moving) {
        g_busy = 0u;
        printf("starlight: pad: still (wakes %u)\n", (unsigned)g_wakes);
    }
}

// Whatever the desktop holds, let go (an app takes the controllers).
static void sl_pad_desk_release_all(void) {
    for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) {
        peos_gamepad_state_t rest;
        memset(&rest, 0, sizeof(rest));
        if (g_desk[i].prev || g_desk[i].sticks[0] || g_desk[i].sticks[1] || g_desk[i].sticks[3])
            sl_pad_desk_state(i, &rest);
    }
}

// The desktop gets the controllers back: what is held now counts as already
// pressed (its release does nothing), the sticks as they are.
static void sl_pad_desk_adopt(void) {
    for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) {
        g_desk[i].prev = g_slots[i].present ? g_slots[i].state.buttons : 0u;
        g_desk[i].a_click = 0u;
        for (uint32_t ax = 0u; ax < 4u; ax++) g_desk[i].sticks[ax] = g_slots[i].present ? g_slots[i].state.sticks[ax] : 0;
    }
    g_move_ns = peos_time_ns();
    g_moving = sl_pad_any_moving();
}

// The ring or the app, worked out once a frame (gamepad.h).
void sl_gamepad_desk_ring(int has_window, int modal, int focus_changed, uint8_t *dirs, uint32_t *ndirs,
                          uint8_t *want_manager) {
    uint64_t now = peos_time_ns();
    *ndirs = 0u;
    *want_manager = g_want_manager;
    g_want_manager = 0u;
    if (g_target) {   // an app listens: the controllers are its own
        g_ring = 0u;
        g_navq_n = 0u;
        g_nav_held = -1;
        return;
    }
    if (!g_mode_known) {
        g_ring_user = has_window ? 0u : 1u;   // the cross goes first where it can do something
        g_mode_known = 1u;
        g_toggle_ring = 0u;
    }
    if (g_toggle_ring) {
        g_toggle_ring = 0u;
        if (!modal) g_ring_user = has_window ? (uint8_t)!g_ring_user : 1u;
    }
    // Starlight's piece clicked brought a window to the front: the cross goes into it
    if (g_ring && !modal && focus_changed && has_window) g_ring_user = 0u;
    uint8_t ring = g_keys_mode && (modal || g_ring_user || !has_window) ? 1u : 0u;
    static uint8_t logged = 0xFFu;
    if (!g_keys_mode) logged = 0xFFu;
    else if (ring != logged) {
        logged = ring;
        printf("starlight: pad: cross on %s\n", ring ? "Starlight (the ring)" : "the app");
    }
    g_ring = ring;
    if (!g_ring) {
        // Presses kept while it was not known where they go: to the app,
        // as arrows (a press with its release, unless still held).
        static const uint16_t keys[4] = { PEOS_KEY_UP, PEOS_KEY_DOWN, PEOS_KEY_LEFT, PEOS_KEY_RIGHT };
        for (uint32_t i = 0u; i < g_navq_n; i++) {
            sl_pad_key(keys[g_navq[i]], 1u);
            if (g_nav_held != (int8_t)g_navq[i]) sl_pad_key(keys[g_navq[i]], 0u);
        }
        g_navq_n = 0u;
        g_nav_held = -1;
        return;
    }
    if (g_nav_held >= 0 && now >= g_nav_next_ns && g_navq_n < sizeof(g_navq)) {
        g_navq[g_navq_n++] = (uint8_t)g_nav_held;   // held: again
        g_nav_next_ns = now + SL_PAD_NAV_EVERY_NS;
    }
    for (uint32_t i = 0u; i < g_navq_n; i++) dirs[i] = g_navq[i];
    *ndirs = g_navq_n;
    g_navq_n = 0u;
}

int sl_gamepad_take_app_menu(void) {
    int m = g_want_app_menu;
    g_want_app_menu = 0u;
    return m;
}

int sl_gamepad_take_guide(void) {
    int g = g_guide_pressed;
    g_guide_pressed = 0u;
    if (g) {   // the panel is for the cross: the ring, no pointer
        sl_pad_set_mode(1u);
        g_mode_known = 0u;
    }
    return g;
}

void sl_gamepad_set_panel(int open) {
    if ((uint8_t)(open ? 1u : 0u) == g_panel) return;
    g_panel = open ? 1u : 0u;
    sl_pad_retarget();   // the app in front lets go (all released, vibration stopped), and gets them back
}

// "Controller 1 · Bluetooth · 94%": the first one there, for the panel.
int sl_gamepad_describe(char *out, size_t cap, const char *fmt_battery, const char *name, const char *bt,
                        const char *usb) {
    for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) {
        if (!g_slots[i].present) continue;
        const peos_gamepad_info_t *in = &g_slots[i].info;
        const char *bus = in->bus == PEOS_GAMEPAD_BUS_BLUETOOTH ? bt : in->bus == PEOS_GAMEPAD_BUS_USB ? usb : NULL;
        int n = snprintf(out, cap, "%s %u", name, (unsigned)(i + 1u));
        if (n < 0 || (size_t)n >= cap) return 1;
        // two spaces each side: the font's dot has none of its own (as the app card's)
        if (bus && (size_t)n < cap) n += snprintf(out + n, cap - (size_t)n, "  \xC2\xB7  %s", bus);
        if ((size_t)n < cap && (in->flags & PEOS_GAMEPAD_HAS_BATTERY) && in->battery <= 100u) {
            n += snprintf(out + n, cap - (size_t)n, "  \xC2\xB7  ");
            if ((size_t)n < cap) (void)snprintf(out + n, cap - (size_t)n, fmt_battery, (unsigned)in->battery);
        }
        return 1;
    }
    return 0;
}

int sl_gamepad_first(uint32_t *slot, int *battery) {
    for (uint32_t i = 0u; i < PEOS_GAMEPAD_MAX; i++) {
        if (!g_slots[i].present) continue;
        const peos_gamepad_info_t *in = &g_slots[i].info;
        *slot = i;
        *battery = ((in->flags & PEOS_GAMEPAD_HAS_BATTERY) && in->battery <= 100u) ? (int)in->battery : -1;
        return 1;
    }
    return 0;
}

int sl_gamepad_ring(void) {
    return g_keys_mode && g_ring;
}

void sl_gamepad_desk_take(peos_input_event_t *keys, uint32_t cap, uint32_t *n, int32_t *dx, int32_t *dy,
                          int32_t *wheel_y, uint8_t *buttons, uint8_t *log_pos) {
    uint32_t k = 0u;
    for (; k < g_keyq_n && *n + k < cap; k++) keys[*n + k] = g_keyq[k];
    *n += k;
    for (uint32_t i = k; i < g_keyq_n; i++) g_keyq[i - k] = g_keyq[i];   // what did not fit: next frame
    g_keyq_n -= k;
    if (g_moving) sl_pad_desk_integrate(peos_time_ns());
    else g_move_ns = peos_time_ns();
    int64_t px = g_acc_x >> 16, py = g_acc_y >> 16, wy = g_acc_wy >> 16;
    g_acc_x -= px << 16;
    g_acc_y -= py << 16;
    g_acc_wy -= wy << 16;
    if (!g_hub) {   // in Artemis the sticks move no pointer
        *dx += (int32_t)px;
        *dy += (int32_t)py;
    }
    *wheel_y += (int32_t)wy;
    if (g_btnq_n) {
        g_btn_frame = g_btnq[0];
        for (uint32_t i = 1u; i < g_btnq_n; i++) g_btnq[i - 1u] = g_btnq[i];
        g_btnq_n--;
    }
    *buttons |= g_btn_frame;
    *log_pos = g_log_pos;
    g_log_pos = 0u;
}

int sl_gamepad_pointer_hidden(void) {
    return g_keys_mode;
}

void sl_gamepad_mouse_used(void) {
    if (g_keys_mode) sl_pad_set_mode(0u);
    g_pad_last = 0u;
}

void sl_gamepad_keyboard_used(void) {
    g_pad_last = 0u;
}

int sl_gamepad_last_used(void) {
    return g_pad_last;
}

void sl_gamepad_set_swap(int swap) {
    g_swap = swap ? 1u : 0u;
}

int sl_gamepad_swapped(void) {
    return g_swap;
}

void sl_gamepad_set_hub(int shown) {
    if ((uint8_t)(shown ? 1u : 0u) == g_hub) return;
    g_hub = shown ? 1u : 0u;
    g_hub_stick = -1;
    g_lbrb = 0;
    if (shown) sl_pad_set_mode(1u);   // its tiles: the ring, no pointer
    g_mode_known = 0u;   // an app opened over it gets the cross; the desktop alone, the ring
}

int sl_gamepad_take_lbrb(void) {
    int v = g_lbrb;
    g_lbrb = 0;
    return v;
}

void sl_gamepad_nav(uint8_t dir) {
    if (!g_keys_mode) {
        sl_pad_set_mode(1u);
        g_mode_known = 0u;
    }
    if (g_navq_n < sizeof(g_navq)) g_navq[g_navq_n++] = dir;
    sl_wake_at(peos_time_ns());
}

void sl_gamepad_set_osk(int open) {
    g_osk = open ? 1u : 0u;
    g_osk_shift = 0u;
    g_osk_hide = 0u;
    if (open) {   // its keys: the ring on them
        sl_pad_set_mode(1u);
        g_mode_known = 0u;
    }
}

int sl_gamepad_take_osk_talk(void) {
    int t = g_osk_talk;
    g_osk_talk = 0u;
    return t;
}

void sl_gamepad_take_osk(uint8_t *shift, uint8_t *hide) {
    *shift = g_osk_shift;
    *hide = g_osk_hide;
    g_osk_shift = 0u;
    g_osk_hide = 0u;
}

// Touched: not the small noise of a stick or a trigger left alone, which
// some controllers send all the time.
#define SL_PAD_TRIGGER_USED 8192u
static uint8_t sl_pad_touched(const peos_gamepad_state_t *st) {
    if (st->buttons) return 1u;
    for (uint32_t t = 0u; t < 2u; t++) {
        if (st->triggers[t] > SL_PAD_TRIGGER_USED) return 1u;
    }
    for (uint32_t ax = 0u; ax < 4u; ax++) {
        if (st->sticks[ax] > SL_PAD_DEAD || st->sticks[ax] < -SL_PAD_DEAD) return 1u;
    }
    return 0u;
}

void sl_gamepad_tick(sl_ctx_t *ctx) {
    if (g_fd < 0) return;
    int ready = sl_wake_fd_ready(g_fd);
    uint32_t got_any = 0u;
    peos_gamepad_record_t rec[SL_PAD_READ_MAX];
    for (;;) {
        uint64_t got = peos_fread_nb((uint64_t)g_fd, rec, sizeof(rec));
        if (got == (uint64_t)-1 || got < sizeof(rec[0])) break;
        size_t k = (size_t)(got / sizeof(rec[0]));
        got_any += (uint32_t)k;
        for (size_t i = 0u; i < k; i++) {
            const peos_gamepad_record_t *r = &rec[i];
            if (r->slot >= PEOS_GAMEPAD_MAX) continue;
            sl_pad_slot_t *s = &g_slots[r->slot];
            if (r->type == PEOS_GAMEPAD_CONNECT) {
                // A CONNECT for a slot already there: its info changed (the
                // battery); the state stays.
                if (!s->present) {
                    memset(s, 0, sizeof(*s));
                    memset(&g_desk[r->slot], 0, sizeof(g_desk[r->slot]));
                    if (g_seen_first) g_news |= (uint8_t)(1u << r->slot);
                }
                s->present = 1u;
                s->kind = r->kind;
                s->info = r->u.info;
                if (g_target) sl_pad_send_connect(g_target, r->slot);
            } else if (r->type == PEOS_GAMEPAD_DISCONNECT) {
                if (!g_target) {
                    peos_gamepad_state_t rest;
                    memset(&rest, 0, sizeof(rest));
                    sl_pad_desk_state(r->slot, &rest);   // gone with a button down: let go
                }
                s->present = 0u;
                g_lit &= (uint8_t)~(1u << r->slot);
                g_news &= (uint8_t)~(1u << r->slot);
                g_rumbled &= ~(1u << r->slot);
                if (g_target) sl_pad_send_disconnect(g_target, r->slot);
            } else if (r->type == PEOS_GAMEPAD_STATE) {
                s->kind = r->kind;
                s->seq = r->seq;
                // A button newly down is the user on the app that has the
                // controllers (the clipboard: app_host.c).
                if (g_target && (r->u.state.buttons & ~s->state.buttons & ~(uint32_t)PEOS_GAMEPAD_BTN_GUIDE))
                    sl_app_host_gesture(g_target);
                s->state = r->u.state;
                // The screen's light: also what an app takes for itself (a game
                // played with the controller had the screen go dark, 2026-12-26).
                if (!sl_pad_touched(&s->state)) g_lit &= (uint8_t)~(1u << r->slot);
                else if (sl_energy_used(ctx)) g_lit |= (uint8_t)(1u << r->slot);
                if (g_lit & (1u << r->slot)) continue;
                {
                    uint32_t bit = 1u << r->slot;
                    uint32_t down = (s->state.buttons & PEOS_GAMEPAD_BTN_GUIDE) ? bit : 0u;
                    if (down && !(g_guide_prev & bit)) g_guide_pressed = 1u;
                    g_guide_prev = (g_guide_prev & ~bit) | down;
                }
                if (g_target && s->present) sl_pad_send_state(g_target, r->slot, &s->state);
                else if (!g_target) sl_pad_desk_state(r->slot, &s->state);
            }
        }
        if (k < SL_PAD_READ_MAX) break;
    }
    if (got_any || ready) g_wakes++;
    g_seen_first = 1u;
}

// A controller connected while Starlight runs: a notification with its name
// and its battery; a click opens its tab in Settings.
void sl_gamepad_notify(sl_ctx_t *ctx) {
    for (uint32_t i = 0u; g_news && i < PEOS_GAMEPAD_MAX; i++) {
        if (!(g_news & (1u << i))) continue;
        g_news &= (uint8_t)~(1u << i);
        const peos_gamepad_info_t *info = &g_slots[i].info;
        char name[sizeof(info->name) + 1u], text[96];
        snprintf(name, sizeof(name), "%.*s", (int)sizeof(info->name), info->name);
        if ((info->flags & PEOS_GAMEPAD_HAS_BATTERY) && info->battery <= 100u)
            snprintf(text, sizeof(text), sl_tr("pad.connected_battery"), (unsigned)info->battery);
        else snprintf(text, sizeof(text), "%s", sl_tr("pad.connected"));
        sl_notify_post_open(ctx, name[0] ? name : sl_tr("guide.controller"), text, SL_NOTIFY_PAD_TAB,
                            "/system/apps/impostazioni.app");
        printf("starlight: pad: slot %u connected, told\n", (unsigned)i);
    }
}

void sl_gamepad_app_active(void *app, int active) {
    if (!app) return;
    if (active) g_active = app;
    else if (g_active == app) g_active = NULL;
    sl_pad_retarget();
}

void sl_gamepad_app_listen(void *app, int on) {
    if (!app) return;
    if (on && !sl_pad_listens(app)) {
        for (uint32_t i = 0u; i < SL_PAD_LISTENERS; i++) {
            if (g_listeners[i]) continue;
            g_listeners[i] = app;
            g_announced[i] = 0u;
            break;
        }
    } else if (!on) {
        for (uint32_t i = 0u; i < SL_PAD_LISTENERS; i++) {
            if (g_listeners[i] == app) g_listeners[i] = NULL;
        }
    }
    // In the log: a test reads how often the controllers woke Starlight.
    printf("starlight: gamepad listen %d (wakes %u)\n", on ? 1 : 0, (unsigned)g_wakes);
    sl_pad_retarget();
}

void sl_gamepad_app_rumble(void *app, uint32_t slot, uint32_t low, uint32_t high, uint32_t lt, uint32_t rt,
                           uint32_t ms) {
    if (!app || app != g_target || slot >= PEOS_GAMEPAD_MAX || !g_slots[slot].present) {
        printf("starlight: gamepad rumble refused (slot %u: not the active window's)\n", (unsigned)slot);
        return;
    }
    if (ms > PEOS_GAMEPAD_RUMBLE_MAX_MS) ms = PEOS_GAMEPAD_RUMBLE_MAX_MS;   // the kernel caps it too
    sl_pad_rumble_cmd(slot, (uint16_t)low, (uint16_t)high, (uint16_t)lt, (uint16_t)rt, ms);
    if (ms) g_rumbled |= 1u << slot;
    else g_rumbled &= ~(1u << slot);
}

void sl_gamepad_app_gone(void *app) {
    if (!app) return;
    if (app == g_target) {
        sl_pad_stop_rumbles();
        g_target = NULL;   // nothing to tell: it is not there
    }
    // g_active stays: it is the window's, and an app started again in it listens anew.
    for (uint32_t i = 0u; i < SL_PAD_LISTENERS; i++) {
        if (g_listeners[i] == app) g_listeners[i] = NULL;
    }
}
