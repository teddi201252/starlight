// Starlight's start (docs/boot-animation-plan.md, phase 3): the frames of
// the test page (design/avvio/animazioni-avvio.html) drawn into a 32-bit
// frame (0xAARRGGBB). No Starlight calls: tests/host/test_intro_draw.c
// draws them on the host too.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t w, h;          // the picture
    uint8_t *px;            // coverage, w x h
    uint8_t *tile;          // per 8x8 tile: 0 empty, 1 full, 2 mixed
    uint32_t tw, th;
} intro_level_t;

#define INTRO_LEVELS 10u

typedef struct {
    intro_level_t l[INTRO_LEVELS];
    uint32_t n;
} intro_pic_t;

typedef struct {
    intro_pic_t sun, peos, star;
    int ok;
} intro_pics_t;

// The pictures of intro_art.h decoded, with their smaller copies: 0, or -1.
int intro_pics_load(intro_pics_t *p);
void intro_pics_free(intro_pics_t *p);

typedef struct { int32_t x0, y0, x1, y1; } intro_box_t;   // x1, y1 past the end; empty when x1 <= x0

// One drawn piece: dest pixel (x, y) is the picture's point
// (cx_m + a dx + b dy, cy_m + c dx + d dy), dx and dy from (ecx, ecy).
typedef struct {
    const intro_pic_t *pic;
    float ecx, ecy, cx_m, cy_m;
    float a, b, c, d;
    float opacity;
    uint32_t level;
    int super;              // four samples a pixel (the picture larger than the screen's)
    intro_box_t box;
} intro_piece_t;

typedef struct {
    uint32_t width, height;
    uint32_t bg, ink;        // 0x00RRGGBB
    float layer;             // the whole layer's opacity (1 - the fade to the desktop)
    intro_piece_t sun, peos, star;
    // the horizon, in the sun's units from its centre: its rise, its cut's
    // and its own opacity; the sun's px a unit
    float sun_px, hill_dy, cut_op, hill_op;
    int horizon;
} intro_frame_t;

// The frame at t ms of the start (the test page's startFrame), the sun
// turned by `turn` radians clockwise (0 but while it waits for the desktop).
// `pieces` 0: only the ground (the start turned off: the fade alone).
void intro_frame_at(intro_frame_t *f, const intro_pics_t *p, uint32_t width, uint32_t height, int night,
                    float t_ms, float turn, int pieces);
// The pieces' boxes together (empty when nothing is drawn).
intro_box_t intro_frame_box(const intro_frame_t *f);
// The frame drawn in the rectangle (x, y, w, h) of a 32-bit frame (stride in
// bytes); under it, while the layer fades, what the frame already has.
void intro_draw_rect(const intro_frame_t *f, uint32_t *frame, size_t stride, uint32_t x, uint32_t y, uint32_t w,
                     uint32_t h);
