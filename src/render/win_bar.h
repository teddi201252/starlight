#pragma once
// A window's title bar from left to right (docs/skin-colors-plan.md, phase
// 17): which items are on each side and where they go. Plain C, no state:
// Starlight (window.c), the theme's miniature (theme_preview.c) and the host
// test (tests/host/test_win_bar.c) use the same code.
//
// The skin says it with "metrics window layout=LEFT:MIDDLE:RIGHT": each side
// a list of close, min, max, dot (the accent dot), title; the middle "title"
// or nothing. Each item once at most; the title last on the left or first on
// the right. Without layout= the older keys say it (sl_bar_layout_keys).

#include <stdint.h>

enum { SL_BAR_CLOSE = 0, SL_BAR_MIN = 1, SL_BAR_MAX = 2, SL_BAR_DOT = 3, SL_BAR_TITLE = 4 };

typedef struct {
    uint8_t nside[2];
    int8_t side[2][5];     // [0] the left side from the left edge, [1] the right side as written
    uint8_t title_mid;     // the title in the middle
    uint8_t nbtn;          // the buttons there are (in no particular order)
    int8_t btn[3];
} sl_bar_layout_t;

typedef struct {
    uint32_t pad_x;        // the dot's distance from its edge
    uint32_t btn, btn_gap; // a button's width, the room between two buttons
    uint32_t btn_x;        // the outermost button's distance from its edge
    uint32_t title_x;      // the title's, first on its side (and a side's end when it is empty)
} sl_bar_sizes_t;

typedef struct {
    int32_t x[4];          // from the window's left edge: SL_BAR_CLOSE..SL_BAR_DOT
    uint8_t on[4];         // which of them are there
    int32_t tl, tr;        // the title's room
    uint8_t title;         // 0 none, 1 at the room's left, 2 centred, 3 at its right
} sl_bar_place_t;

// The skin's layout= word: 1 and *out, or 0 and *why (out unchanged).
int sl_bar_layout_parse(const char *word, sl_bar_layout_t *out, const char **why);
// What the older keys say: the buttons (the first the outermost) on the right
// or the left, the dot opposite, the title in the middle or ("title=left")
// on the left side, after what is there.
void sl_bar_layout_keys(sl_bar_layout_t *l, int buttons_right, int title_left, int accent_dot, const int8_t *order,
                        uint8_t nbtn);
// The items of a bar W wide: each side from its edge inwards, buttons btn_gap
// apart, 12 px between other neighbours, 12 px between a side and the title.
void sl_bar_place(const sl_bar_layout_t *l, const sl_bar_sizes_t *z, uint32_t w, sl_bar_place_t *out);
