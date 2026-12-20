// The skin's fonts (docs/skin-colors-plan.md, phases 8 and 12): "font NAME
// ROLE|FILE.ttf PX [digits|numbers]" baked into an 8-bit coverage atlas. Moved here from
// tools/slskin, the same code, so that Starlight bakes a theme's fonts as
// the tool bakes the system's.
//
// stb_truetype is compiled here, static, with the C library's maths (in PeOS
// libpeos's math.c, as slskin on every machine): render/font.c has its own
// copy with quicker approximations, which would give other glyphs.
#include "render/skin_bake.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wshadow"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#define STBTT_assert(x) ((void)0)
#include "stb/stb_truetype.h"
#pragma GCC diagnostic pop

static const uint32_t g_extra_codepoints[] = {
    0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC,
    0x2190, 0x2191, 0x2192, 0x2193,
    0x2212,   // the minus sign (the Calculator's keys and sums)
};

typedef struct {
    uint32_t cp;
    int glyph;
    int w, h, xoff, yoff;
    unsigned char *bmp;
    slsk_glyph_t out;
} bake_glyph_t;

// Tallest first; glyphs of the same height in their own order (the array's):
// qsort puts equal ones in any order, and the Mac's and PeOS's differ, so the
// atlas came out other inside PeOS (phase 7 of the native build).
static int cmp_height_desc(const void *a, const void *b) {
    const bake_glyph_t *ga = *(bake_glyph_t *const *)a, *gb = *(bake_glyph_t *const *)b;
    if (ga->h != gb->h) return gb->h - ga->h;
    return (ga > gb) - (ga < gb);
}

int skb_font(skb_t *s, const char *name, const uint8_t *ttf, size_t ttf_len, int px, int digits_only) {
    stbtt_fontinfo info;
    int offset = ttf_len >= 12u ? stbtt_GetFontOffsetForIndex(ttf, 0) : -1;
    if (offset < 0 || !stbtt_InitFont(&info, ttf, offset)) {
        skb_fail(s, "bad font", name);
        return -1;
    }
    if (px <= 0 || px > 256) {
        skb_fail(s, "bad font size", name);
        return -1;
    }
    // CSS font-size is the em size.
    float scale = stbtt_ScaleForMappingEmToPixels(&info, (float)px);

    uint32_t cps[256 + sizeof(g_extra_codepoints) / sizeof(g_extra_codepoints[0])];
    int ncp = 0;
    if (digits_only) {
        const char *d = digits_only == 2 ? " +,-.0123456789:e" : " 0123456789:";   // sorted, as the atlas wants
        for (; *d; d++) cps[ncp++] = (uint32_t)*d;
        if (digits_only == 2) cps[ncp++] = 0x2212;
    } else {
        for (uint32_t cp = 32; cp < 127; cp++) cps[ncp++] = cp;
        for (uint32_t cp = 160; cp < 256; cp++) cps[ncp++] = cp;
        // The rest (Latin Extended, Greek, Cyrillic, CJK...) is drawn when
        // it comes, from the face's file (render/glyphs.c, phase 12): baked
        // into every atlas it would weigh megabytes.
        for (size_t i = 0; i < sizeof(g_extra_codepoints) / sizeof(g_extra_codepoints[0]); i++) {
            cps[ncp++] = g_extra_codepoints[i];
        }
    }

    int rc = -1, count = 0, kern_count = 0, kern_cap = 0;
    bake_glyph_t *gl = calloc((size_t)ncp, sizeof(bake_glyph_t));
    bake_glyph_t **order = NULL;
    unsigned char *atlas = NULL;
    slsk_kern_t *kerns = NULL;
    if (!gl) goto out;
    for (int i = 0; i < ncp; i++) {
        int g = stbtt_FindGlyphIndex(&info, (int)cps[i]);
        if (g == 0 && cps[i] != ' ') continue;   // not in this font
        bake_glyph_t *b = &gl[count++];
        b->cp = cps[i];
        b->glyph = g;
        int adv, lsb;
        stbtt_GetGlyphHMetrics(&info, g, &adv, &lsb);
        b->out.codepoint = cps[i];
        b->out.advance = (uint16_t)lroundf(adv * scale * 64.0f);
        b->bmp = stbtt_GetGlyphBitmap(&info, scale, scale, g, &b->w, &b->h, &b->xoff, &b->yoff);
        b->out.xoff = (int16_t)b->xoff;
        b->out.yoff = (int16_t)b->yoff;
        b->out.w = (uint16_t)b->w;
        b->out.h = (uint16_t)b->h;
    }
    if (count == 0) {
        skb_fail(s, "a font without the letters", name);
        goto out;
    }

    // Shelf packing, tallest first, 1 px apart.
    int atlas_w = px <= 40 ? 512 : 1024;
    order = calloc((size_t)count, sizeof(*order));
    if (!order) goto out;
    for (int i = 0; i < count; i++) order[i] = &gl[i];
    qsort(order, (size_t)count, sizeof(*order), cmp_height_desc);
    int x = 1, y = 1, shelf = 0;
    for (int i = 0; i < count; i++) {
        bake_glyph_t *b = order[i];
        if (b->w + 2 > atlas_w) {
            skb_fail(s, "a glyph wider than the atlas", name);
            goto out;
        }
        if (x + b->w + 1 > atlas_w) {
            x = 1;
            y += shelf + 1;
            shelf = 0;
        }
        b->out.x = (uint16_t)x;
        b->out.y = (uint16_t)y;
        x += b->w + 1;
        if (b->h > shelf) shelf = b->h;
    }
    int atlas_h = y + shelf + 1;
    if (atlas_h > 65535) {
        skb_fail(s, "a font atlas too tall", name);
        goto out;
    }
    atlas = calloc((size_t)atlas_w * atlas_h, 1);
    if (!atlas) goto out;
    for (int i = 0; i < count; i++) {
        bake_glyph_t *b = &gl[i];
        for (int r = 0; r < b->h; r++) {
            memcpy(&atlas[(size_t)(b->out.y + r) * atlas_w + b->out.x], &b->bmp[r * b->w], (size_t)b->w);
        }
    }

    // Kerning pairs that move something.
    for (int a = 0; a < count; a++) {
        for (int b = 0; b < count; b++) {
            int k = stbtt_GetGlyphKernAdvance(&info, gl[a].glyph, gl[b].glyph);
            if (!k) continue;
            int adj = (int)lroundf(k * scale * 64.0f);
            if (!adj) continue;
            if (kern_count == kern_cap) {
                kern_cap = kern_cap ? kern_cap * 2 : 256;
                slsk_kern_t *grown = realloc(kerns, (size_t)kern_cap * sizeof(*kerns));
                if (!grown) goto out;
                kerns = grown;
            }
            kerns[kern_count++] = (slsk_kern_t){ (uint16_t)a, (uint16_t)b, (int16_t)adj, 0 };
        }
    }

    int asc, desc, gap;
    stbtt_GetFontVMetrics(&info, &asc, &desc, &gap);
    slsk_font_t hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.ascent = (int16_t)ceilf(asc * scale);
    hdr.descent = (int16_t)ceilf(-desc * scale);
    hdr.line_height = (int16_t)lroundf((asc - desc + gap) * scale);
    hdr.glyph_count = (uint16_t)count;
    hdr.kern_count = (uint16_t)kern_count;
    hdr.atlas_w = (uint16_t)atlas_w;
    hdr.atlas_h = (uint16_t)atlas_h;
    hdr.px = (uint16_t)px;
    hdr.glyphs_off = sizeof(hdr);
    hdr.kerns_off = hdr.glyphs_off + (uint32_t)count * sizeof(slsk_glyph_t);
    hdr.atlas_off = hdr.kerns_off + (uint32_t)kern_count * sizeof(slsk_kern_t);
    uint32_t size = hdr.atlas_off + (uint32_t)atlas_w * atlas_h;

    skb_entry_t *en = skb_add_entry(s, name, SLSK_KIND_FONT);
    if (!en) goto out;
    en->data = calloc(size, 1);
    if (!en->data) {
        skb_fail(s, "out of memory", name);
        goto out;
    }
    en->e.size = size;
    memcpy(en->data, &hdr, sizeof(hdr));
    for (int i = 0; i < count; i++) {
        memcpy(en->data + hdr.glyphs_off + (size_t)i * sizeof(slsk_glyph_t), &gl[i].out, sizeof(slsk_glyph_t));
    }
    if (kern_count) memcpy(en->data + hdr.kerns_off, kerns, (size_t)kern_count * sizeof(slsk_kern_t));
    memcpy(en->data + hdr.atlas_off, atlas, (size_t)atlas_w * atlas_h);
    rc = 0;

out:
    if (rc != 0) skb_fail(s, "out of memory", name);   // kept if something said more first
    if (gl) {
        for (int i = 0; i < count; i++) stbtt_FreeBitmap(gl[i].bmp, NULL);
    }
    free(kerns);
    free(atlas);
    free(order);
    free(gl);
    return rc;
}

// ------------------------------------------------- one glyph when it comes

struct skb_ttf {
    stbtt_fontinfo info;
};

skb_ttf_t *skb_ttf_open(const uint8_t *data, size_t len) {
    int offset = (data && len >= 12u) ? stbtt_GetFontOffsetForIndex(data, 0) : -1;
    if (offset < 0) return NULL;
    skb_ttf_t *f = calloc(1, sizeof(*f));
    if (f && !stbtt_InitFont(&f->info, data, offset)) {
        free(f);
        f = NULL;
    }
    return f;
}

void skb_ttf_close(skb_ttf_t *f) { free(f); }

int skb_ttf_has(const skb_ttf_t *f, uint32_t codepoint) {
    return f && stbtt_FindGlyphIndex(&f->info, (int)codepoint) != 0;
}

int skb_ttf_glyph(const skb_ttf_t *f, int px, uint32_t codepoint, slsk_glyph_t *out, uint8_t **bmp) {
    *bmp = NULL;
    memset(out, 0, sizeof(*out));
    if (!f || px <= 0 || px > 256) return -1;
    int g = stbtt_FindGlyphIndex(&f->info, (int)codepoint);
    if (g == 0) return -1;
    float scale = stbtt_ScaleForMappingEmToPixels(&f->info, (float)px);
    int adv, lsb, w = 0, h = 0, xoff = 0, yoff = 0;
    stbtt_GetGlyphHMetrics(&f->info, g, &adv, &lsb);
    unsigned char *b = stbtt_GetGlyphBitmap(&f->info, scale, scale, g, &w, &h, &xoff, &yoff);
    out->codepoint = codepoint;
    out->advance = (uint16_t)lroundf(adv * scale * 64.0f);
    out->xoff = (int16_t)xoff;
    out->yoff = (int16_t)yoff;
    out->w = (uint16_t)w;
    out->h = (uint16_t)h;
    if (b && w > 0 && h > 0) {
        *bmp = malloc((size_t)w * h);
        if (*bmp) memcpy(*bmp, b, (size_t)w * h);
    }
    stbtt_FreeBitmap(b, NULL);
    return 0;
}
