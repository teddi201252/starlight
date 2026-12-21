#include "skin.h"

#include <stdlib.h>
#include <string.h>

// In-bounds for [off, off + size) inside len, without overflow.
static int span_ok(uint64_t off, uint64_t size, uint64_t len) {
    return off <= len && size <= len - off;
}

static int font_ok(const uint8_t *data, uint32_t size) {
    if (size < sizeof(slsk_font_t)) return 0;
    const slsk_font_t *f = (const slsk_font_t *)(const void *)data;
    if (f->glyph_count == 0 || f->atlas_w == 0 || f->atlas_h == 0) return 0;
    if ((f->glyphs_off & 3u) || (f->kerns_off & 3u)) return 0;
    if (!span_ok(f->glyphs_off, (uint64_t)f->glyph_count * sizeof(slsk_glyph_t), size)) return 0;
    if (!span_ok(f->kerns_off, (uint64_t)f->kern_count * sizeof(slsk_kern_t), size)) return 0;
    if (!span_ok(f->atlas_off, (uint64_t)f->atlas_w * f->atlas_h, size)) return 0;

    const slsk_glyph_t *g = sl_skin_glyphs(f);
    for (uint32_t i = 0; i < f->glyph_count; i++) {
        if (i > 0 && g[i].codepoint <= g[i - 1].codepoint) return 0;   // sorted, no duplicates
        if ((uint32_t)g[i].x + g[i].w > f->atlas_w || (uint32_t)g[i].y + g[i].h > f->atlas_h) return 0;
    }
    const slsk_kern_t *k = (const slsk_kern_t *)(const void *)(data + f->kerns_off);
    for (uint32_t i = 0; i < f->kern_count; i++) {
        if (k[i].left >= f->glyph_count || k[i].right >= f->glyph_count) return 0;
        if (i > 0) {
            uint32_t a = ((uint32_t)k[i - 1].left << 16) | k[i - 1].right;
            uint32_t b = ((uint32_t)k[i].left << 16) | k[i].right;
            if (b <= a) return 0;
        }
    }
    return 1;
}

static int name_ok(const char *name) {
    if (name[0] == '\0') return 0;
    for (uint32_t i = 1; i < SLSK_NAME_MAX; i++) {
        if (name[i] == '\0') return 1;
    }
    return 0;
}

// A metrics entry: whole records, keys and words ended and of their letters.
static int metric_text_ok(const char *t, uint32_t cap, int word) {
    for (uint32_t i = 0; i < cap; i++) {
        char c = t[i];
        if (c == '\0') return word || i > 0;
        int ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
                 (word && (c == ',' || c == '.' || c == '-' || c == ':'));
        if (!ok) return 0;
    }
    return 0;
}

static int metrics_ok(const slsk_entry_t *e, const uint8_t *data) {
    if (e->width || e->height || e->size == 0 || e->size % sizeof(slsk_metric_t)) return 0;
    if (strncmp(e->name, SLSK_METRICS_PREFIX, sizeof(SLSK_METRICS_PREFIX) - 1u) != 0) return 0;
    const slsk_metric_t *m = (const slsk_metric_t *)(const void *)data;
    for (uint32_t i = 0; i < e->size / sizeof(slsk_metric_t); i++) {
        if (!metric_text_ok(m[i].key, SLSK_METRIC_KEY_MAX, 0) || !metric_text_ok(m[i].word, SLSK_METRIC_WORD_MAX, 1))
            return 0;
    }
    return 1;
}

static int ccolor_ok(const slsk_ccolor_t *c, int need) {
    if (!c->kind && !need) return 1;
    if (c->kind != SLSK_CC_RGB && c->kind != SLSK_CC_TOKEN) return 0;
    if (c->kind == SLSK_CC_TOKEN && c->token >= SLSK_TOK_COUNT) return 0;
    if (!c->to_kind) return 1;
    if (c->to_kind != SLSK_CC_RGB && c->to_kind != SLSK_CC_TOKEN) return 0;
    if (c->to_kind == SLSK_CC_TOKEN && c->to_token >= SLSK_TOK_COUNT) return 0;
    return c->pct <= 100u;
}

static int control_ok(const slsk_entry_t *e, const uint8_t *data) {
    if (e->size != sizeof(slsk_control_t) || e->width || e->height) return 0;
    const slsk_control_t *c = (const slsk_control_t *)(const void *)data;
    if (!ccolor_ok(&c->fill, 1) || c->count > SLSK_CONTROL_SHADOWS) return 0;
    for (uint32_t i = 0; i < c->count; i++) {
        const slsk_cshadow_t *sh = &c->shadows[i];
        if (sh->type > SLSK_CS_OUTLINE_AUTO) return 0;
        // a clear and the automatic outline need no colour
        if (!ccolor_ok(&sh->color, sh->type != SLSK_CS_CLEAR && sh->type != SLSK_CS_OUTLINE_AUTO)) return 0;
    }
    return 1;
}

static int entry_check(const slsk_entry_t *e, const uint8_t *buf, size_t len, uint64_t table_end, uint32_t version) {
    if (!name_ok(e->name)) return SL_SKIN_ERR_NAME;
    if (e->offset < table_end || (e->offset & 15u)) return SL_SKIN_ERR_OFFSET;
    if (!span_ok(e->offset, e->size, len)) return SL_SKIN_ERR_DATA;

    switch (e->kind) {
    case SLSK_KIND_OPAQUE:
    case SLSK_KIND_PREMUL:
    case SLSK_KIND_MASK: {
        uint64_t bpp = e->kind == SLSK_KIND_MASK ? 1u : 4u;
        if (e->width == 0 || e->height == 0) return SL_SKIN_ERR_PIXELS;
        if ((uint64_t)e->width * e->height * bpp != e->size) return SL_SKIN_ERR_PIXELS;
        // Either both insets of an axis are 0 (it does not stretch) or they
        // leave at least one pixel to stretch.
        if ((e->slice_l || e->slice_r) && (uint32_t)e->slice_l + e->slice_r >= e->width) return SL_SKIN_ERR_SLICES;
        if ((e->slice_t || e->slice_b) && (uint32_t)e->slice_t + e->slice_b >= e->height) return SL_SKIN_ERR_SLICES;
        if ((uint32_t)e->pad_l + e->pad_r >= e->width || (uint32_t)e->pad_t + e->pad_b >= e->height)
            return SL_SKIN_ERR_PADS;
        return SL_SKIN_OK;
    }
    case SLSK_KIND_FONT:
        return font_ok(buf + e->offset, e->size) ? SL_SKIN_OK : SL_SKIN_ERR_FONT;
    case SLSK_KIND_METRICS:
        if (version < 2u) return SL_SKIN_ERR_KIND;
        return metrics_ok(e, buf + e->offset) ? SL_SKIN_OK : SL_SKIN_ERR_METRICS;
    case SLSK_KIND_CONTROL:
        if (version < 3u) return SL_SKIN_ERR_KIND;
        return control_ok(e, buf + e->offset) ? SL_SKIN_OK : SL_SKIN_ERR_CONTROL;
    default:
        return SL_SKIN_ERR_KIND;
    }
}

int sl_skin_check(const uint8_t *buf, size_t len, uint32_t *bad_entry) {
    if (bad_entry) *bad_entry = 0u;
    if (!buf || len < sizeof(slsk_header_t)) return SL_SKIN_ERR_SHORT;
    if ((uintptr_t)buf & 15u) return SL_SKIN_ERR_ALIGN;
    const slsk_header_t *h = (const slsk_header_t *)(const void *)buf;
    if (h->magic != SLSK_MAGIC) return SL_SKIN_ERR_MAGIC;
    if (h->version < SLSK_VERSION_MIN || h->version > SLSK_VERSION) return SL_SKIN_ERR_VERSION;
    if (h->file_size != len) return SL_SKIN_ERR_SIZE;
    uint64_t table_end = sizeof(slsk_header_t) + (uint64_t)h->entry_count * sizeof(slsk_entry_t);
    if (h->entry_count == 0) return SL_SKIN_ERR_EMPTY;
    if (table_end > len) return SL_SKIN_ERR_TABLE;

    const slsk_entry_t *entries = (const slsk_entry_t *)(const void *)(buf + sizeof(slsk_header_t));
    for (uint32_t i = 0; i < h->entry_count; i++) {
        int r = entry_check(&entries[i], buf, len, table_end, h->version);
        if (r != SL_SKIN_OK) {
            if (bad_entry) *bad_entry = i;
            return r;
        }
    }
    return SL_SKIN_OK;
}

int sl_skin_parse(sl_skin_t *skin, uint8_t *buf, size_t len) {
    if (!skin) return 0;
    memset(skin, 0, sizeof(*skin));
    if (sl_skin_check(buf, len, NULL) != SL_SKIN_OK) return 0;
    const slsk_header_t *h = (const slsk_header_t *)(const void *)buf;
    skin->buf = buf;
    skin->len = len;
    skin->entries = (const slsk_entry_t *)(const void *)(buf + sizeof(slsk_header_t));
    skin->count = h->entry_count;
    return 1;
}

const sl_skin_t *g_sl_skin_retired;
const sl_skin_t *g_sl_skin_overlay;

int sl_skin_day_name(const char *name, char out[SLSK_NAME_MAX]) {
    // the "n" between dashes, or at the end after one: window-n-a, fin-n
    size_t l = strlen(name);
    if (l >= SLSK_NAME_MAX) return 0;
    for (size_t i = 1; i < l; i++) {
        if (name[i - 1u] != '-' || name[i] != 'n' || (name[i + 1u] != '-' && name[i + 1u] != '\0')) continue;
        // "-n" out: up to the dash before it, then from the dash after it (or the end)
        memcpy(out, name, i - 1u);
        memcpy(out + i - 1u, name + i + 1u, l - i);
        return 1;
    }
    return 0;
}

void sl_skin_set_overlay(const sl_skin_t *overlay, const sl_skin_t *retired) {
    g_sl_skin_overlay = overlay;
    g_sl_skin_retired = retired;
}

const slsk_entry_t *sl_skin_find(const sl_skin_t *skin, const char *name) {
    if (!skin || !name) return NULL;
    const sl_skin_t *o = g_sl_skin_overlay;
    if (o && o != skin) {   // the theme's surfaces first
        for (uint32_t i = 0; i < o->count; i++) {
            if (strcmp(o->entries[i].name, name) == 0) return &o->entries[i];
        }
        // A night piece ("window-n-a") a theme gives in one version only
        // ("window-a", SLSK_FLAG_THEME): that one serves the night too
        // (docs/skin-colors-plan.md, question 7).
        char day[SLSK_NAME_MAX];
        if (sl_skin_day_name(name, day)) {
            for (uint32_t i = 0; i < o->count; i++) {
                if ((o->entries[i].flags & SLSK_FLAG_THEME) && strcmp(o->entries[i].name, day) == 0)
                    return &o->entries[i];
            }
        }
    }
    for (uint32_t i = 0; i < skin->count; i++) {
        if (strcmp(skin->entries[i].name, name) == 0) return &skin->entries[i];
    }
    return NULL;
}

// One key of a group in one skin, or NULL.
static const slsk_metric_t *metric_in(const sl_skin_t *skin, const char *group, const char *key) {
    char name[SLSK_NAME_MAX];
    size_t pl = sizeof(SLSK_METRICS_PREFIX) - 1u, gl = strlen(group);
    if (pl + gl >= SLSK_NAME_MAX) return NULL;
    memcpy(name, SLSK_METRICS_PREFIX, pl);
    memcpy(name + pl, group, gl + 1u);
    for (uint32_t i = 0; i < skin->count; i++) {
        const slsk_entry_t *e = &skin->entries[i];
        if (e->kind != SLSK_KIND_METRICS || strcmp(e->name, name) != 0) continue;
        const slsk_metric_t *m = (const slsk_metric_t *)(const void *)(skin->buf + e->offset);
        for (uint32_t k = 0; k < e->size / sizeof(slsk_metric_t); k++) {
            if (strcmp(m[k].key, key) == 0) return &m[k];
        }
        return NULL;
    }
    return NULL;
}

const slsk_metric_t *sl_skin_metric(const sl_skin_t *skin, const char *group, const char *key) {
    if (!skin || !group || !key) return NULL;
    const sl_skin_t *o = g_sl_skin_overlay;
    const slsk_metric_t *m = (o && o != skin) ? metric_in(o, group, key) : NULL;
    return m ? m : metric_in(skin, group, key);
}

int32_t sl_skin_metric_int(const sl_skin_t *skin, const char *group, const char *key, int32_t def) {
    const slsk_metric_t *m = sl_skin_metric(skin, group, key);
    return (m && m->word[0] == '\0') ? m->value : def;
}

const char *sl_skin_metric_word(const sl_skin_t *skin, const char *group, const char *key, const char *def) {
    const slsk_metric_t *m = sl_skin_metric(skin, group, key);
    return (m && m->word[0]) ? m->word : def;
}

int sl_skin_glyph_index(const slsk_font_t *font, uint32_t codepoint) {
    const slsk_glyph_t *g = sl_skin_glyphs(font);
    int lo = 0, hi = (int)font->glyph_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g[mid].codepoint == codepoint) return mid;
        if (g[mid].codepoint < codepoint) lo = mid + 1;
        else hi = mid - 1;
    }
    return -1;
}

int sl_skin_kern(const slsk_font_t *font, int left, int right) {
    const slsk_kern_t *k = (const slsk_kern_t *)(const void *)((const uint8_t *)font + font->kerns_off);
    uint32_t key = ((uint32_t)left << 16) | (uint32_t)right;
    int lo = 0, hi = (int)font->kern_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t m = ((uint32_t)k[mid].left << 16) | k[mid].right;
        if (m == key) return k[mid].adjust;
        if (m < key) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0;
}

void sl_skin_free(sl_skin_t *skin) {
    if (!skin) return;
    free(skin->buf);
    memset(skin, 0, sizeof(*skin));
}
