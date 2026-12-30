// The dashed lines of an SVG nanosvg would never end: it cuts a line dash by
// dash, so a line billions of dashes long takes hours, and one whose dashes
// are too short for a float at its place never moves on. Those are drawn
// whole, as those so far that their squares fit no float. After nsvgParse, before nsvgRasterize (nanosvg.h included first).
#pragma once

#include <math.h>

#define SVG_DASHES_MAX 100000.0f

static void svg_tame_dashes(NSVGimage *svg) {
    for (NSVGshape *s = svg->shapes; s; s = s->next) {
        if (s->strokeDashCount <= 0) continue;
        float all = 0, length = 0, far = 0;
        for (int i = 0; i < s->strokeDashCount; i++) all += s->strokeDashArray[i];
        for (const NSVGpath *p = s->paths; p; p = p->next) {
            // a curve is no longer than the lines through its control points
            for (int i = 0; i < 2 * p->npts; i++) {
                far = fmaxf(far, fabsf(p->pts[i]));
                length += fabsf(p->pts[i] - p->pts[i < 2 ? 2 * p->npts - 2 + i : i - 2]);   // (closed too)
            }
        }
        // (written so that a NaN fails it)
        if (!(all > 0 && length / all * (float)s->strokeDashCount < SVG_DASHES_MAX && far / all < SVG_DASHES_MAX && far < 1e12f)) s->strokeDashCount = 0;
    }
}
