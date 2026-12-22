#pragma once

// The clipboard's thumbnails (design/appunti, "Con le immagini"): a picture
// whole inside a box, never cropped and never enlarged, over a checkerboard
// where it is transparent, with rounded corners and a hairline. Pure
// functions over buffers (tests/host/test_clip_thumb.c). A thumbnail is made
// once, when the picture is copied.

#include <stdint.h>

#include "blit.h"

typedef struct {
    uint32_t *px;        // w * h, 0xAARRGGBB with the colour premultiplied; malloc'd
    uint32_t w, h;
    uint8_t alpha;       // some pixel is not opaque
} sl_clip_thumb_t;

// The size of a w x h picture in a box_w x box_h box.
void sl_clip_thumb_fit(uint32_t w, uint32_t h, uint32_t box_w, uint32_t box_h, uint32_t *tw, uint32_t *th);
// The thumbnail of px (w x h, 0xAARRGGBB, not premultiplied). 0 without memory.
int sl_clip_thumb_make(const uint32_t *px, uint32_t w, uint32_t h, uint32_t box_w, uint32_t box_h, sl_clip_thumb_t *out);
void sl_clip_thumb_free(sl_clip_thumb_t *t);
// In the middle of the box at x, y, with corners of at most box_r - 2.
void sl_clip_thumb_draw(const sl_target_t *t, const sl_clip_thumb_t *th, int32_t x, int32_t y, uint32_t box_w,
                        uint32_t box_h, uint32_t box_r, uint8_t night);
// A flat rounded box: rgb at alpha (0..255).
void sl_clip_box(const sl_target_t *t, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t r, uint32_t rgb,
                 uint8_t alpha);
