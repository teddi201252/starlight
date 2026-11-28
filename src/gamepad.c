// Game controllers for the apps (docs/gamepad-plan.md, phase 5): see gamepad.h.
#include "gamepad.h"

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
                     (unsigned)st->buttons, (unsigned)((int32_t)st->sticks[0] + 32768),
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
static void sl_pad_retarget(void) {
    void *next = (g_active && sl_pad_listens(g_active)) ? g_active : NULL;
    if (next == g_target) return;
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

void sl_gamepad_tick(void) {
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
                if (!s->present) memset(s, 0, sizeof(*s));
                s->present = 1u;
                s->kind = r->kind;
                s->info = r->u.info;
                if (g_target) sl_pad_send_connect(g_target, r->slot);
            } else if (r->type == PEOS_GAMEPAD_DISCONNECT) {
                s->present = 0u;
                g_rumbled &= ~(1u << r->slot);
                if (g_target) sl_pad_send_disconnect(g_target, r->slot);
            } else if (r->type == PEOS_GAMEPAD_STATE) {
                s->kind = r->kind;
                s->seq = r->seq;
                s->state = r->u.state;
                if (g_target && s->present) sl_pad_send_state(g_target, r->slot, &s->state);
            }
        }
        if (k < SL_PAD_READ_MAX) break;
    }
    if (got_any || ready) g_wakes++;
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
