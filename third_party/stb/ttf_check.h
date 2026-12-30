// A font from outside before stb_truetype reads it: that library trusts the
// file ("no security guarantee"), and a page chooses its fonts. Most of what
// it reads is within 16-bit steps of a table: those stay in the font's own
// memory when TTF_PAD zeros follow it (the caller's copy). What can lead
// anywhere is checked here: the 32-bit offsets, the glyph numbers, the
// glyphs made of glyphs. CFF outlines (OTTO) are not taken: their reader
// goes 512 MB past the table.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TTF_PAD (1u << 20)
#define TTF_DEPTH_MAX 8          // glyphs in glyphs in glyphs
#define TTF_POINTS_MAX 100000u   // of one glyph with all its parts
#define TTF_PART_COST 64u        // a part counts as points too: joining them copies
#define TTF_PAIRS_MAX 10000u     // GPOS's kerning tables: looked through for a pair

typedef struct {
    const uint8_t *d;
    size_t n;                // the font; TTF_PAD zeros after it
    const uint8_t *loca, *glyf;
    uint32_t glyphs;
    bool long_loca;
    uint32_t *points;        // of each glyph, once known, plus 1
    uint8_t *depth;
} ttf_t;

static uint32_t ttf_u16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t ttf_u32(const uint8_t *p) { return ttf_u16(p) << 16 | ttf_u16(p + 2); }

// The first table of this name: 0 if there is none (as stb_truetype).
static size_t ttf_table(const ttf_t *t, const char *tag) {
    uint32_t k = ttf_u16(t->d + 4);
    for (uint32_t i = 0; i < k; i++)
        if (!memcmp(t->d + 12 + 16 * i, tag, 4)) return ttf_u32(t->d + 12 + 16 * i + 8);
    return 0;
}

// A glyph and its parts: its points (0: empty), or -1. No glyph is a part of itself.
static int64_t ttf_glyph(ttf_t *t, uint32_t g, int level) {
    if (g >= t->glyphs) return 0;
    if (t->points[g]) return t->points[g] == UINT32_MAX ? -1 : (int64_t)t->points[g] - 1;
    if (level > TTF_DEPTH_MAX) return -1;
    t->points[g] = UINT32_MAX;   // being looked at
    size_t room = t->n - (size_t)(t->glyf - t->d);
    size_t from = t->long_loca ? ttf_u32(t->loca + 4 * g) : 2 * ttf_u16(t->loca + 2 * g);
    size_t to = t->long_loca ? ttf_u32(t->loca + 4 * g + 4) : 2 * ttf_u16(t->loca + 2 * g + 2);
    uint64_t pts = 0;
    if (from != to) {
        if (from > room) return -1;
        const uint8_t *p = t->glyf + from;
        int contours = (int16_t)ttf_u16(p);
        if (contours > 0) pts = 1u + ttf_u16(p + 10 + 2 * contours - 2);
        for (size_t at = 10, flags = contours < 0 ? 0x20 : 0; flags & 0x20;) {   // the parts, while more follow
            if (at > room - from) return -1;
            flags = ttf_u16(p + at);
            uint32_t part = ttf_u16(p + at + 2);
            int64_t k = ttf_glyph(t, part, level + 1);
            if (k < 0 || (pts += (uint64_t)k + TTF_PART_COST) > TTF_POINTS_MAX) return -1;
            if (part < t->glyphs && t->depth[part] >= t->depth[g]) t->depth[g] = (uint8_t)(t->depth[part] + 1u);
            if (t->depth[g] > TTF_DEPTH_MAX) return -1;
            at += 4;
            if (flags & 2) at += flags & 1 ? 4 : 2;   // (else placed by points: not read, as stb_truetype)
            at += flags & 0x08 ? 2 : flags & 0x40 ? 4 : flags & 0x80 ? 8 : 0;
        }
    }
    t->points[g] = (uint32_t)pts + 1u;
    return (int64_t)pts;
}

// Every map from characters to glyphs: glyph numbers of 16 bits at most.
static bool ttf_cmap(const ttf_t *t, size_t cmap) {
    uint32_t maps = ttf_u16(t->d + cmap + 2);
    for (uint32_t i = 0; i < maps; i++) {
        size_t off = cmap + ttf_u32(t->d + cmap + 4 + 8 * i + 4);
        if (off > t->n) return false;
        const uint8_t *m = t->d + off;
        uint32_t format = ttf_u16(m);
        if (format != 12 && format != 13) continue;
        uint32_t groups = ttf_u32(m + 12);
        if (groups > (t->n - off) / 12) return false;
        for (uint32_t k = 0; k < groups; k++) {
            const uint8_t *g = m + 16 + 12 * (size_t)k;
            uint32_t a = ttf_u32(g), b = ttf_u32(g + 4), first = ttf_u32(g + 8);
            if (first > 0xFFFF || (format == 12 && b > a && b - a > 0xFFFF - first)) return false;
        }
    }
    return true;
}

// GPOS's kerning by classes: its matrix is the only thing there past 16 bits.
static bool ttf_gpos(const ttf_t *t, size_t gpos) {
    const uint8_t *list = t->d + gpos + ttf_u16(t->d + gpos + 8);
    uint32_t lookups = ttf_u16(list), pairs = 0;
    for (uint32_t i = 0; i < lookups; i++) {
        const uint8_t *l = list + ttf_u16(list + 2 + 2 * i);
        if (ttf_u16(l) != 2) continue;
        uint32_t subs = ttf_u16(l + 4);
        if ((pairs += subs) > TTF_PAIRS_MAX) return false;
        for (uint32_t k = 0; k < subs; k++) {
            const uint8_t *s = l + ttf_u16(l + 6 + 2 * k);
            size_t at = (size_t)(s - t->d);
            if (at > t->n) return false;
            if (ttf_u16(s) == 2 && 16 + 2 * (uint64_t)ttf_u16(s + 12) * ttf_u16(s + 14) > t->n - at) return false;
        }
    }
    return true;
}

// d[0..n) and TTF_PAD zeros after it: whether stb_truetype can have it.
static bool ttf_check(const uint8_t *d, size_t n) {
    ttf_t t = { .d = d, .n = n };
    if (n < 12 || n > (512u << 20) || (memcmp(d, "\0\1\0\0", 4) && memcmp(d, "true", 4))) return false;
    uint32_t tables = ttf_u16(d + 4);
    if (12 + 16 * (size_t)tables > n) return false;
    for (uint32_t i = 0; i < tables; i++)
        if (ttf_u32(d + 12 + 16 * i + 8) > n) return false;
    size_t cmap = ttf_table(&t, "cmap"), head = ttf_table(&t, "head"), glyf = ttf_table(&t, "glyf"),
           loca = ttf_table(&t, "loca"), maxp = ttf_table(&t, "maxp"), gpos = ttf_table(&t, "GPOS");
    if (!cmap || !head || !glyf || !loca || !maxp) return false;
    uint32_t em = ttf_u16(d + head + 18);   // units an em: divided by
    if (em < 16 || em > 16384) return false;
    if (!ttf_cmap(&t, cmap) || (gpos && !ttf_gpos(&t, gpos))) return false;
    t.glyphs = ttf_u16(d + maxp + 4);
    t.long_loca = ttf_u16(d + head + 50) != 0;
    t.glyf = d + glyf;
    t.loca = d + loca;
    t.points = calloc((size_t)t.glyphs + 1u, sizeof(uint32_t));
    t.depth = calloc((size_t)t.glyphs + 1u, 1);
    bool ok = t.points && t.depth;
    for (uint32_t g = 0; g < t.glyphs && ok; g++) ok = ttf_glyph(&t, g, 0) >= 0;
    free(t.points);
    free(t.depth);
    return ok;
}
