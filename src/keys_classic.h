#pragma once

// The regular shortcuts (docs/release-1.0.0-plan.md, phase 19), for who does
// not want PeOS's: Ctrl+C, Alt+Tab, Super. What a key means, and whether the
// apps see it; no drawing and no system calls, so the host tests check it
// (tests/host/test_keys_classic.c). starlight_input.c turns the answer into
// the same commands Caps gives: the apps do not know which way it is.

#include <stdint.h>

#define SL_CLASSIC_COPY    (1u << 0)   // Ctrl+C
#define SL_CLASSIC_CUT     (1u << 1)   // Ctrl+X
#define SL_CLASSIC_PASTE   (1u << 2)   // Ctrl+V
#define SL_CLASSIC_UNDO    (1u << 3)   // Ctrl+Z
#define SL_CLASSIC_REDO    (1u << 4)   // Ctrl+Y, Ctrl+Shift+Z
#define SL_CLASSIC_HISTORY (1u << 5)   // Super+V: the copies of before
#define SL_CLASSIC_NEXT    (1u << 6)   // Alt+Tab
#define SL_CLASSIC_CLOSE   (1u << 7)   // Alt+F4
#define SL_CLASSIC_MIN     (1u << 8)   // Super+M
#define SL_CLASSIC_APPS    (1u << 9)   // Super alone, let go
#define SL_CLASSIC_SHOT    (1u << 10)  // Super+Shift+S
#define SL_CLASSIC_LISTEN  (1u << 11)  // Super+H pressed: dictate
#define SL_CLASSIC_WRITE   (1u << 12)  // H let go
#define SL_CLASSIC_CAPS    (1u << 13)  // Caps Lock: on or off
#define SL_CLASSIC_TRACK_NEXT (1u << 14)   // Super and an arrow: the music
#define SL_CLASSIC_TRACK_PREV (1u << 15)
#define SL_CLASSIC_SUPER_UP   (1u << 16)   // the last Super let go (a gesture ends)
#define SL_CLASSIC_OTHER_KEY  (1u << 17)   // a key while Super is held (a gesture stops)

typedef struct {
    uint8_t ctrl, shift, alt, super_;  // bit 0 the left one, bit 1 the right one
    uint8_t super_used;                // a key, a click or a gesture with it: letting it go opens nothing
    uint8_t listening;
    uint8_t down[64];                  // the keys held (a repeat is not a press), E0 ones after the others
    uint8_t kept[64];                  // pressed as a shortcut: the apps do not see them let go either
} sl_classic_t;

typedef struct {
    uint32_t cmds;       // SL_CLASSIC_*
    uint8_t swallow;     // the apps do not get this key
    uint8_t shifted;     // Shift was held too (Ctrl+Shift+C: the terminal copies)
} sl_classic_out_t;

void sl_classic_key(sl_classic_t *st, uint16_t code, uint8_t pressed, sl_classic_out_t *out);
