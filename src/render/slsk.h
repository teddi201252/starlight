#pragma once

// The .slsk skin file: sprites, masks and font atlases baked at build time by
// tools/slskin from starlight/skin/skin.cfg, loaded by Starlight with a single
// read. Shared by the tool (host) and Starlight: plain C, little endian.
//
// Layout: header, entry table, then each entry's data at its offset.

#include <stdint.h>

#define SLSK_MAGIC   0x4B534C53u   // "SLSK"
// Version 2 adds SLSK_KIND_METRICS (docs/skin-colors-plan.md, phase 7),
// version 3 SLSK_KIND_CONTROL (phase 10). A skin is written with the lowest
// version that has its kinds: one without metrics and controls is still
// version 1, byte for byte as before; readers take all three.
#define SLSK_VERSION 3u
#define SLSK_VERSION_MIN 1u
#define SLSK_NAME_MAX 32u

enum {
    SLSK_KIND_OPAQUE = 1,   // BGRA32, every alpha 255: copy rows
    SLSK_KIND_PREMUL = 2,   // BGRA32, premultiplied alpha: blend
    SLSK_KIND_MASK   = 3,   // 8-bit coverage, tinted when drawn
    SLSK_KIND_FONT   = 4,   // slsk_font_t, glyph table, 8-bit atlas
    SLSK_KIND_METRICS = 5,  // slsk_metric_t[size / 64]: a group of numbers (version 2)
    SLSK_KIND_CONTROL = 6,  // slsk_control_t: a surface of the apps' controls (version 3)
};

// slsk_entry_t.flags. THEME: baked from a theme's own skin
// (docs/skin-colors-plan.md, phase 8). A piece a theme gives in one version
// only serves both modes: asked for its night version ("window-n-a") and
// not finding it, Starlight takes this one ("window-a").
#define SLSK_FLAG_THEME 1u
// STRETCH (phase 11, a surface made from a PNG with edges=stretch): a
// middle wider than a pixel is scaled to the size drawn; without it, it
// repeats (a texture keeps its grain: edges=tile).
#define SLSK_FLAG_STRETCH 2u

// The metrics of a group ("metrics GROUP key=value ..." in skin.cfg): the
// entry is named SLSK_METRICS_PREFIX GROUP, width and height 0. A value is a
// number (word empty) or a word (value 0): left, right, close,min,max...
#define SLSK_METRICS_PREFIX "metrics-"
#define SLSK_METRIC_KEY_MAX 24u
#define SLSK_METRIC_WORD_MAX 36u

typedef struct {
    char key[SLSK_METRIC_KEY_MAX];     // [a-z0-9_], NUL-terminated
    int32_t value;
    char word[SLSK_METRIC_WORD_MAX];   // [a-z0-9_,.:-], NUL-terminated; "" for a number
} slsk_metric_t;

// A surface of the apps' controls ("control KIND ..." in skin.cfg,
// docs/skin-colors-plan.md, phase 10): the entry is named
// SLSK_CONTROL_PREFIX KIND (raised, raised-hi, inset... and their -n night
// versions), width and height 0. Its colours are the theme's, by name:
// Starlight renders the surface at each size it is asked for
// (render/surface.c) with the theme of the moment.
#define SLSK_CONTROL_PREFIX "control-"
#define SLSK_CONTROL_SHADOWS 4u

// The theme's colours a control names, in the order of Starlight's
// sl_ui_color_token_t (theme.cfg's keys).
enum {
    SLSK_TOK_BG_CANVAS = 0, SLSK_TOK_BG_PANEL, SLSK_TOK_BG_CONTROL, SLSK_TOK_BG_CONTROL_HOVER,
    SLSK_TOK_BG_CONTROL_ACTIVE, SLSK_TOK_BORDER, SLSK_TOK_BORDER_FOCUS, SLSK_TOK_TEXT_PRIMARY,
    SLSK_TOK_TEXT_SECONDARY, SLSK_TOK_TEXT_DISABLED, SLSK_TOK_ACCENT, SLSK_TOK_ACCENT_HOVER,
    SLSK_TOK_ACCENT_ACTIVE, SLSK_TOK_DANGER, SLSK_TOK_SUCCESS, SLSK_TOK_WARNING, SLSK_TOK_SHADOW_DARK,
    SLSK_TOK_SHADOW_LIGHT, SLSK_TOK_NEON, SLSK_TOK_OUTLINE,
    SLSK_TOK_COUNT
};

#define SLSK_CC_RGB 1u     // slsk_ccolor_t.kind: r, g, b
#define SLSK_CC_TOKEN 2u   // the theme's colour "token"

// A colour: fixed or the theme's, maybe moved pct% toward another one.
typedef struct {
    uint8_t kind;              // SLSK_CC_RGB, SLSK_CC_TOKEN
    uint8_t token;
    uint8_t r, g, b;
    uint8_t to_kind;           // 0: not moved
    uint8_t to_token;
    uint8_t pct;               // 0..100
    uint8_t to_r, to_g, to_b;
    uint8_t reserved;
} slsk_ccolor_t;

// slsk_cshadow_t.type: the values of render/surface.h (sl_surf_shadow_t.inset)
// and one more.
#define SLSK_CS_SHADOW 0u
#define SLSK_CS_INSET 1u
#define SLSK_CS_OUTLINE 2u        // a line, not a shadow
#define SLSK_CS_OUTLINE_IN 3u     // the same one pixel further in
#define SLSK_CS_CLEAR 4u          // the fill see-through: alpha left of it
#define SLSK_CS_OUTLINE_AUTO 5u   // the theme's outline, as strong as its shadows are faint

typedef struct {
    int8_t dx, dy;
    uint8_t blur;
    uint8_t type;              // SLSK_CS_*
    uint8_t alpha;             // 0..255, times the colour's own
    uint8_t reserved[3];
    slsk_ccolor_t color;
} slsk_cshadow_t;

typedef struct {
    slsk_ccolor_t fill;
    uint8_t count;             // shadows, the first on top
    uint8_t reserved[3];
    slsk_cshadow_t shadows[SLSK_CONTROL_SHADOWS];
} slsk_control_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t entry_count;
    uint32_t file_size;
} slsk_header_t;

typedef struct {
    char name[SLSK_NAME_MAX];   // NUL-terminated
    uint16_t kind;
    uint16_t flags;
    uint16_t width;             // sprite size (for fonts: 0)
    uint16_t height;
    // Nine-slice insets: the corners are fixed, the edges between them and
    // the centre stretch. 0 on both sides of an axis = that axis never
    // stretches.
    uint16_t slice_l, slice_t, slice_r, slice_b;
    // Shadow margin: the shape starts pad_l/pad_t pixels inside the sprite.
    // Draw the sprite at (x - pad_l, y - pad_t) for a shape at (x, y).
    uint16_t pad_l, pad_t, pad_r, pad_b;
    uint32_t offset;            // from the start of the file
    uint32_t size;
} slsk_entry_t;

// SLSK_KIND_FONT data: this header, glyph_count glyphs sorted by codepoint,
// kern_count kerning pairs sorted by (left, right), then the atlas.
typedef struct {
    int16_t ascent;             // pixels above the baseline
    int16_t descent;            // pixels below it (positive)
    int16_t line_height;        // baseline to baseline
    uint16_t glyph_count;
    uint16_t kern_count;
    uint16_t atlas_w;
    uint16_t atlas_h;
    uint16_t px;                // the size it was baked at
    uint32_t glyphs_off;        // from the start of this header
    uint32_t kerns_off;
    uint32_t atlas_off;
} slsk_font_t;

typedef struct {
    uint32_t codepoint;
    uint16_t x, y, w, h;        // in the atlas
    int16_t xoff, yoff;         // from the pen position on the baseline
    uint16_t advance;           // 26.6 fixed point pixels
    uint16_t reserved;
} slsk_glyph_t;

typedef struct {
    uint16_t left, right;       // glyph indexes
    int16_t adjust;             // 26.6 fixed point pixels
    uint16_t reserved;
} slsk_kern_t;

_Static_assert(sizeof(slsk_header_t) == 16, "slsk header");
_Static_assert(sizeof(slsk_entry_t) == 64, "slsk entry");
_Static_assert(sizeof(slsk_font_t) == 28, "slsk font");
_Static_assert(sizeof(slsk_glyph_t) == 20, "slsk glyph");
_Static_assert(sizeof(slsk_kern_t) == 8, "slsk kern");
_Static_assert(sizeof(slsk_metric_t) == 64, "slsk metric");
_Static_assert(sizeof(slsk_ccolor_t) == 12, "slsk control colour");
_Static_assert(sizeof(slsk_cshadow_t) == 20, "slsk control shadow");
_Static_assert(sizeof(slsk_control_t) == 96, "slsk control");
