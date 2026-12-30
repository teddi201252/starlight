#pragma once

// The keys while a window of Starlight's own has all of them (ask_open.c,
// pick.c). A key that was down when it came is the app's: its repeats go
// nowhere and its release goes to the app, or it would think it still down.
// A key pressed on the window is the window's to the end: its repeats and
// its release never reach the app, not even when it is what closed it.

#include "starlight_input.h"

typedef struct {
    uint16_t held[SL_INPUT_HELD_MAX], taken[SL_INPUT_HELD_MAX];
    uint32_t nheld, ntaken;
} sl_modal_keys_t;

void sl_modal_keys_begin(sl_modal_keys_t *k);   // the window has just come
// Sorts the keys of `in`: the window's go to key (repeat: still down), the
// app's releases to the app in front; what is left stays in `in`. mine: the
// window was there when the frame began; *shown: it still is.
void sl_modal_keys_sort(sl_ctx_t *ctx, sl_modal_keys_t *k, sl_input_frame_t *in, int mine, const uint8_t *shown,
                        void (*key)(sl_ctx_t *ctx, const peos_input_event_t *ev, int repeat));
