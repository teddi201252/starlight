#pragma once

// Baking the skin's surfaces (docs/skin-colors-plan.md): the part of
// tools/slskin that draws soft surfaces with their shadows, shared by the
// tool (on the host, the whole skin at build time) and by Starlight (only
// the surfaces whose colours come from the theme, when the theme changes).
//
// The recipe's colours may be variables: "color NAME RRGGBB [AA]" defines one,
// and a style writes "$NAME" or "$NAME~K", the variable moved K of the way
// from the ground (K 0 is the ground, 1 the variable, more goes past it).
// The ground is $ground, or $ground-n for a variable whose name ends in -n
// (the night ones). A variable may carry an alpha (the theme's, 0..1): a
// shadow drawn with it is that much fainter, 0 none at all.
//
// Plain C with malloc and <math.h>; the shapes need nanosvg.

#include <stddef.h>
#include <stdint.h>

#include "render/slsk.h"

#define SKB_MAX_SHADOWS 4
#define SKB_MAX_STYLES 48
#define SKB_MAX_VARS 32
#define SKB_NAME 32

typedef struct { float r, g, b; } skb_rgb_t;

typedef struct {
    float dx, dy, blur, spread;
    skb_rgb_t color;
    float alpha;
} skb_shadow_t;

typedef struct {
    char name[SKB_NAME];
    int gradient;
    skb_rgb_t fill, grad_to;
    float fill_alpha;           // fill=$NAME of a colour with alpha (a see-through body, phase 9); else 1
    float grad_deg, grad_stop;
    skb_shadow_t outer[SKB_MAX_SHADOWS];
    int outer_count;
    skb_shadow_t inner[SKB_MAX_SHADOWS];
    int inner_count;
    skb_rgb_t stroke;           // stroke=COLOR: a line one pixel wide inside the edge,
    float stroke_alpha;         // as strong as the colour's alpha (0: none)
} skb_style_t;

typedef struct {
    char name[SKB_NAME];
    skb_rgb_t rgb;
    float alpha;
    int overridden;             // set over the recipe (the theme's): the recipe's "color" keeps it
} skb_var_t;

typedef struct {
    slsk_entry_t e;
    uint8_t *data;              // BGRA (or the mask's coverage), malloc'd
    const skb_style_t *style;   // surfaces only: for the nine-slice check
    int radius, height;
} skb_entry_t;

// A coverage mask by name (for "shape"): the tool's own entries, or the
// main skin's in Starlight. NULL if there is none.
typedef const uint8_t *(*skb_mask_fn)(void *user, const char *name, int *w, int *h);

// A file the recipe names (an SVG, a TTF), relative to the recipe: malloc'd,
// one NUL past its *len bytes; NULL if it cannot be read. The caller frees
// it with free().
typedef uint8_t *(*skb_read_fn)(void *user, const char *rel, size_t *len);

#define SKB_MAX_ICONS 32
#define SKB_MAX_IMAGES 32
#define SKB_MAX_FACES 16
#define SKB_FACE_FILES 4
#define SKB_PATH 96

// "face ROLE FILE": the file a role's fonts are baked from (phase 12): ui,
// ui-medium, ui-light, mono... "font NAME ROLE PX" uses it.
typedef struct {
    char role[SKB_NAME];
    char file[SKB_PATH];        // relative to the recipe, or "system:NAME"
} skb_face_t;

// The font files read during a bake, kept: twenty sizes of one face read it once.
typedef struct {
    char file[SKB_PATH];
    uint8_t *data;
    size_t len;
} skb_face_file_t;
#define SKB_IMAGE_MAX_PIXELS (2048u * 2048u)

// "image NAME FILE.png ...": a picture for the surfaces made from it (phase 11).
typedef struct {
    char name[SKB_NAME];
    int w, h;
    uint8_t *rgba;              // straight alpha, the tint applied; malloc'd
    int slice[4], pad[4];       // left, top, right, bottom
    int tile;                   // edges=tile: the middle repeats
} skb_image_t;
struct NSVGimage;
struct NSVGrasterizer;
typedef struct {
    char name[SKB_NAME];
    struct NSVGimage *svg;
} skb_icon_t;

typedef struct {
    skb_mask_fn mask;           // how "shape" finds its mask
    void *mask_user;
    // How icon, fileicon, shapemask, cursor, mask and font read their files
    // (phase 8): with none, those lines are not this code's (0).
    skb_read_fn read;
    void *read_user;
    // 1: an entry baked again under a name it has replaces the earlier one
    // (a theme's skin over the system's); 0: a second one is an error.
    int replace;
    uint16_t entry_flags;       // given to every entry made from now on (SLSK_FLAG_*)
    skb_icon_t icons[SKB_MAX_ICONS];          // "icon": the apps'
    int icon_count;
    skb_icon_t file_icons[SKB_MAX_ICONS];     // "fileicon"
    int file_icon_count;
    skb_face_t faces[SKB_MAX_FACES];          // "face"
    int face_count;
    skb_face_file_t face_files[SKB_FACE_FILES];
    int face_file_next;
    skb_image_t images[SKB_MAX_IMAGES];       // "image"
    int image_count;
    struct NSVGrasterizer *rast;              // made at the first SVG
    skb_rgb_t ground;           // what opaque sprites are composed on
    skb_var_t vars[SKB_MAX_VARS];
    int var_count;
    skb_style_t styles[SKB_MAX_STYLES];
    int style_count;
    skb_entry_t *entries;       // malloc'd, grows
    int entry_count, entry_cap;
    char error[160];            // the first thing that went wrong (English)
} skb_t;

// Premultiplied RGBA floats.
typedef struct {
    int w, h;
    float *px;
} skb_canvas_t;

void skb_init(skb_t *s);
void skb_free(skb_t *s);

// A variable: defined by the recipe ("color"), or set over it (the theme's).
// An override keeps its value when the recipe defines the variable later.
int skb_var_set(skb_t *s, const char *name, skb_rgb_t rgb, float alpha, int override);
// "RRGGBB", "$name" or "$name~K": 0, or -1 with s->error.
int skb_color(skb_t *s, const char *text, skb_rgb_t *out, float *alpha);

// One recipe line already split in tokens, if it is one of the shared
// lines: color, ground, style, surface, tilebase, shape (with s->mask),
// metrics; with s->read also icon, fileicon, tile, filetile, appicon,
// shapemask, cursor, mask, font. 1 done, 0 not
// one of these (the caller's), -1 wrong (s->error).
int skb_recipe_line(skb_t *s, char **tok, int n);
const skb_style_t *skb_find_style(const skb_t *s, const char *name);

// The drawing, for the tool's own sprites (tiles with an icon, shapes).
skb_canvas_t skb_canvas_new(int w, int h);
void skb_canvas_fill(skb_canvas_t *c, skb_rgb_t col);
void skb_canvas_paint(skb_canvas_t *c, const float *cov, skb_rgb_t col, float alpha);
void skb_draw_surface(skb_canvas_t *c, const skb_style_t *st, float x, float y, float w, float h, float r);
void skb_blur(float *m, int w, int h, float sigma);
void skb_style_pads(const skb_style_t *st, int pad[4]);
uint8_t *skb_canvas_bgra(const skb_canvas_t *c);
void skb_clear_faint(uint8_t *bgra, size_t pixels);
void skb_trim_faint(skb_entry_t *en);
skb_entry_t *skb_add_entry(skb_t *s, const char *name, uint16_t kind);

// The sprites. 0, or -1 with s->error.
int skb_surface(skb_t *s, const char *name, const skb_style_t *st, int radius, int height, int alpha);
// An empty tile ("SET-blank"); the tool's tiles with an icon draw it over.
int skb_tile(skb_t *s, const char *name, const skb_style_t *st, int size, int radius, int alpha,
             void (*icon)(skb_canvas_t *c, float x, float y, void *user), void *user);

// A shape from a coverage mask (sw x sh) with STYLE: its outer shadows cast
// by the mask, filled with the style's fill, its outline (none along the
// open sides, where the shape goes on in what it is drawn against);
// premultiplied.
enum { SKB_OPEN_LEFT = 1, SKB_OPEN_RIGHT = 2, SKB_OPEN_TOP = 4, SKB_OPEN_BOTTOM = 8 };
int skb_shape(skb_t *s, const char *name, const skb_style_t *st, const uint8_t *cov, int sw, int sh, int open);

// The first thing that went wrong, in s->error (later ones are dropped).
void skb_fail(skb_t *s, const char *what, const char *detail);

// A font from TTF bytes (render/skin_bake_font.c): the atlas at px pixels;
// digits_only 1 the clock's digits, 2 numbers. 0, or -1 with s->error.
int skb_font(skb_t *s, const char *name, const uint8_t *ttf, size_t ttf_len, int px, int digits_only);
// One glyph drawn from a font file when it is needed (phase 12, the letters
// the atlases lack): the same stb_truetype and the same sizes as skb_font.
typedef struct skb_ttf skb_ttf_t;
skb_ttf_t *skb_ttf_open(const uint8_t *data, size_t len);   // data kept, not copied; NULL if not a font
void skb_ttf_close(skb_ttf_t *f);
int skb_ttf_has(const skb_ttf_t *f, uint32_t codepoint);
// The glyph at px: its metrics as an atlas's (x, y 0) and *bmp, w * h bytes
// of coverage malloc'd (NULL for an empty one, a space). 0, or -1.
int skb_ttf_glyph(const skb_ttf_t *f, int px, uint32_t codepoint, slsk_glyph_t *out, uint8_t **bmp);
// The file of a face role ("ui"), or NULL.
const char *skb_face_file(const skb_t *s, const char *role);

// A metric of GROUP (the recipe's "metrics GROUP key=value ..."): a number
// or a word ([a-z0-9_,.-]), in the entry SLSK_METRICS_PREFIX GROUP; a key
// given again takes the later value. 0, or -1 with s->error.
#define SKB_MAX_METRICS 128
int skb_metric(skb_t *s, const char *group, const char *key, const char *value);
// "control KIND ITEM...": the entry SLSK_CONTROL_PREFIX KIND (phase 10).
int skb_control(skb_t *s, const char *kind, char **items, int n);
// The version the file is written as: 2 with metrics, else 1 (the same
// bytes as before them).
uint32_t skb_version(const skb_t *s);

// The whole file (header, table, data) in one malloc'd buffer: its size, 0
// when there is no memory.
size_t skb_write(const skb_t *s, uint8_t **out);
