#include "svg_icon.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wshadow"
#define NANOSVG_IMPLEMENTATION
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvg/nanosvg.h"
#include "nanosvg/nanosvgrast.h"
#pragma GCC diagnostic pop

// As skb_canvas_bgra: a float in 0..1 to a byte, rounded.
static uint8_t svg_to8(float v) {
    v = v * 255.0f + 0.5f;
    return (uint8_t)(v < 0.0f ? 0.0f : (v > 255.0f ? 255.0f : v));
}

uint8_t *sl_svg_icon(const char *path, uint32_t size) {
    if (!path || !size || size > 512u) return NULL;
    NSVGimage *svg = nsvgParseFromFile(path, "px", 96.0f);   // as tools/slskin
    if (!svg) return NULL;
    uint8_t *out = NULL;
    unsigned char *rgba = (unsigned char *)calloc((size_t)size * size, 4u);
    NSVGrasterizer *rast = nsvgCreateRasterizer();
    if (rgba && rast && svg->shapes && svg->width > 0.0f) {
        nsvgRasterize(rast, svg, 0.0f, 0.0f, (float)size / svg->width, rgba, (int)size, (int)size, (int)size * 4);
        out = (uint8_t *)malloc((size_t)size * size * 4u);
        // draw_icon over an empty canvas, then skb_canvas_bgra: colour times
        // alpha, premultiplied, blue first
        for (size_t i = 0; out && i < (size_t)size * size; i++) {
            float a = rgba[i * 4 + 3] / 255.0f;
            out[i * 4 + 0] = svg_to8(rgba[i * 4 + 2] / 255.0f * a);
            out[i * 4 + 1] = svg_to8(rgba[i * 4 + 1] / 255.0f * a);
            out[i * 4 + 2] = svg_to8(rgba[i * 4 + 0] / 255.0f * a);
            out[i * 4 + 3] = svg_to8(a);
        }
    }
    if (rast) nsvgDeleteRasterizer(rast);
    free(rgba);
    nsvgDelete(svg);
    return out;
}
