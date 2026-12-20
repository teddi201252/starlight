#pragma once

// The baked skin (skin.slsk, see slsk.h): validated once when it is loaded,
// then read in place. Nothing is copied or converted.

#include <stddef.h>
#include <stdint.h>

#include "slsk.h"

typedef struct {
    uint8_t *buf;                   // the whole file, owned by the skin
    size_t len;
    const slsk_entry_t *entries;
    uint32_t count;
} sl_skin_t;

// What is wrong with a file (sl_skin_check): SL_SKIN_OK, or the first fault
// found. Orion shows it (docs/skin-colors-plan.md, phase 5).
enum {
    SL_SKIN_OK = 0,
    SL_SKIN_ERR_SHORT,      // shorter than a header
    SL_SKIN_ERR_ALIGN,      // the buffer is not 16-byte aligned (the reader's fault)
    SL_SKIN_ERR_MAGIC,      // not a skin
    SL_SKIN_ERR_VERSION,    // a skin of another version
    SL_SKIN_ERR_SIZE,       // the header's size is not the file's
    SL_SKIN_ERR_EMPTY,      // no entries
    SL_SKIN_ERR_TABLE,      // the entry table goes past the end of the file
    SL_SKIN_ERR_NAME,       // an entry's name (empty, or not ended)
    SL_SKIN_ERR_OFFSET,     // an entry's data inside the table, or not aligned
    SL_SKIN_ERR_DATA,       // an entry's data past the end of the file
    SL_SKIN_ERR_PIXELS,     // a picture's size is not its pixels'
    SL_SKIN_ERR_SLICES,     // nine-slice insets leave nothing to stretch
    SL_SKIN_ERR_PADS,       // shadow margins leave no shape
    SL_SKIN_ERR_FONT,       // a font's tables
    SL_SKIN_ERR_KIND,       // an entry of an unknown kind
    SL_SKIN_ERR_METRICS,    // a metrics entry's records (version 2)
    SL_SKIN_ERR_CONTROL,    // a control entry (version 3): size, colours, shadows
};
// The checks of sl_skin_parse, saying which failed; *bad_entry the entry's
// index for the entries' faults.
int sl_skin_check(const uint8_t *buf, size_t len, uint32_t *bad_entry);

// Check every offset, size and table in buf[0..len) and point skin at it.
// Returns 1 if the file is sound, 0 otherwise (skin is then left empty).
// buf must be 16-byte aligned; skin does not take ownership.
int sl_skin_parse(sl_skin_t *skin, uint8_t *buf, size_t len);

// Read and parse a skin file with one read. Returns 1 on success.
int sl_skin_load(sl_skin_t *skin, const char *path);
void sl_skin_free(sl_skin_t *skin);

// A second skin over the main one (docs/skin-colors-plan.md): the surfaces
// baked again with the theme's colours. sl_skin_find looks there first; an
// entry found there reads its pixels from there. NULL: none. Callers keep
// pointers until the theme's version changes, then look them up again, so
// the old overlay may only be freed after that (skin_colors.c does).
extern const sl_skin_t *g_sl_skin_overlay;
extern const sl_skin_t *g_sl_skin_retired;   // the one before, alive until the next change
void sl_skin_set_overlay(const sl_skin_t *overlay, const sl_skin_t *retired);

// The day name of a night one: "window-n-a" -> "window-a", "fin-n" ->
// "fin"; 0 if the name has no "-n" piece.
int sl_skin_day_name(const char *name, char out[SLSK_NAME_MAX]);

// Entry by name, or NULL. Meant for start-up: callers keep the pointer.
const slsk_entry_t *sl_skin_find(const sl_skin_t *skin, const char *name);
static inline const uint8_t *sl_skin_data(const sl_skin_t *skin, const slsk_entry_t *e) {
    const sl_skin_t *o = g_sl_skin_overlay;
    if (o && e >= o->entries && e < o->entries + o->count) return o->buf + e->offset;
    o = g_sl_skin_retired;   // a pointer kept since the last change, for one more frame
    if (o && e >= o->entries && e < o->entries + o->count) return o->buf + e->offset;
    return skin->buf + e->offset;
}

// The skin's metrics (docs/skin-colors-plan.md, phase 7): "metrics GROUP
// key=value" in skin.cfg. The overlay's key first, then the main skin's, so
// a theme's skin changes only the keys it has. Meant for when the skin
// changes: callers keep the values (never per frame).
const slsk_metric_t *sl_skin_metric(const sl_skin_t *skin, const char *group, const char *key);
// A number, or def when the key is missing or is a word.
int32_t sl_skin_metric_int(const sl_skin_t *skin, const char *group, const char *key, int32_t def);
// A word (left, right, close,min,max...), or def when missing or a number.
const char *sl_skin_metric_word(const sl_skin_t *skin, const char *group, const char *key, const char *def);

// Font tables of a SLSK_KIND_FONT entry.
static inline const slsk_font_t *sl_skin_font(const sl_skin_t *skin, const slsk_entry_t *e) {
    return (const slsk_font_t *)(const void *)sl_skin_data(skin, e);
}
// Glyph index for a codepoint, or -1 (binary search: glyphs are sorted).
int sl_skin_glyph_index(const slsk_font_t *font, uint32_t codepoint);
// Kerning between two glyph indexes, 26.6 fixed point (0 if none).
int sl_skin_kern(const slsk_font_t *font, int left, int right);

static inline const slsk_glyph_t *sl_skin_glyphs(const slsk_font_t *font) {
    return (const slsk_glyph_t *)(const void *)((const uint8_t *)font + font->glyphs_off);
}
static inline const uint8_t *sl_skin_atlas(const slsk_font_t *font) {
    return (const uint8_t *)font + font->atlas_off;
}
