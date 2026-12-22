#pragma once

#include "starlight_input.h"

#include <stdint.h>

void sl_clipboard_shutdown(void);
uint8_t sl_clipboard_set_text(const char *text, uint32_t text_len);
const char *sl_clipboard_current_text(uint32_t *out_len);
uint8_t sl_clipboard_has_text(void);   // the copy in use is a text
uint8_t sl_clipboard_has_any(void);
// Pictures (docs/release-1.0.0-plan.md, phase 16): 0xAARRGGBB pixels, not
// premultiplied, copied into the clipboard's own memory, with a name (a
// file's, "" for none). The oldest pictures go when all of them take more
// than SL_CLIPBOARD_IMAGES_BYTES.
#define SL_CLIPBOARD_MAX_PIXELS (16u * 1024u * 1024u)       // 64 MiB, what shared memory may hold
#define SL_CLIPBOARD_IMAGES_BYTES (96ull * 1024ull * 1024ull)
#define SL_CLIPBOARD_NAME_MAX 128u
uint8_t sl_clipboard_set_image(const uint32_t *px, uint32_t w, uint32_t h, const char *name);
const uint32_t *sl_clipboard_current_image(uint32_t *w, uint32_t *h, const char **name);
enum { SL_CLIPBOARD_NONE = 0, SL_CLIPBOARD_TEXT = 1, SL_CLIPBOARD_IMAGE = 2 };
uint32_t sl_clipboard_kind(void);      // of the copy in use
// The pills: the picture just copied, one pasted, one where only text goes.
void sl_clipboard_notify_image(sl_ctx_t *ctx);
void sl_clipboard_notify_pasted(sl_ctx_t *ctx);
void sl_clipboard_notify_text_only(sl_ctx_t *ctx);
// The manager opens; the item chosen there is then pasted (a field's menu).
void sl_clipboard_open_manager_then_paste(void);
void sl_clipboard_set_feedback_config(uint8_t audio_enabled, uint8_t visual_enabled);
void sl_clipboard_notify_copy(sl_ctx_t *ctx, const char *text, uint32_t text_len,
                              int32_t start_x, int32_t start_y,
                              int32_t end_x, int32_t end_y);
void sl_clipboard_tick(sl_ctx_t *ctx);
// The copy's pill and Caps's ring move every frame while they are there.
void sl_clipboard_wake(void);

uint8_t sl_clipboard_handle_input(sl_ctx_t *ctx, sl_input_frame_t *frame,
                                  uint8_t *out_changed, uint8_t *out_full_redraw);
void sl_clipboard_overlay_bounds(const sl_ctx_t *ctx,
                                 uint32_t *out_x, uint32_t *out_y,
                                 uint32_t *out_w, uint32_t *out_h);
void sl_clipboard_render_overlay(sl_ctx_t *ctx);
