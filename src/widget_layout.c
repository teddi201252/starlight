#include "widget_layout.h"

#include <stdio.h>
#include <string.h>

static const char *const k_sizes[SL_WG_SIZES] = { "small", "medium", "large" };
// What a size is when the app does not say (app.ini "sizes=small, medium").
static const uint16_t k_def_w[SL_WG_SIZES] = { 112u, 340u, 340u }, k_def_h[SL_WG_SIZES] = { 112u, 112u, 224u };
#define WG_MIN 80u
#define WG_MAX_SIDE 480u

const char *sl_wg_size_name(uint32_t size) { return k_sizes[size < SL_WG_SIZES ? size : 1u]; }

static int is_sp(char c) { return c == ' ' || c == '\t' || c == '\r'; }

static const char *skip_sp(const char *p) {
    while (is_sp(*p)) p++;
    return p;
}

static int read_int(const char **pp, int32_t *out) {
    const char *p = skip_sp(*pp);
    int neg = *p == '-';
    if (neg) p++;
    if (*p < '0' || *p > '9') return 0;
    int32_t v = 0;
    while (*p >= '0' && *p <= '9') {
        if (v > 99999999) return 0;
        v = v * 10 + (*p++ - '0');
    }
    *out = neg ? -v : v;
    *pp = p;
    return 1;
}

static int size_of(const char *s, size_t n) {
    for (int i = 0; i < (int)SL_WG_SIZES; i++)
        if (strlen(k_sizes[i]) == n && strncmp(k_sizes[i], s, n) == 0) return i;
    return -1;
}

uint32_t sl_wg_parse(const char *text, sl_wg_item_t *items, uint32_t max) {
    uint32_t n = 0u;
    for (const char *p = text; p && *p && n < max;) {
        const char *end = strchr(p, '\n');
        const char *next = end ? end + 1 : p + strlen(p);
        if (!end) end = next;
        const char *q = skip_sp(p);
        int32_t x, y, inst;
        if (*q != '#' && read_int(&q, &x) && read_int(&q, &y)) {
            q = skip_sp(q);
            const char *s = q;
            while (q < end && !is_sp(*q)) q++;
            int size = size_of(s, (size_t)(q - s));
            if (size >= 0 && read_int(&q, &inst) && inst > 0) {
                q = skip_sp(q);
                const char *e = end;
                while (e > q && is_sp(e[-1])) e--;
                size_t len = e > q ? (size_t)(e - q) : 0u;
                const char *colon = len ? memchr(q, ':', len) : NULL;
                if (colon && colon > q && colon + 1 < e && len < SL_WG_ID) {
                    sl_wg_item_t *it = &items[n++];
                    memset(it, 0, sizeof(*it));
                    memcpy(it->id, q, len);
                    it->inst = (uint32_t)inst;
                    it->size = (uint8_t)size;
                    it->x = x;
                    it->y = y;
                }
            }
        }
        p = next;
    }
    return n;
}

size_t sl_wg_format(const sl_wg_item_t *items, uint32_t n, char *out, size_t cap) {
    int k = snprintf(out, cap, "# Starlight's desktop: its widgets, one a line: x y size number id\n");
    if (k <= 0 || (size_t)k >= cap) return 0u;
    size_t at = (size_t)k;
    for (uint32_t i = 0u; i < n; i++) {
        k = snprintf(out + at, cap - at, "%d %d %s %u %s\n", (int)items[i].x, (int)items[i].y,
                     sl_wg_size_name(items[i].size), (unsigned)items[i].inst, items[i].id);
        if (k <= 0 || (size_t)k >= cap - at) return 0u;
        at += (size_t)k;
    }
    return at;
}

// --------------------------------------------------------------- app.ini

static void copy_n(char *out, size_t cap, const char *s, size_t n) {
    if (n >= cap) n = cap - 1u;
    memcpy(out, s, n);
    out[n] = '\0';
}

// "small, medium:224x224": the sizes, the first one said first.
static void read_sizes(sl_wg_decl_t *d, const char *p, const char *e) {
    d->sizes = 0u;
    while (p < e) {
        while (p < e && (is_sp(*p) || *p == ',')) p++;
        const char *s = p;
        while (p < e && *p != ',' && *p != ':' && !is_sp(*p)) p++;
        int k = size_of(s, (size_t)(p - s));
        uint32_t w = 0u, h = 0u;
        p = p < e ? skip_sp(p) : p;
        if (p < e && *p == ':') {
            int32_t a = 0, b = 0;
            p++;
            if (read_int(&p, &a) && *p == 'x') {
                p++;
                if (read_int(&p, &b) && a > 0 && b > 0) w = (uint32_t)a, h = (uint32_t)b;
            }
        }
        while (p < e && *p != ',') p++;
        if (k < 0) continue;
        if (!w) w = k_def_w[k], h = k_def_h[k];
        if (w < WG_MIN) w = WG_MIN;
        if (h < WG_MIN) h = WG_MIN;
        if (w > WG_MAX_SIDE) w = WG_MAX_SIDE;
        if (h > WG_MAX_SIDE) h = WG_MAX_SIDE;
        if (!d->sizes) d->first = (uint8_t)k;
        d->sizes |= (uint8_t)(1u << k);
        d->w[k] = (uint16_t)w;
        d->h[k] = (uint16_t)h;
    }
}

static int name_ok(const char *s, size_t n) {
    if (n == 0u || n >= sizeof(((sl_wg_decl_t *)0)->name)) return 0;
    for (size_t i = 0u; i < n; i++)
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_' || s[i] == '-')) return 0;
    return 1;
}

uint32_t sl_wg_manifest(const char *ini, sl_wg_decl_t *out, uint32_t max) {
    uint32_t n = 0u;
    sl_wg_decl_t *d = NULL;
    for (const char *p = ini; p && *p;) {
        const char *end = strchr(p, '\n');
        const char *next = end ? end + 1 : p + strlen(p);
        if (!end) end = next;
        const char *q = skip_sp(p), *e = end;
        while (e > q && is_sp(e[-1])) e--;
        if (q < e && *q == '[') {
            d = NULL;
            if (e[-1] == ']' && e - q > 9 && strncmp(q + 1, "widget", 6) == 0 && is_sp(q[7]) && n < max) {
                const char *s = skip_sp(q + 7), *se = e - 1;
                while (se > s && is_sp(se[-1])) se--;
                uint8_t twice = 0u;
                for (uint32_t i = 0u; i < n; i++)
                    twice |= strlen(out[i].name) == (size_t)(se - s) && strncmp(out[i].name, s, (size_t)(se - s)) == 0;
                if (!twice && name_ok(s, (size_t)(se - s))) {
                    d = &out[n++];
                    memset(d, 0, sizeof(*d));
                    copy_n(d->name, sizeof(d->name), s, (size_t)(se - s));
                    read_sizes(d, "medium", "medium" + 6);   // without sizes=
                }
            }
        } else if (d && q < e && *q != '#' && *q != ';') {
            const char *eq = memchr(q, '=', (size_t)(e - q));
            if (eq) {
                const char *ke = eq, *v = skip_sp(eq + 1);
                while (ke > q && is_sp(ke[-1])) ke--;
                size_t kn = (size_t)(ke - q), vn = v < e ? (size_t)(e - v) : 0u;
                if (kn == 5u && !strncmp(q, "title", 5)) copy_n(d->title, sizeof(d->title), v, vn);
                else if (kn == 5u && !strncmp(q, "sizes", 5)) {
                    sl_wg_decl_t was = *d;
                    read_sizes(d, v, v + vn);
                    if (!d->sizes) *d = was;   // none it knows: as without the line
                } else if (kn == 7u && !strncmp(q, "surface", 7)) d->night = vn == 5u && !strncmp(v, "night", 5);
                else if (kn == 12u && !strncmp(q, "capabilities", 12)) copy_n(d->caps, sizeof(d->caps), v, vn);
            }
        }
        p = next;
    }
    return n;
}

// ---------------------------------------------------------------- places

int sl_wg_overlap(const sl_wg_rect_t *a, const sl_wg_rect_t *b, uint32_t gap) {
    int32_t g = (int32_t)gap;
    return a->w && b->w && a->x < b->x + (int32_t)b->w + g && b->x < a->x + (int32_t)a->w + g &&
           a->y < b->y + (int32_t)b->h + g && b->y < a->y + (int32_t)a->h + g;
}

static int inside(const sl_wg_rect_t *r, const sl_wg_rect_t *area) {
    return r->x >= area->x && r->y >= area->y && r->x + (int32_t)r->w <= area->x + (int32_t)area->w &&
           r->y + (int32_t)r->h <= area->y + (int32_t)area->h;
}

int sl_wg_is_free(const sl_wg_rect_t *r, const sl_wg_item_t *items, uint32_t n, uint32_t skip, const sl_wg_rect_t *area) {
    if (r->w == 0u || r->h == 0u || !inside(r, area)) return 0;
    for (uint32_t i = 0u; i < n; i++)
        if (i != skip && sl_wg_overlap(r, &items[i].at, SL_WG_GAP)) return 0;
    return 1;
}

int sl_wg_first_free(const sl_wg_item_t *items, uint32_t n, uint32_t skip, uint32_t w, uint32_t h,
                     const sl_wg_rect_t *area, int32_t *x, int32_t *y) {
    if (w == 0u || h == 0u || w > area->w || h > area->h) return 0;
    // The corner of the area, and the places beside and under each widget:
    // the free place most to the left, then to the top, is one of these. At
    // the design's distance first, then as near as they may be.
    static const int32_t k_gap[2] = { SL_WG_SNAP_GAP, (int32_t)SL_WG_GAP };
    int found = 0;
    for (int pass = 0; pass < 2 && !found; pass++) {
        int32_t xs[SL_WG_MAX + 1u], ys[SL_WG_MAX + 1u];
        uint32_t nx = 0u, ny = 0u;
        xs[nx++] = area->x;
        ys[ny++] = area->y;
        for (uint32_t i = 0u; i < n && i < SL_WG_MAX; i++) {
            if (i == skip || !items[i].at.w) continue;
            xs[nx++] = items[i].at.x + (int32_t)items[i].at.w + k_gap[pass];
            ys[ny++] = items[i].at.y + (int32_t)items[i].at.h + k_gap[pass];
        }
        for (uint32_t a = 0u; a < nx; a++) {
            for (uint32_t b = 0u; b < ny; b++) {
                sl_wg_rect_t r = { xs[a], ys[b], w, h };
                if (found && (r.x > *x || (r.x == *x && r.y >= *y))) continue;
                if (!sl_wg_is_free(&r, items, n, skip, area)) continue;
                *x = r.x;
                *y = r.y;
                found = 1;
            }
        }
    }
    return found;
}

void sl_wg_place(sl_wg_item_t *items, uint32_t n, const sl_wg_rect_t *area) {
    uint8_t done[SL_WG_MAX] = { 0 };
    if (n > SL_WG_MAX) n = SL_WG_MAX;
    for (uint32_t i = 0u; i < n; i++) items[i].at = (sl_wg_rect_t){ 0, 0, 0u, 0u };
    for (uint32_t i = 0u; i < n; i++) {
        sl_wg_rect_t r = { items[i].x, items[i].y, items[i].w, items[i].h };
        if (!r.w || !sl_wg_is_free(&r, items, n, i, area)) continue;
        items[i].at = r;
        done[i] = 1u;
    }
    for (uint32_t i = 0u; i < n; i++) {
        int32_t x, y;
        if (done[i] || !items[i].w || !sl_wg_first_free(items, n, i, items[i].w, items[i].h, area, &x, &y)) continue;
        items[i].at = (sl_wg_rect_t){ x, y, items[i].w, items[i].h };
    }
}

// The nearest shift that takes one of the edges a0 (near) or a1 (far) of the
// dragged one onto one of another's lines b0, b1, or SL_WG_SNAP_GAP past them.
static void snap_axis(int32_t a0, int32_t a1, int32_t b0, int32_t b1, int32_t *best, int32_t *line, uint8_t *has) {
    const int32_t from[4] = { a0, a1, a0, a1 };
    const int32_t to[4] = { b0, b1, b1 + SL_WG_SNAP_GAP, b0 - SL_WG_SNAP_GAP };
    for (int k = 0; k < 4; k++) {
        int32_t d = to[k] - from[k], ad = d < 0 ? -d : d, bd = *best < 0 ? -*best : *best;
        if (ad > SL_WG_SNAP || (*has && ad >= bd)) continue;
        *best = d;
        *line = to[k];
        *has = 1u;
    }
}

void sl_wg_snap(sl_wg_rect_t *r, const sl_wg_item_t *items, uint32_t n, uint32_t skip, const sl_wg_rect_t *area,
                sl_wg_guides_t *g) {
    int32_t dx = 0, dy = 0, lx = 0, ly = 0;
    uint8_t hx = 0u, hy = 0u;
    uint32_t ix = 0u, iy = 0u;
    memset(g, 0, sizeof(*g));
    for (uint32_t i = 0u; i < n; i++) {
        const sl_wg_rect_t *o = &items[i].at;
        if (i == skip || !o->w) continue;
        int32_t was = dx;
        uint8_t had = hx;
        snap_axis(r->x, r->x + (int32_t)r->w, o->x, o->x + (int32_t)o->w, &dx, &lx, &hx);
        if (hx && (!had || dx != was)) ix = i;
        was = dy;
        had = hy;
        snap_axis(r->y, r->y + (int32_t)r->h, o->y, o->y + (int32_t)o->h, &dy, &ly, &hy);
        if (hy && (!had || dy != was)) iy = i;
    }
    r->x += dx;
    r->y += dy;
    // Never out of the area; a line it no longer stands on is not shown.
    int32_t x = r->x, y = r->y, mx = area->x + (int32_t)area->w - (int32_t)r->w, my = area->y + (int32_t)area->h - (int32_t)r->h;
    if (r->x > mx) r->x = mx;
    if (r->x < area->x) r->x = area->x;
    if (r->y > my) r->y = my;
    if (r->y < area->y) r->y = area->y;
    if (hx && r->x == x) {
        const sl_wg_rect_t *o = &items[ix].at;
        g->has |= 1u;
        g->vx = lx;
        g->vy0 = o->y < r->y ? o->y : r->y;
        g->vy1 = o->y + (int32_t)o->h > r->y + (int32_t)r->h ? o->y + (int32_t)o->h : r->y + (int32_t)r->h;
    }
    if (hy && r->y == y) {
        const sl_wg_rect_t *o = &items[iy].at;
        g->has |= 2u;
        g->hy = ly;
        g->hx0 = o->x < r->x ? o->x : r->x;
        g->hx1 = o->x + (int32_t)o->w > r->x + (int32_t)r->w ? o->x + (int32_t)o->w : r->x + (int32_t)r->w;
    }
}

uint32_t sl_wg_next_inst(const sl_wg_item_t *items, uint32_t n) {
    uint32_t m = 0u;
    for (uint32_t i = 0u; i < n; i++)
        if (items[i].inst > m) m = items[i].inst;
    return m + 1u;
}
