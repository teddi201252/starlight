#include "modal_keys.h"

#include "starlight_internal.h"

static int code_in(const uint16_t *a, uint32_t n, uint16_t code) {
    for (uint32_t i = 0u; i < n; i++)
        if (a[i] == code) return 1;
    return 0;
}

static int code_out(uint16_t *a, uint32_t *n, uint16_t code) {
    for (uint32_t i = 0u; i < *n; i++) {
        if (a[i] != code) continue;
        a[i] = a[--*n];
        return 1;
    }
    return 0;
}

void sl_modal_keys_begin(sl_modal_keys_t *k) {
    k->nheld = sl_input_keys_held(k->held, SL_INPUT_HELD_MAX);
    k->ntaken = 0u;
}

// The release of a key pressed on the app before the window came.
static void to_the_app(sl_ctx_t *ctx, const sl_input_frame_t *in, const peos_input_event_t *ev) {
    sl_window_t *front = sl_window_get_focused();
    sl_input_frame_t only = *in;
    only.mouse_left_pressed = only.mouse_left_released = only.mouse_right_pressed = only.mouse_right_released = 0u;
    only.mouse_wheel_x = only.mouse_wheel_y = 0;
    only.clipboard_cmds = 0u;
    if (front && front->task && front->task->on_input) front->task->on_input(ctx, &only, ev, front->task->userdata);
}

void sl_modal_keys_sort(sl_ctx_t *ctx, sl_modal_keys_t *k, sl_input_frame_t *in, int mine, const uint8_t *shown,
                        void (*key)(sl_ctx_t *ctx, const peos_input_event_t *ev, int repeat)) {
    uint8_t kept = 0u;
    for (uint8_t i = 0u; i < in->key_event_count; i++) {
        peos_input_event_t ev = in->key_events[i];
        if (!ev.pressed) {
            if (code_out(k->taken, &k->ntaken, ev.code)) {
                if (*shown) key(ctx, &ev, 0);
                continue;
            }
            (void)code_out(k->held, &k->nheld, ev.code);
            if (mine) {
                to_the_app(ctx, in, &ev);
                continue;
            }
        } else if (code_in(k->taken, k->ntaken, ev.code)) {
            if (*shown) key(ctx, &ev, 1);
            continue;
        } else if (*shown) {
            if (code_in(k->held, k->nheld, ev.code)) continue;
            if (k->ntaken < SL_INPUT_HELD_MAX) k->taken[k->ntaken++] = ev.code;
            key(ctx, &ev, 0);
            continue;
        } else if (mine) {
            continue;   // in the frame that closed it
        }
        in->key_events[kept++] = ev;
    }
    in->key_event_count = kept;
}
