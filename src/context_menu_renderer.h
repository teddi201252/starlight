#pragma once

#include "starlight.h"

#include <stddef.h>
#include <stdint.h>

typedef void (*sl_context_menu_label_fn)(uint32_t option_index, char *out, size_t out_cap, void *userdata);

void sl_context_menu_draw(sl_ctx_t *ctx,
                          uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                          uint32_t row_h,
                          uint32_t option_count,
                          uint32_t start_idx,
                          uint32_t visible_items,
                          int32_t hover_row,
                          uint8_t has_scrollbar,
                          sl_context_menu_label_fn label_fn,
                          void *label_userdata);

// An option whose label starts with this begins a group: the menu draws a
// line above it (not above the first row shown). The line is no option: the
// options keep their numbers (SLUI_MENU_GROUP, SLUI SDK 1.0.44).
#define SL_CONTEXT_MENU_GROUP '\035'

// A label past its group's mark, and *off for its "~" (there, but not now).
const char *sl_context_menu_text(const char *label, uint8_t *off);

// The menu's measures (the same for every menu): its padding, a row's
// height, its height with visible rows of the options at once (room for the
// lines of whichever show), its width for the options ("label\tkey"), the
// top of a row shown (from the menu's), and the row shown under (cx, cy)
// (-1: none, or a line). list_w: the width less a scrollbar; start: the
// first option shown.
uint32_t sl_context_menu_pad(sl_ctx_t *ctx);
uint32_t sl_context_menu_row_h(sl_ctx_t *ctx);
uint32_t sl_context_menu_height(sl_ctx_t *ctx, sl_context_menu_label_fn label_fn, void *label_userdata,
                                uint32_t option_count, uint32_t visible);
uint32_t sl_context_menu_row_top(sl_ctx_t *ctx, sl_context_menu_label_fn label_fn, void *label_userdata, uint32_t start,
                                 uint32_t row);
uint32_t sl_context_menu_width(sl_ctx_t *ctx, sl_context_menu_label_fn label_fn, void *label_userdata,
                               uint32_t option_count);
int32_t sl_context_menu_row_at(sl_ctx_t *ctx, sl_context_menu_label_fn label_fn, void *label_userdata, uint32_t x,
                               uint32_t y, uint32_t list_w, uint32_t h, uint32_t start, uint32_t rows, uint32_t cx,
                               uint32_t cy);
