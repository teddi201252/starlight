#include "keys_classic.h"
#include "peos/peos.h"

#define K_F4 0x003Eu

static uint32_t key_ix(uint16_t code) {
    return (code & 0xFFu) + ((code & 0xFF00u) == 0xE000u ? 256u : 0u);
}

static uint8_t bit_get(const uint8_t *set, uint32_t i) {
    return (uint8_t)((set[i / 8u] >> (i % 8u)) & 1u);
}

static void bit_put(uint8_t *set, uint32_t i, uint8_t on) {
    if (on) set[i / 8u] |= (uint8_t)(1u << (i % 8u));
    else set[i / 8u] &= (uint8_t)~(1u << (i % 8u));
}

static uint8_t *modifier(sl_classic_t *st, uint16_t code, uint8_t *bit) {
    *bit = 1u;
    switch (code) {
    case PEOS_KEY_LCTRL: return &st->ctrl;
    case PEOS_KEY_LSHIFT: return &st->shift;
    case PEOS_KEY_LALT: return &st->alt;
    case PEOS_KEY_LSUPER: return &st->super_;
    default: break;
    }
    *bit = 2u;
    switch (code) {
    case PEOS_KEY_RCTRL: return &st->ctrl;
    case PEOS_KEY_RSHIFT: return &st->shift;
    case PEOS_KEY_RALT: return &st->alt;
    case PEOS_KEY_RSUPER: return &st->super_;
    default: return 0;
    }
}

void sl_classic_key(sl_classic_t *st, uint16_t code, uint8_t pressed, sl_classic_out_t *out) {
    uint32_t ix = key_ix(code);
    uint8_t held = bit_get(st->down, ix), bit;
    out->cmds = 0u;
    out->swallow = 0u;
    out->shifted = st->shift ? 1u : 0u;
    bit_put(st->down, ix, pressed);

    uint8_t *mod = modifier(st, code, &bit);
    if (mod) {
        uint8_t before = *mod;
        if (pressed) *mod |= bit;
        else *mod &= (uint8_t)~bit;
        if (mod != &st->super_) return;
        // Super is the desktop's: the apps never see it
        out->swallow = 1u;
        if (pressed && !before) st->super_used = (st->ctrl || st->alt || st->shift) ? 1u : 0u;
        if (!pressed && before && !*mod) out->cmds |= SL_CLASSIC_SUPER_UP | (st->super_used ? 0u : SL_CLASSIC_APPS);
        return;
    }
    if (!pressed) {
        if (code == PEOS_KEY_H && st->listening) {   // also after Super was let go
            st->listening = 0u;
            out->cmds |= SL_CLASSIC_WRITE;
        }
        if (bit_get(st->kept, ix)) {
            bit_put(st->kept, ix, 0u);
            out->swallow = 1u;
        }
        return;
    }
    if (code == PEOS_KEY_CAPSLOCK) {   // the usual Caps Lock, at once; its key goes to the apps
        if (!held) out->cmds |= SL_CLASSIC_CAPS;
        if (st->super_) st->super_used = 1u;
        return;
    }
    if (st->super_) {   // every key with Super is the desktop's
        st->super_used = 1u;
        out->swallow = 1u;
        bit_put(st->kept, ix, 1u);
        if (held) return;
        out->cmds |= SL_CLASSIC_OTHER_KEY;
        if (code == PEOS_KEY_V) out->cmds |= SL_CLASSIC_HISTORY;
        else if (code == PEOS_KEY_M) out->cmds |= SL_CLASSIC_MIN;
        else if (code == PEOS_KEY_S && st->shift) out->cmds |= SL_CLASSIC_SHOT;
        else if (code == PEOS_KEY_RIGHT) out->cmds |= SL_CLASSIC_TRACK_NEXT;
        else if (code == PEOS_KEY_LEFT) out->cmds |= SL_CLASSIC_TRACK_PREV;
        else if (code == PEOS_KEY_H) {
            st->listening = 1u;
            out->cmds |= SL_CLASSIC_LISTEN;
        }
        return;
    }
    if (bit_get(st->kept, ix)) {   // the repeats of a key that was a shortcut, its modifier let go
        out->swallow = 1u;
        return;
    }
    // Alt, the left one: AltGr writes characters
    if ((st->alt & 1u) && !st->ctrl && (code == PEOS_KEY_TAB || code == K_F4)) {
        bit_put(st->kept, ix, 1u);
        out->swallow = 1u;
        if (!held) out->cmds |= code == PEOS_KEY_TAB ? SL_CLASSIC_NEXT : SL_CLASSIC_CLOSE;
        return;
    }
    // Ctrl and a letter: the command, and the key too (a page, a game or the
    // terminal have their own use for it; a field does not write it)
    if (st->ctrl && !st->alt && !held) {
        if (code == PEOS_KEY_C) out->cmds |= SL_CLASSIC_COPY;
        else if (code == PEOS_KEY_X && !st->shift) out->cmds |= SL_CLASSIC_CUT;
        else if (code == PEOS_KEY_V) out->cmds |= SL_CLASSIC_PASTE;
        else if (code == PEOS_KEY_Z) out->cmds |= st->shift ? SL_CLASSIC_REDO : SL_CLASSIC_UNDO;
        else if (code == PEOS_KEY_Y && !st->shift) out->cmds |= SL_CLASSIC_REDO;
    }
}
