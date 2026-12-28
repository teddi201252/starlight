#pragma once

// The desktop's widgets as a list (docs/release-1.0.0-plan.md, phase 18):
// which ones, where, how big. Pure C, no drawing: the list to and from
// widgets.cfg, the place of each one on this screen, the first free place,
// the edges a dragged one lines up with, and what an app's app.ini says of
// its widgets. The host tests check it (tests/host/test_widget_layout.c).

#include <stddef.h>
#include <stdint.h>

#define SL_WG_MAX 24u         // widgets on the desktop
#define SL_WG_ID 96u          // "peos:clock", "<bundle folder without .app>:<widget>"
#define SL_WG_GAP 16u         // at least this between two widgets
#define SL_WG_SNAP 10         // an edge this near to another lines up with it
#define SL_WG_SNAP_GAP 30     // the design's distance between two widgets, lined up with too

enum { SL_WG_SMALL = 0, SL_WG_MEDIUM = 1, SL_WG_LARGE = 2, SL_WG_SIZES = 3 };

typedef struct {
    int32_t x, y;
    uint32_t w, h;
} sl_wg_rect_t;

typedef struct {
    char id[SL_WG_ID];
    uint32_t inst;            // its number: two of the same are told apart (an app keeps its settings by it)
    uint8_t size;             // SL_WG_SMALL..
    int32_t x, y;             // where the user put it
    uint32_t w, h;            // how big it is at that size (0: not known, its app is not there)
    sl_wg_rect_t at;          // where it is on this screen (w 0: not shown)
} sl_wg_item_t;

// One widget an app declares: "[widget NAME]" in its app.ini.
typedef struct {
    char name[32];
    char title[64];           // title=, or ""
    uint8_t sizes;            // a bit per size it has
    uint8_t first;            // the size it starts at (the first said)
    uint8_t night;            // surface=night: the dark card
    uint16_t w[SL_WG_SIZES], h[SL_WG_SIZES];
    char caps[160];           // capabilities=, or "" (the app's)
} sl_wg_decl_t;

const char *sl_wg_size_name(uint32_t size);    // "small", "medium", "large"

// widgets.cfg: "x y size number id" a line, # a comment. How many were read;
// a line that is not one is skipped.
uint32_t sl_wg_parse(const char *text, sl_wg_item_t *items, uint32_t max);
// The text of it: its length, 0 if it does not fit.
size_t sl_wg_format(const sl_wg_item_t *items, uint32_t n, char *out, size_t cap);

// The widgets of an app.ini: how many of them went into out.
uint32_t sl_wg_manifest(const char *ini, sl_wg_decl_t *out, uint32_t max);

int sl_wg_overlap(const sl_wg_rect_t *a, const sl_wg_rect_t *b, uint32_t gap);
// r inside area and SL_WG_GAP away from every other widget shown (skip: not
// asked; SL_WG_MAX: none).
int sl_wg_is_free(const sl_wg_rect_t *r, const sl_wg_item_t *items, uint32_t n, uint32_t skip, const sl_wg_rect_t *area);
// The first place free for w x h, from the top left, a column at a time.
int sl_wg_first_free(const sl_wg_item_t *items, uint32_t n, uint32_t skip, uint32_t w, uint32_t h,
                     const sl_wg_rect_t *area, int32_t *x, int32_t *y);
// Each widget's place on this screen: its own when it fits there; the others,
// after them, the first free one (x and y stay what the user chose).
void sl_wg_place(sl_wg_item_t *items, uint32_t n, const sl_wg_rect_t *area);

// r moved so that its edges line up with a near one of another widget (or
// stand SL_WG_SNAP_GAP from it), inside area. The lines it met: vx (x) with
// its span vy0..vy1, hy (y) with hx0..hx1; has bit 0 vx, bit 1 hy.
typedef struct {
    uint8_t has;
    int32_t vx, vy0, vy1;
    int32_t hy, hx0, hx1;
} sl_wg_guides_t;
void sl_wg_snap(sl_wg_rect_t *r, const sl_wg_item_t *items, uint32_t n, uint32_t skip, const sl_wg_rect_t *area,
                sl_wg_guides_t *g);

// The next number for a widget: above all those in the list.
uint32_t sl_wg_next_inst(const sl_wg_item_t *items, uint32_t n);
