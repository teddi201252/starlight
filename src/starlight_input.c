#include "starlight_input.h"
#include "starlight_internal.h"   // sl_wake_at
#include "gamepad.h"              // the controllers on the desktop
#include "focus.h"                // their ring on Starlight's pieces
#include "artemis.h"             // Artemis: Y searches
#include "window.h"
#include "keys_classic.h"         // the regular shortcuts
#include <stdio.h>

static uint8_t g_prev_mouse_buttons = 0u;

// Records read but left for the next frame: a frame takes one change of the
// buttons, so a click whose press and release come in the same frame (a slow
// VM: UTM emulating x86) still is a press, then a release.
static peos_input_record_t g_held[16];
static uint32_t g_held_n = 0u;

#define SL_KEY_REPEAT_SLOTS 32u
#define SL_KEY_REPEAT_DELAY_MS_DEFAULT 250u
#define SL_KEY_REPEAT_DELAY_MS_MIN 100u
#define SL_KEY_REPEAT_DELAY_MS_MAX 1000u
#define SL_KEY_REPEAT_RATE_HZ_DEFAULT 30u
#define SL_KEY_REPEAT_RATE_HZ_MIN 5u
#define SL_KEY_REPEAT_RATE_HZ_MAX 60u
#define SL_ACTIONMOD_HOLD_MS_DEFAULT 400u
#define SL_ACTIONMOD_HOLD_MS_MIN 100u
#define SL_ACTIONMOD_HOLD_MS_MAX 3000u

typedef enum {
    SL_ACTIONMOD_IDLE = 0,
    SL_ACTIONMOD_PRESSED,
    SL_ACTIONMOD_CHORD_USED,
    SL_ACTIONMOD_MANAGER_OPENED,
    SL_ACTIONMOD_GESTURE,       // Caps held and the pointer moved: a gesture is drawn (gesture.c)
} sl_actionmod_state_t;

typedef struct {
    sl_actionmod_state_t state;
    uint64_t press_ns;
    uint8_t caps_down;
    uint8_t caps_lock_on;
    uint8_t swallow_a;
    uint8_t swallow_s;
    uint8_t swallow_z, swallow_y;     // Caps+Z, Caps+Y: undo and redo (0.14.0)
    uint8_t swallow_d;                // Caps+D: cut
    uint8_t swallow_v;                // Caps+V: the dictation (held listens)
    uint8_t swallow_win;              // Caps+Tab/W/M/Space: their releases (bit per key)
} sl_actionmod_tracker_t;

typedef struct {
    uint8_t down;
    uint16_t code;
    uint64_t next_repeat_ns;
} sl_key_repeat_slot_t;

static sl_key_repeat_slot_t g_key_repeat[SL_KEY_REPEAT_SLOTS];
static uint32_t g_key_repeat_delay_ms = SL_KEY_REPEAT_DELAY_MS_DEFAULT;
static uint32_t g_key_repeat_rate_hz = SL_KEY_REPEAT_RATE_HZ_DEFAULT;
static uint32_t g_actionmod_hold_ms = SL_ACTIONMOD_HOLD_MS_DEFAULT;
static sl_actionmod_tracker_t g_actionmod;
// How the gesture being drawn ended (sl_input_gesture_end): 0 not yet, 1 Caps
// let go, 2 another key (Esc) pressed.
static uint8_t g_gesture_end;

// The regular shortcuts chosen (keys_classic.h), and their keys' state.
static uint8_t g_classic_on;
static sl_classic_t g_classic;

static uint64_t sl_repeat_delay_ns(void) {
    return (uint64_t)g_key_repeat_delay_ms * 1000000ull;
}

static uint64_t sl_repeat_interval_ns(void) {
    uint32_t hz = g_key_repeat_rate_hz ? g_key_repeat_rate_hz : SL_KEY_REPEAT_RATE_HZ_DEFAULT;
    return 1000000000ull / (uint64_t)hz;
}

static uint64_t sl_actionmod_hold_ns(void) {
    uint32_t hold_ms = g_actionmod_hold_ms ? g_actionmod_hold_ms : SL_ACTIONMOD_HOLD_MS_DEFAULT;
    return (uint64_t)hold_ms * 1000000ull;
}

// Caps held alone, on its way to the clipboard manager: how far (0..1000),
// and since when; 0 when it is not (released, or used with a letter).
uint32_t sl_input_caps_hold_permille(uint64_t now_ns, uint64_t *held_ns) {
    if (held_ns) *held_ns = 0ull;
    if (g_actionmod.state != SL_ACTIONMOD_PRESSED || !g_actionmod.caps_down) return 0u;
    uint64_t held = now_ns > g_actionmod.press_ns ? now_ns - g_actionmod.press_ns : 0ull;
    if (held_ns) *held_ns = held;
    uint64_t pm = held * 1000ull / sl_actionmod_hold_ns();
    return pm > 1000ull ? 1000u : (uint32_t)pm;
}

static uint16_t sl_norm_keycode(uint16_t code) {
    if ((code & 0xFF00u) == 0xE000u) return (uint16_t)(code & 0x00FFu);
    return code;
}

static uint8_t sl_is_modifier_key(uint16_t code) {
    uint16_t norm = sl_norm_keycode(code);
    return (norm == PEOS_KEY_LSHIFT || norm == PEOS_KEY_RSHIFT ||
            norm == PEOS_KEY_LCTRL || norm == PEOS_KEY_RCTRL_NORM ||
            norm == PEOS_KEY_LALT || norm == PEOS_KEY_RALT_NORM ||
            norm == PEOS_KEY_LSUPER_NORM || norm == PEOS_KEY_RSUPER_NORM ||
            norm == PEOS_KEY_CAPSLOCK) ? 1u : 0u;
}

static void sl_append_key_event(sl_input_frame_t *out, uint16_t code, uint8_t pressed, uint64_t now_ns) {
    peos_input_event_t ev;
    if (!out || out->key_event_count >= 16u) return;
    ev.code = code;
    ev.pressed = pressed ? 1u : 0u;
    ev.reserved = 0u;
    ev.time_ns = now_ns;
    out->key_events[out->key_event_count++] = ev;
}

// Shift held (Caps+Shift+F: the whole screen), and the screenshot keys' releases to swallow.
static uint8_t g_shift_down, g_swallow_f, g_swallow_print;

// A key with the regular shortcuts on: the commands Caps would have given.
static uint8_t sl_classic_filter_event(sl_input_frame_t *out, const peos_input_event_t *ev) {
    sl_classic_out_t o;
    sl_classic_key(&g_classic, ev->code, ev->pressed ? 1u : 0u, &o);
    uint32_t c = o.cmds;
    if (c & SL_CLASSIC_OTHER_KEY) {   // a gesture being drawn is cancelled
        if (g_actionmod.state == SL_ACTIONMOD_GESTURE) g_gesture_end = 2u;
        g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
    }
    if (c & SL_CLASSIC_SUPER_UP) {
        if (g_actionmod.state == SL_ACTIONMOD_GESTURE) g_gesture_end = 1u;
        g_actionmod.state = SL_ACTIONMOD_IDLE;
    } else if (g_classic.super_ && !g_classic.super_used && g_actionmod.state == SL_ACTIONMOD_IDLE) {
        g_actionmod.state = SL_ACTIONMOD_PRESSED;   // held alone: a gesture may start
    }
    static const struct { uint32_t from, clip; } clip[] = {
        { SL_CLASSIC_COPY, SL_CLIP_CMD_COPY }, { SL_CLASSIC_CUT, SL_CLIP_CMD_CUT },
        { SL_CLASSIC_PASTE, SL_CLIP_CMD_PASTE }, { SL_CLASSIC_UNDO, SL_CLIP_CMD_UNDO },
        { SL_CLASSIC_REDO, SL_CLIP_CMD_REDO },
    };
    for (uint32_t i = 0u; i < sizeof(clip) / sizeof(clip[0]); i++) {
        if (!(c & clip[i].from)) continue;
        out->clipboard_cmds |= clip[i].clip;
        out->clip_ctrl = o.shifted ? 2u : 1u;
    }
    if (c & SL_CLASSIC_HISTORY) out->clipboard_cmds |= SL_CLIP_CMD_OPEN_MANAGER;
    if (c & SL_CLASSIC_NEXT) out->window_cmds |= SL_WIN_CMD_NEXT;
    if (c & SL_CLASSIC_CLOSE) out->window_cmds |= SL_WIN_CMD_CLOSE;
    if (c & SL_CLASSIC_MIN) out->window_cmds |= SL_WIN_CMD_MIN;
    if (c & SL_CLASSIC_APPS) out->window_cmds |= SL_WIN_CMD_MANAGER;
    if (c & SL_CLASSIC_SHOT) out->shot = 1u;
    if (c & SL_CLASSIC_LISTEN) out->dictate |= 1u;
    if (c & SL_CLASSIC_WRITE) out->dictate |= 2u;
    if (c & SL_CLASSIC_TRACK_NEXT) out->track = 1u;
    if (c & SL_CLASSIC_TRACK_PREV) out->track = 2u;
    if (c & SL_CLASSIC_CAPS) g_actionmod.caps_lock_on ^= 1u;
    return o.swallow;
}

static uint8_t sl_actionmod_filter_event(sl_input_frame_t *out,
                                         const peos_input_event_t *ev,
                                         uint64_t now_ns) {
    uint16_t code;
    if (!out || !ev) return 0u;
    code = sl_norm_keycode(ev->code);
    if (code == PEOS_KEY_LSHIFT || code == PEOS_KEY_RSHIFT) g_shift_down = ev->pressed ? 1u : 0u;
    // Print (Stamp): the whole screen (docs/release-1.0.0-plan.md, phase 15,
    // question 7); before the code loses its 0xE0 (0x37 is the keypad's *)
    if (ev->code == 0xE037u) {
        if (ev->pressed && !g_swallow_print) out->shot = 2u;
        g_swallow_print = ev->pressed ? 1u : 0u;
        return 1u;
    }
    if (g_classic_on) return sl_classic_filter_event(out, ev);
    // Caps+F's F let go after Caps: still the chord's
    if (code == PEOS_KEY_F && g_swallow_f && !ev->pressed) {
        g_swallow_f = 0u;
        return 1u;
    }
    if (code == PEOS_KEY_CAPSLOCK) {
        if (ev->pressed) {
            g_actionmod.state = SL_ACTIONMOD_PRESSED;
            g_actionmod.press_ns = now_ns;
            g_actionmod.caps_down = 1u;
            g_actionmod.swallow_a = 0u;
            g_actionmod.swallow_s = 0u;
            g_actionmod.swallow_z = 0u;
            g_actionmod.swallow_y = 0u;
            g_actionmod.swallow_d = 0u;
            g_actionmod.swallow_win = 0u;
        } else {
            // A gesture drawn: done (gesture.c reads it), Caps Lock as it was.
            if (g_actionmod.state == SL_ACTIONMOD_GESTURE) g_gesture_end = 1u;
            // Released before the clipboard opened, alone: a tap, however
            // long (between the tap and the hold time it did nothing).
            if (g_actionmod.state == SL_ACTIONMOD_PRESSED) {
                g_actionmod.caps_lock_on ^= 1u;
                sl_append_key_event(out, PEOS_KEY_CAPSLOCK, 1u, now_ns);
                sl_append_key_event(out, PEOS_KEY_CAPSLOCK, 0u, now_ns);
            }
            g_actionmod.state = SL_ACTIONMOD_IDLE;
            g_actionmod.caps_down = 0u;
            g_actionmod.swallow_a = 0u;
            g_actionmod.swallow_s = 0u;
            g_actionmod.swallow_z = 0u;
            g_actionmod.swallow_y = 0u;
            g_actionmod.swallow_d = 0u;
            g_actionmod.swallow_win = 0u;
        }
        return 1u;
    }
    // V still held after Caps was let go (its press was Caps+V): its own;
    // let go, the dictation writes
    if (code == PEOS_KEY_V && g_actionmod.swallow_v && !g_actionmod.caps_down) {
        if (!ev->pressed) {
            g_actionmod.swallow_v = 0u;
            out->dictate |= 2u;
        }
        return 1u;
    }
    if (!g_actionmod.caps_down) return 0u;
    // A key while a gesture is drawn: the gesture is cancelled (Esc stops
    // there; another key goes on as a Caps chord, Caps+A copies).
    if (g_actionmod.state == SL_ACTIONMOD_GESTURE && ev->pressed && !sl_is_modifier_key(ev->code)) {
        g_gesture_end = 2u;
        g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
        if (code == PEOS_KEY_ESC) return 1u;
    }
    if (code == PEOS_KEY_A) {
        if (ev->pressed) {
            out->clipboard_cmds |= SL_CLIP_CMD_COPY;
            g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
            g_actionmod.swallow_a = 1u;
        } else if (!g_actionmod.swallow_a) {
            return 0u;
        } else {
            g_actionmod.swallow_a = 0u;
        }
        return 1u;
    }
    if (code == PEOS_KEY_S) {
        if (ev->pressed) {
            out->clipboard_cmds |= SL_CLIP_CMD_PASTE;
            g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
            g_actionmod.swallow_s = 1u;
        } else if (!g_actionmod.swallow_s) {
            return 0u;
        } else {
            g_actionmod.swallow_s = 0u;
        }
        return 1u;
    }
    // Caps+V (the user's choice of 2026-12-11): held, the dictation listens
    if (code == PEOS_KEY_V) {
        if (ev->pressed) {
            if (!g_actionmod.swallow_v) out->dictate |= 1u;   // not the key's repeats
            g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
            g_actionmod.swallow_v = 1u;
        } else if (!g_actionmod.swallow_v) {
            return 0u;
        } else {
            g_actionmod.swallow_v = 0u;
            out->dictate |= 2u;
        }
        return 1u;
    }
    if (code == PEOS_KEY_D) {
        if (ev->pressed) {
            out->clipboard_cmds |= SL_CLIP_CMD_CUT;
            g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
            g_actionmod.swallow_d = 1u;
        } else if (!g_actionmod.swallow_d) {
            return 0u;
        } else {
            g_actionmod.swallow_d = 0u;
        }
        return 1u;
    }
    // Caps+F (the user's choice of 2026-12-21): the screenshot tool; with
    // Shift the whole screen at once
    if (code == PEOS_KEY_F) {
        if (ev->pressed) {
            if (!g_swallow_f) out->shot = g_shift_down ? 2u : 1u;   // not the key's repeats
            g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
            g_swallow_f = 1u;
        } else {
            g_swallow_f = 0u;
        }
        return 1u;
    }
    // The windows: Caps+Tab, Caps+W, Caps+M, Caps+Space (their releases are
    // swallowed too, so the app never sees half a key).
    if (code == PEOS_KEY_TAB || code == PEOS_KEY_W || code == PEOS_KEY_M || code == PEOS_KEY_SPACE) {
        uint8_t bit = code == PEOS_KEY_TAB ? 1u : code == PEOS_KEY_W ? 2u : code == PEOS_KEY_M ? 4u : 8u;
        if (ev->pressed) {
            out->window_cmds |= code == PEOS_KEY_TAB ? SL_WIN_CMD_NEXT
                              : code == PEOS_KEY_W   ? SL_WIN_CMD_CLOSE
                              : code == PEOS_KEY_M   ? SL_WIN_CMD_MIN
                                                     : SL_WIN_CMD_MANAGER;
            g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
            g_actionmod.swallow_win |= bit;
        } else if (!(g_actionmod.swallow_win & bit)) {
            return 0u;
        } else {
            g_actionmod.swallow_win &= (uint8_t)~bit;
        }
        return 1u;
    }
    if (code == PEOS_KEY_Z || code == PEOS_KEY_Y) {
        uint8_t *swallow = code == PEOS_KEY_Z ? &g_actionmod.swallow_z : &g_actionmod.swallow_y;
        if (ev->pressed) {
            out->clipboard_cmds |= code == PEOS_KEY_Z ? SL_CLIP_CMD_UNDO : SL_CLIP_CMD_REDO;
            g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
            *swallow = 1u;
        } else if (!*swallow) {
            return 0u;
        } else {
            *swallow = 0u;
        }
        return 1u;
    }
    // Another key while Caps is held: Caps was not alone, the clipboard
    // manager does not open (nor Caps Lock change on the release).
    if (ev->pressed && !sl_is_modifier_key(ev->code) && g_actionmod.state == SL_ACTIONMOD_PRESSED) {
        g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
    }
    return 0u;
}

static void sl_actionmod_tick(sl_input_frame_t *out, uint64_t now_ns) {
    if (!out || g_actionmod.state != SL_ACTIONMOD_PRESSED || !g_actionmod.caps_down) return;
    if ((now_ns - g_actionmod.press_ns) < sl_actionmod_hold_ns()) return;
    out->clipboard_cmds |= SL_CLIP_CMD_OPEN_MANAGER;
    g_actionmod.state = SL_ACTIONMOD_MANAGER_OPENED;
}

static sl_key_repeat_slot_t *sl_find_repeat_slot(uint16_t code) {
    for (uint32_t i = 0u; i < SL_KEY_REPEAT_SLOTS; i++) {
        if (g_key_repeat[i].down && g_key_repeat[i].code == code) return &g_key_repeat[i];
    }
    return NULL;
}

static sl_key_repeat_slot_t *sl_find_free_repeat_slot(void) {
    for (uint32_t i = 0u; i < SL_KEY_REPEAT_SLOTS; i++) {
        if (!g_key_repeat[i].down) return &g_key_repeat[i];
    }
    return NULL;
}

static void sl_repeat_on_key_event(const peos_input_event_t *ev, uint64_t now_ns) {
    if (!ev) return;
    sl_key_repeat_slot_t *slot = sl_find_repeat_slot(ev->code);
    if (ev->pressed) {
        if (!slot) {
            slot = sl_find_free_repeat_slot();
            if (!slot) return;
            slot->code = ev->code;
        }
        slot->down = 1u;
        slot->next_repeat_ns = now_ns + sl_repeat_delay_ns();
    } else if (slot) {
        slot->down = 0u;
        slot->code = 0u;
        slot->next_repeat_ns = 0ull;
    }
}

static void sl_emit_synthetic_repeats(sl_input_frame_t *out, uint64_t now_ns) {
    if (!out) return;
    uint64_t interval_ns = sl_repeat_interval_ns();
    for (uint32_t i = 0u; i < SL_KEY_REPEAT_SLOTS; i++) {
        sl_key_repeat_slot_t *slot = &g_key_repeat[i];
        if (!slot->down) continue;
        if (sl_is_modifier_key(slot->code)) continue;
        while (now_ns >= slot->next_repeat_ns && out->key_event_count < 16u) {
            peos_input_event_t ev;
            ev.code = slot->code;
            ev.pressed = 1u;
            ev.time_ns = now_ns;
            out->key_events[out->key_event_count++] = ev;
            slot->next_repeat_ns += interval_ns;
        }
    }
}

uint32_t sl_input_keys_held(uint16_t *codes, uint32_t max) {
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < SL_KEY_REPEAT_SLOTS && n < max; i++) {
        if (g_key_repeat[i].down) codes[n++] = g_key_repeat[i].code;
    }
    return n;
}

uint8_t sl_input_buttons(void) {
    return g_prev_mouse_buttons;
}

void sl_input_wake(void) {
    for (uint32_t i = 0u; i < SL_KEY_REPEAT_SLOTS; i++) {
        const sl_key_repeat_slot_t *slot = &g_key_repeat[i];
        if (slot->down && !sl_is_modifier_key(slot->code)) sl_wake_at(slot->next_repeat_ns);
    }
    if (g_actionmod.state == SL_ACTIONMOD_PRESSED && g_actionmod.caps_down) {
        sl_wake_at(g_actionmod.press_ns + sl_actionmod_hold_ns());
    }
}

void sl_input_set_key_repeat_config(uint32_t delay_ms, uint32_t rate_hz) {
    if (delay_ms < SL_KEY_REPEAT_DELAY_MS_MIN) delay_ms = SL_KEY_REPEAT_DELAY_MS_MIN;
    if (delay_ms > SL_KEY_REPEAT_DELAY_MS_MAX) delay_ms = SL_KEY_REPEAT_DELAY_MS_MAX;
    if (rate_hz < SL_KEY_REPEAT_RATE_HZ_MIN) rate_hz = SL_KEY_REPEAT_RATE_HZ_MIN;
    if (rate_hz > SL_KEY_REPEAT_RATE_HZ_MAX) rate_hz = SL_KEY_REPEAT_RATE_HZ_MAX;
    g_key_repeat_delay_ms = delay_ms;
    g_key_repeat_rate_hz = rate_hz;
}

void sl_input_set_actionmod_hold_config(uint32_t hold_ms) {
    if (hold_ms < SL_ACTIONMOD_HOLD_MS_MIN) hold_ms = SL_ACTIONMOD_HOLD_MS_MIN;
    if (hold_ms > SL_ACTIONMOD_HOLD_MS_MAX) hold_ms = SL_ACTIONMOD_HOLD_MS_MAX;
    g_actionmod_hold_ms = hold_ms;
}

// Caps held alone so far (no key with it, the clipboard manager not open):
// a gesture may start (gesture.c).
int sl_input_caps_alone(void) {
    return g_actionmod.state == SL_ACTIONMOD_PRESSED && (g_actionmod.caps_down || g_classic_on);
}

// The pointer moved with Caps held alone: a gesture. The clipboard manager
// does not open, Caps Lock does not change when Caps is let go.
void sl_input_caps_gesture(void) {
    if (g_actionmod.state != SL_ACTIONMOD_PRESSED) return;
    g_actionmod.state = SL_ACTIONMOD_GESTURE;
    g_classic.super_used = 1u;   // Super let go ends it, and opens nothing
}

void sl_input_set_classic(uint8_t on) {
    on = on ? 1u : 0u;
    if (on == g_classic_on) return;
    g_classic_on = on;
    uint8_t lock = g_actionmod.caps_lock_on;   // Caps Lock stays as it is
    peos_memset(&g_actionmod, 0, sizeof(g_actionmod));
    peos_memset(&g_classic, 0, sizeof(g_classic));
    g_actionmod.caps_lock_on = lock;
    printf("starlight: shortcuts: %s\n", on ? "regular" : "PeOS");
}

uint8_t sl_input_classic(void) {
    return g_classic_on;
}

int sl_input_gesture_end(void) {
    int e = g_gesture_end;
    g_gesture_end = 0u;
    return e;
}

void sl_input_state_reset(void) {
    g_gesture_end = 0u;
    g_prev_mouse_buttons = 0u;
    g_held_n = 0u;
    peos_memset(g_key_repeat, 0, sizeof(g_key_repeat));
    peos_memset(&g_actionmod, 0, sizeof(g_actionmod));
    peos_memset(&g_classic, 0, sizeof(g_classic));
}

static uint8_t g_endpoint_buttons = 0u;

// Pending keys (up to `cap`) and the mouse motion since the last call: from the
// input endpoint when Starlight has one, else from the legacy poll calls. A
// tablet gives the position: *abs is set, and mev->dx/dy is the motion after it.
static int sl_input_read(sl_ctx_t *ctx, peos_input_event_t *evs, uint64_t cap,
                         uint64_t *n_out, peos_mouse_event_t *mev, int32_t abs[2], uint8_t *has_abs) {
    if (ctx->input_fd < 0) {
        uint64_t n = peos_input_poll(evs, cap);
        int64_t mr = peos_input_mouse(mev);
        if ((int64_t)n < 0 || mr < 0) return -1;
        *n_out = n;
        return 0;
    }

    peos_memset(mev, 0, sizeof(*mev));
    int32_t wheel_x = 0, wheel_y = 0;
    uint64_t n = 0;
    uint8_t clicked = 0u;
    peos_input_record_t rec[16];
    uint8_t held = 0u;
    while (n < cap && !held) {
        // never take more keys than fit: what is left stays queued for the next frame
        uint64_t want = cap - n;
        uint64_t got = 0;
        if (want > sizeof(rec) / sizeof(rec[0])) want = sizeof(rec) / sizeof(rec[0]);
        if (g_held_n > 0u) {
            // last frame's leftovers come first
            got = g_held_n < want ? g_held_n : want;
            peos_memcpy(rec, g_held, (size_t)got * sizeof(rec[0]));
            g_held_n -= (uint32_t)got;
            for (uint32_t k = 0u; k < g_held_n; k++) g_held[k] = g_held[k + got];
            if (g_held_n > 0u) held = 1u;
        } else {
            got = peos_fread_nb((uint64_t)ctx->input_fd, rec, (size_t)want * sizeof(rec[0]));
            if (got == (uint64_t)-1 || got < sizeof(rec[0])) break;
            got /= sizeof(rec[0]);
        }
        for (uint64_t i = 0; i < got; i++) {
            if (rec[i].type == PEOS_INPUT_MOUSE && rec[i].buttons != g_endpoint_buttons) {
                if (clicked) {
                    // a second change: it and what follows go to the next frame
                    uint32_t rest = (uint32_t)(got - i);
                    // (at most 16 in all: rest came out of the room it frees)
                    for (uint32_t k = g_held_n; k > 0u; k--) g_held[k - 1u + rest] = g_held[k - 1u];
                    peos_memcpy(g_held, &rec[i], (size_t)rest * sizeof(rec[0]));
                    g_held_n += rest;
                    held = 1u;
                    break;
                }
                clicked = 1u;
            }
            if (rec[i].type == PEOS_INPUT_KEY) {
                evs[n].code = rec[i].code;
                evs[n].pressed = rec[i].pressed;
                evs[n].reserved = 0;
                evs[n].time_ns = rec[i].time_ns;
                n++;
            } else if (rec[i].type == PEOS_INPUT_MOUSE) {
                if (rec[i].code == PEOS_INPUT_MOUSE_ABSOLUTE) {
                    abs[0] = rec[i].dx;
                    abs[1] = rec[i].dy;
                    *has_abs = 1u;
                    mev->dx = mev->dy = 0;
                } else {
                    mev->dx += rec[i].dx;
                    mev->dy += rec[i].dy;
                }
                wheel_x += rec[i].wheel_x;
                wheel_y += rec[i].wheel_y;
                g_endpoint_buttons = rec[i].buttons;
                mev->time_ns = rec[i].time_ns;
            }
        }
        if (got < want) break;
    }
    if (wheel_x > 127) wheel_x = 127;
    if (wheel_x < -128) wheel_x = -128;
    if (wheel_y > 127) wheel_y = 127;
    if (wheel_y < -128) wheel_y = -128;
    mev->wheel_x = (int8_t)wheel_x;
    mev->wheel_y = (int8_t)wheel_y;
    mev->buttons = g_endpoint_buttons;
    *n_out = n;
    return 0;
}

int sl_input_poll(sl_ctx_t *ctx, sl_input_frame_t *out) {
    if (!ctx || !out) return -1;

    peos_memset(out, 0, sizeof(*out));
    out->caps_lock_on = g_actionmod.caps_lock_on;

    peos_input_event_t evs[16];
    peos_mouse_event_t mev;
    uint64_t n = 0;
    int32_t abs[2] = {0, 0};
    uint8_t has_abs = 0u;
    int64_t mr = sl_input_read(ctx, evs, 16, &n, &mev, abs, &has_abs);
    if (mr < 0) return -1;
    uint64_t now_ns = peos_time_ns();

    // The controllers, when the desktop has them (gamepad.h): their keys
    // after the keyboard's, their motion and buttons on the mouse's. The
    // mouse itself used shows the pointer again.
    {
        static uint8_t prev_endpoint;
        if (has_abs || mev.dx || mev.dy || mev.wheel_x || mev.wheel_y || mev.buttons != prev_endpoint) {
            sl_gamepad_mouse_used();
            out->used = 1u;
        }
        if (n) out->used = 1u;
        if (n) sl_gamepad_keyboard_used();   // the keyboard's own keys (the controllers' come after)
        prev_endpoint = mev.buttons;
        // The cross on Starlight's pieces (the ring) or on the app in front.
        {
            static const void *prev_front;
            sl_window_t *front = sl_window_get_focused();
            int has_window = front && !front->minimized;
            int focus_changed = (const void *)front != prev_front;
            prev_front = front;
            int modal = sl_gamepad_pointer_hidden() ? sl_focus_modal(ctx) : 0;
            uint32_t nd = 0u;
            uint8_t want_manager = 0u;
            sl_gamepad_desk_ring(has_window, modal, focus_changed, ctx->pad_dirs, &nd, &want_manager);
            ctx->pad_ndirs = (uint8_t)nd;
            if (want_manager && sl_hub_shown(ctx)) sl_hub_search(ctx);   // Y in Artemis: its search
            else if (want_manager) sl_launcher_key_toggle(ctx);
            if (sl_gamepad_take_app_menu()) sl_windows_app_menu(ctx);
        }
        uint32_t kn = (uint32_t)n;
        int32_t wy = mev.wheel_y;
        uint8_t log_pos = 0u;
        sl_gamepad_desk_take(evs, 16u, &kn, &mev.dx, &mev.dy, &wy, &mev.buttons, &log_pos);
        n = kn;
        if (wy > 127) wy = 127;
        if (wy < -128) wy = -128;
        mev.wheel_y = (int8_t)wy;
        ctx->pad_log_pos = log_pos;
        uint8_t hidden = (uint8_t)sl_gamepad_pointer_hidden();
        if (hidden != ctx->cursor_hidden) {
            ctx->cursor_hidden = hidden;
            if (ctx->hw_cursor) (void)peos_cursor_set_visible(hidden ? 0 : 1);
            sl_sw_cursor_dirty(ctx);
        }
    }

    for (uint64_t i = 0; i < n; i++) {
        if (sl_actionmod_filter_event(out, &evs[i], now_ns)) {
            continue;
        }
        sl_repeat_on_key_event(&evs[i], now_ns);
        if (out->key_event_count < 16u) {
            out->key_events[out->key_event_count++] = evs[i];
        }
    }

    sl_actionmod_tick(out, now_ns);
    out->caps_lock_on = g_actionmod.caps_lock_on;

    sl_emit_synthetic_repeats(out, now_ns);

    if (mr >= 0) {
        out->mouse_dx = mev.dx;
        out->mouse_dy = mev.dy;
        out->mouse_wheel_x = (int32_t)mev.wheel_x;
        out->mouse_wheel_y = (int32_t)mev.wheel_y;

        uint32_t old_x = ctx->cursor_x;
        uint32_t old_y = ctx->cursor_y;

        // Absolute positions are on the screen; with an interface scale the
        // cursor lives in the smaller logical frame.
        if (has_abs && ctx->upscaled) {
            abs[0] = (int32_t)sl_upscale_to_logical_x(&ctx->upscale, abs[0]);
            abs[1] = (int32_t)sl_upscale_to_logical_y(&ctx->upscale, abs[1]);
        }
        // A tablet says where it is, not how far it went: that is from the last place.
        static int32_t last_abs[2];
        static uint8_t abs_known;
        int32_t went_x = mev.dx, went_y = mev.dy;
        if (has_abs) {
            if (abs_known) {
                went_x += abs[0] - last_abs[0];
                went_y += abs[1] - last_abs[1];
            }
            last_abs[0] = abs[0] + mev.dx;
            last_abs[1] = abs[1] + mev.dy;
            abs_known = 1u;
        }
        if (ctx->pointer_locked) {   // it stays where it is (app_host.c sends the motion on)
            has_abs = 0u;
            mev.dx = mev.dy = 0;
        }
        int64_t nx = (has_abs ? (int64_t)abs[0] : (int64_t)ctx->cursor_x) + (int64_t)mev.dx;
        int64_t ny = (has_abs ? (int64_t)abs[1] : (int64_t)ctx->cursor_y) + (int64_t)mev.dy;

        if (nx < 0) nx = 0;
        if (ny < 0) ny = 0;
        if (ctx->fb.width > 0 && nx >= (int64_t)ctx->fb.width) nx = (int64_t)ctx->fb.width - 1;
        if (ctx->fb.height > 0 && ny >= (int64_t)ctx->fb.height) ny = (int64_t)ctx->fb.height - 1;

        ctx->cursor_x = (uint32_t)nx;
        ctx->cursor_y = (uint32_t)ny;
        out->mouse_moved = (ctx->cursor_x != old_x || ctx->cursor_y != old_y) ? 1u : 0u;
        if (has_abs) {
            out->mouse_dx = (int32_t)ctx->cursor_x - (int32_t)old_x;
            out->mouse_dy = (int32_t)ctx->cursor_y - (int32_t)old_y;
        }
        if (ctx->pointer_locked) {
            out->mouse_dx = went_x;
            out->mouse_dy = went_y;
        }

        out->mouse_buttons = mev.buttons;
        uint8_t left_now = (uint8_t)(mev.buttons & 0x01u);
        uint8_t left_prev = (uint8_t)(g_prev_mouse_buttons & 0x01u);
        uint8_t right_now = (uint8_t)(mev.buttons & 0x02u);
        uint8_t right_prev = (uint8_t)(g_prev_mouse_buttons & 0x02u);
        out->mouse_left_pressed = (left_now && !left_prev) ? 1u : 0u;
        out->mouse_left_released = (!left_now && left_prev) ? 1u : 0u;
        // a click with Super held: letting it go opens nothing
        if (g_classic_on && g_classic.super_ && (out->mouse_left_pressed || (right_now && !right_prev))) {
            g_classic.super_used = 1u;
            if (g_actionmod.state == SL_ACTIONMOD_PRESSED) g_actionmod.state = SL_ACTIONMOD_CHORD_USED;
        }
        out->mouse_right_pressed = (right_now && !right_prev) ? 1u : 0u;
        out->mouse_right_released = (!right_now && right_prev) ? 1u : 0u;
        out->mouse_middle_pressed = ((mev.buttons & 0x04u) && !(g_prev_mouse_buttons & 0x04u)) ? 1u : 0u;

        uint8_t buttons_changed = (mev.buttons != g_prev_mouse_buttons) ? 1u : 0u;
        out->mouse_updated = (out->mouse_moved ||
                              (ctx->pointer_locked && (out->mouse_dx || out->mouse_dy)) ||
                              buttons_changed ||
                              out->mouse_wheel_x != 0 ||
                              out->mouse_wheel_y != 0) ? 1u : 0u;

        g_prev_mouse_buttons = mev.buttons;
        // The ring moved, or what it is on did: the hidden pointer goes with it,
        // so the piece shows as under the mouse and A clicks it.
        if (sl_gamepad_ring()) {
            int32_t fx = 0, fy = 0;
            if (sl_focus_input(ctx, ctx->pad_dirs, ctx->pad_ndirs, &fx, &fy) && fx >= 0 && fy >= 0 &&
                (uint32_t)fx < ctx->fb.width && (uint32_t)fy < ctx->fb.height) {
                out->mouse_dx += fx - (int32_t)ctx->cursor_x;
                out->mouse_dy += fy - (int32_t)ctx->cursor_y;
                ctx->cursor_x = (uint32_t)fx;
                ctx->cursor_y = (uint32_t)fy;
                out->mouse_moved = 1u;
                out->mouse_updated = 1u;
            }
        } else {
            sl_focus_off(ctx);
        }
        ctx->pad_ndirs = 0u;
        if (ctx->pad_log_pos) {
            ctx->pad_log_pos = 0u;
            printf("starlight: pad: pointer at %u,%u\n", (unsigned)ctx->cursor_x, (unsigned)ctx->cursor_y);
        }
    }

    return 0;
}
