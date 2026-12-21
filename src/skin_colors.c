// The skin over the system's: the theme's colours (docs/skin-colors-plan.md,
// phases 3, 4, 6) and the theme's own skin (phase 8).
//
// The theme's bg_canvas, shadow_dark and shadow_light (by day; by night the
// same keys of the night theme) are the skin recipe's $ground, $shadow and
// $light ($ground-n, ...); its outline is $outline, with the alpha
// sl_ui_outline_alpha gives it (none while the shadows are opaque). A theme
// with a skin of its own (skin/ in its .petheme) has it in THEME_DIR:
// Settings puts it there when the theme is chosen, and takes it away for a
// theme without one.
//
// With the recipe's own colours and no theme skin nothing is done: the skin
// baked at build time is the right one. Otherwise render/skin_theme.c bakes
// what comes out other (the system's pieces whose styles change, every line
// of the theme's recipe, only for the mode in use) into a small skin laid
// over the main one (sl_skin_set_overlay).
//
// What is baked is kept in /starlight/cache/skin-<print>.slsk, the print
// made of the mode, the colours, the recipe and the theme's skin (its
// recipe, its files' names, sizes and times): the same theme is never baked
// twice. At most SKINS_MAX files (the user's rule): a list,
// /starlight/cache/skins.cfg, newest first; the oldest goes.
//
// A skin in the cache is put on at once (a few ms). Baking takes a second or
// two, so it runs on a thread of its own (phase 6) while the skin of before
// stays on; sl_skin_colors_tick, every frame, puts the new one on when the
// thread is done. The thread touches nothing of Starlight's: it gets copies
// of the recipes and the colours and gives back a parsed skin.

#include "starlight_internal.h"
#include "ui_sdk.h"
#include "render/skin.h"
#include "render/skin_metrics.h"
#include "render/skin_bake.h"
#include "render/glyphs.h"
#include "render/skin_theme.h"
#include "desktop.h"

#include "peos/peos.h"
#include "peos/thread.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECIPE SL_RESOURCE_ROOT "/skin/skin.cfg"
#define THEME_DIR SL_RESOURCE_ROOT "/config/skin"
#define THEME_RECIPE THEME_DIR "/skin.cfg"
// An installed theme's cursors Settings chose (phase 13): its lines, the
// files as "cursors:NAME", the styles as "cursors-NAME".
#define CURSORS_DIR SL_RESOURCE_ROOT "/config/cursors"
#define CURSORS_RECIPE CURSORS_DIR "/cursors.cfg"
// The pointers of the user's (phase 19, step 7): their pictures, the files as
// "pointers:NAME".
#define POINTERS_DIR SL_RESOURCE_ROOT "/config/pointers"

const char *const sl_pointer_states[SL_POINTER_STATES] = { "arrow", "hand", "text", "wait",
                                                           "resize-h", "resize-v", "move", "no" };
#define CACHE_DIR SL_RESOURCE_ROOT "/cache"
#define CACHE_LIST CACHE_DIR "/skins.cfg"
#define SKINS_MAX 5u
#define RECIPE_MAX (64u * 1024u)
#define THEME_FILE_MAX (16u * 1024u * 1024u)   // as a .petheme's files (peos/petheme.h)
#define SYSTEM_FONT_MAX (32u * 1024u * 1024u)  // a font of PeOS's a face names (a CJK one is big)
// ground, shadow, light, outline (-n at night), and for a theme's images
// (tint=$accent, phase 11) the accent and the neon
#define NCOLS 6

static sl_skin_t g_overlay;
static uint8_t g_overlay_on;
static uint64_t g_overlay_print;
// The overlay taken off last: still alive, because windows, dock and tiles
// keep pointers to its sprites until they look them up again (the next
// frame, when they see the theme's new version). Freed at the next change.
static sl_skin_t g_retired;
static uint8_t g_retired_on;
// The print the theme asks for now (0: the skin's own); the last one that
// could not be baked (not tried again until the theme changes).
static uint64_t g_want, g_failed;
// The last print for which nothing came out other: the system's skin.
static uint64_t g_empty;
// The faces the glyphs module was given last (their recipes, Settings' font).
static uint64_t g_glyph_print;

// The bake on its thread: what it is given, what it gives back.
static struct {
    int64_t tid;                 // > 0 while a thread is out
    volatile uint32_t done;      // set by the thread, last
    uint64_t print;
    uint8_t night;
    char *recipe;                // copies, the thread's
    char *theme;                 // NULL: no theme skin
    const char *names[NCOLS];
    sl_ui_color_t cols[NCOLS];
    char path[96];
    const sl_skin_t *base;       // the main skin: the masks of "shape" (read only)
    sl_skin_t next;
    int ok, kept;                // parsed; written to the cache
    int empty;                   // nothing comes out other: no skin over it
    skt_result_t res;
    uint64_t ns;                 // how long it took
} g_job;
// The thread's stack: nanosvg and stb_truetype keep their work in malloc'd
// memory, but parse with a few KB of their own frames.
static uint8_t g_job_stack[256u * 1024u] __attribute__((aligned(16)));

static void overlay_retire(void) {
    sl_skin_set_overlay(g_sl_skin_overlay, NULL);   // the one retired before goes now
    if (g_retired_on) sl_skin_free(&g_retired);
    g_retired = g_overlay;
    g_retired_on = g_overlay_on;
    memset(&g_overlay, 0, sizeof(g_overlay));
    g_overlay_on = 0u;
    g_overlay_print = 0u;
}

// Everything that kept a sprite of the skin looks it up again: the theme's
// version moves on, windows and the desktop are drawn again.
static void skin_changed(sl_ctx_t *ctx) {
    sl_ui_runtime_touch();
    sl_skin_metrics_all(&ctx->skin);   // the parts' measures (phase 14) before they are laid out again
    sl_windows_theme_changed(ctx);
    sl_cursor_skin_changed(ctx);
    sl_desk_build(ctx);
    sl_dirty_mark_full();
}

static void overlay_drop(sl_ctx_t *ctx) {
    if (!g_overlay_on) return;
    overlay_retire();
    sl_skin_set_overlay(NULL, g_retired_on ? &g_retired : NULL);
    skin_changed(ctx);
}

static uint64_t fnv(uint64_t h, const void *data, size_t n) {
    const uint8_t *p = data;
    for (size_t i = 0; i < n; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

static int path_len(const char *p) { return (int)strlen(p); }

// A recipe without its "cursor" lines, in place: its new length.
static size_t drop_lines(char *text, size_t n, const char *kind, const char *name);

static size_t drop_cursor_lines(char *text, size_t n) {
    return drop_lines(text, n, "cursor", NULL);
}

// The text without its lines "KIND NAME ..." (any NAME when name is NULL).
static size_t drop_lines(char *text, size_t n, const char *kind, const char *name) {
    size_t out = 0, kl = strlen(kind), nl = name ? strlen(name) : 0u;
    for (size_t at = 0; at < n;) {
        size_t end = at;
        while (end < n && text[end] != '\n') end++;
        size_t ws = at;
        while (ws < end && (text[ws] == ' ' || text[ws] == '\t')) ws++;
        int hit = end - ws > kl && !strncmp(text + ws, kind, kl) && (text[ws + kl] == ' ' || text[ws + kl] == '\t');
        if (hit && name) {
            size_t w = ws + kl;
            while (w < end && (text[w] == ' ' || text[w] == '\t')) w++;
            hit = end - w >= nl && !strncmp(text + w, name, nl) &&
                  (w + nl == end || text[w + nl] == ' ' || text[w + nl] == '\t' || text[w + nl] == '\r');
        }
        if (!hit) {
            memmove(text + out, text + at, end - at);
            out += end - at;
            if (end < n) text[out++] = '\n';
        }
        at = end + 1u;
    }
    text[out] = '\0';
    return out;
}

// The recipe's own value of a "color" line, or -1 if it has none.
static int recipe_color(const char *recipe, const char *name, uint8_t rgb[3]) {
    size_t nl = strlen(name);
    for (const char *l = recipe; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        if (strncmp(l, "color ", 6) != 0) continue;
        const char *p = l + 6;
        while (*p == ' ') p++;
        if (strncmp(p, name, nl) != 0 || (p[nl] != ' ' && p[nl] != '\t')) continue;
        p += nl;
        while (*p == ' ' || *p == '\t') p++;
        unsigned v = 0;
        if (sscanf(p, "%6x", &v) != 1) return -1;
        rgb[0] = (uint8_t)(v >> 16);
        rgb[1] = (uint8_t)(v >> 8);
        rgb[2] = (uint8_t)v;
        return 0;
    }
    return -1;
}

// The list of the kept skins, newest first, with `print` put first; the
// ones past SKINS_MAX are deleted.
static void cache_list_use(uint64_t print) {
    char text[512] = "", out[512] = "";
    size_t n = 0;
    if (peos_read_file(CACHE_LIST, (size_t)path_len(CACHE_LIST), text, sizeof(text) - 1u, &n) >= 0) text[n] = '\0';
    else text[0] = '\0';
    uint64_t list[16];
    unsigned count = 0;
    list[count++] = print;
    for (char *l = text; l && *l && count < 16u; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        unsigned long long v = 0;
        if (sscanf(l, "%16llx", &v) != 1 || (uint64_t)v == print) continue;
        list[count++] = (uint64_t)v;
    }
    size_t o = 0;
    for (unsigned i = 0; i < count; i++) {
        if (i >= SKINS_MAX) {   // too many: the oldest go, file and all
            char path[96];
            snprintf(path, sizeof(path), CACHE_DIR "/skin-%016llx.slsk", (unsigned long long)list[i]);
            (void)peos_unlink(path, strlen(path));
            printf("starlight: skin: %016llx out of the cache (%u at most)\n", (unsigned long long)list[i], SKINS_MAX);
            continue;
        }
        o += (size_t)snprintf(out + o, sizeof(out) - o, "%016llx\n", (unsigned long long)list[i]);
    }
    (void)peos_write_file(CACHE_LIST, (size_t)path_len(CACHE_LIST), out, o, PEOS_O_CREAT | PEOS_O_TRUNC | PEOS_O_WRITE);
}

// A mask of the main skin by name, for "shape" (the fin). On the bake
// thread: the main skin's table only, never the overlay (the main thread's).
static const uint8_t *base_mask(void *user, const char *name, int *w, int *h) {
    const sl_skin_t *skin = user;
    for (uint32_t i = 0; skin && i < skin->count; i++) {
        const slsk_entry_t *e = &skin->entries[i];
        if (e->kind != SLSK_KIND_MASK || strncmp(e->name, name, SLSK_NAME_MAX) != 0) continue;
        *w = e->width;
        *h = e->height;
        return skin->buf + e->offset;
    }
    return NULL;
}

// A file of the theme's skin, by its plain name (no folder: a recipe from
// outside never reads anything else). On the bake thread.
static uint8_t *theme_read(void *user, const char *rel, size_t *len) {
    (void)user;
    char path[128];
    size_t max = THEME_FILE_MAX;
    if (!strncmp(rel, "system:", 7)) {   // a font PeOS has (phase 12): /starlight/fonts, the skin's
        if (sl_glyphs_system_path(rel + 7, path, sizeof(path)) != 0) return NULL;
        max = SYSTEM_FONT_MAX;
    } else if (!strncmp(rel, "cursors:", 8)) {   // a set of cursors Settings chose (phase 13)
        const char *n = rel + 8;
        if (!n[0] || n[0] == '.' || strchr(n, '/') || strchr(n, '\\') || strlen(n) > 63u) return NULL;
        snprintf(path, sizeof(path), CURSORS_DIR "/%s", n);
    } else if (!strncmp(rel, "pointers:", 9)) {   // a pointer of the user's (phase 19, step 7)
        const char *n = rel + 9;
        if (!n[0] || n[0] == '.' || strchr(n, '/') || strchr(n, '\\') || strlen(n) > 63u) return NULL;
        snprintf(path, sizeof(path), POINTERS_DIR "/%s", n);
    } else {
        if (!rel[0] || rel[0] == '.' || strchr(rel, '/') || strchr(rel, '\\') || strlen(rel) > 63u) return NULL;
        snprintf(path, sizeof(path), THEME_DIR "/%s", rel);
    }
    peos_stat_t st;
    if (peos_stat(path, strlen(path), &st, sizeof(st)) != 0 || st.is_dir || st.size > max) return NULL;
    uint8_t *buf = malloc((size_t)st.size + 1u);
    size_t n = 0;
    if (!buf || peos_read_file(path, strlen(path), buf, (size_t)st.size, &n) < 0) {
        free(buf);
        return NULL;
    }
    buf[n] = 0;
    *len = n;
    return buf;
}

// The theme skin's files in the print: their names, sizes and times (a file
// changed by Settings has another time), without reading them.
static uint64_t theme_files_print(uint64_t h, const char *dir) {
    static char names[8192];
    uint64_t r = peos_readdir(dir, strlen(dir), names, sizeof(names));
    if ((int64_t)r < 0) return h;
    for (char *l = names; *l;) {
        char *nl = strchr(l, '\n');
        if (nl) *nl = '\0';
        char path[128];
        peos_stat_t st;
        snprintf(path, sizeof(path), "%s/%s", dir, l);
        if (*l && peos_stat(path, strlen(path), &st, sizeof(st)) == 0) {
            h = fnv(h, l, strlen(l));
            h = fnv(h, &st.size, sizeof(st.size));
            h = fnv(h, &st.mtime_ns, sizeof(st.mtime_ns));
        }
        if (!nl) break;
        l = nl + 1;
    }
    return h;
}

// What is over the main skin, baked. On the bake thread: no strtok (one
// state for the whole program), no stdio.
static void job_run(void) {
    uint64_t t0 = peos_time_ns();
    skt_job_t j;
    memset(&j, 0, sizeof(j));
    j.base = g_job.recipe;
    j.theme = g_job.theme;
    j.night = g_job.night;
    j.ncolours = NCOLS;
    for (int i = 0; i < NCOLS; i++) {
        j.colour_names[i] = g_job.names[i];
        j.colours[i] = (skb_rgb_t){ g_job.cols[i].r / 255.0f, g_job.cols[i].g / 255.0f, g_job.cols[i].b / 255.0f };
        j.alphas[i] = g_job.cols[i].a / 255.0f;
    }
    j.base_mask = base_mask;
    j.base_mask_user = (void *)g_job.base;
    j.read = theme_read;
    size_t len = 0;
    uint8_t *file = skt_bake(&j, &len, &g_job.res);
    memset(&g_job.next, 0, sizeof(g_job.next));
    g_job.empty = !file && !g_job.res.error[0];
    g_job.ok = g_job.empty || (file && sl_skin_parse(&g_job.next, file, len));
    if (file && g_job.ok) {
        g_job.next.buf = file;   // owned now (sl_skin_free frees it)
        g_job.next.len = len;
        (void)peos_mkdir_p(CACHE_DIR, strlen(CACHE_DIR));
        g_job.kept = peos_write_file(g_job.path, strlen(g_job.path), file, len,
                                     PEOS_O_CREAT | PEOS_O_TRUNC | PEOS_O_WRITE) >= 0;
    } else {
        free(file);
    }
    g_job.ns = peos_time_ns() - t0;
}

static void job_thread(void *arg) {
    (void)arg;
    job_run();
    __atomic_store_n(&g_job.done, 1u, __ATOMIC_RELEASE);
    sl_wake_signal();   // the desktop, waiting, installs it
    peos_thread_exit(0);
}

// The skin `next` (print) over the main one; the old one retired.
static void install(sl_ctx_t *ctx, sl_skin_t *next, uint64_t print, const char *how, uint64_t ns) {
    printf("starlight: skin %016llx (%s): %u pieces %s in %u ms\n", (unsigned long long)print,
           sl_ui_runtime_night() ? "night" : "day", (unsigned)next->count, how, (unsigned)(ns / 1000000u));
    overlay_retire();
    g_overlay = *next;
    g_overlay_on = 1u;
    g_overlay_print = print;
    sl_skin_set_overlay(&g_overlay, g_retired_on ? &g_retired : NULL);
    cache_list_use(print);
    skin_changed(ctx);
}

// One line at the end of text (n bytes of cap), if it fits.
static size_t add_line(char *text, size_t n, size_t cap, const char *line) {
    int w = snprintf(text + n, cap - n, "\n%s\n", line);
    return (w > 0 && (size_t)w < cap - n) ? n + (size_t)w : n;
}

// What Settings' Theme tab puts over the theme (docs/skin-colors-plan.md,
// phase 19, step 7), as recipe lines after the theme's: the titles' and the
// monospace's faces, the clock's fonts (as Theme Editor writes them), a
// pointer for each state given (the hot spot the user's, the size and the
// style the system's), the window bar's layout. The lines they replace go
// first (a font or a cursor is baked once).
static size_t over_theme(const sl_ctx_t *ctx, char *text, size_t n, size_t cap, int *has, int *pointers) {
    char line[160];
    static const struct { const char *role; int which; } faces[] = {
        { "ui-medium", 0 }, { "ui-semi", 0 }, { "mono", 1 }, { "mono-light", 1 }, { "mono-semi", 1 },
    };
    for (size_t i = 0; i < sizeof(faces) / sizeof(faces[0]); i++) {
        const char *f = faces[i].which ? ctx->face_mono : ctx->face_titles;
        if (!f[0]) continue;
        snprintf(line, sizeof(line), "face %s system:%s", faces[i].role, f);
        n = add_line(text, n, cap, line);
        *has = 1;
    }
    if (ctx->face_clock[0]) {
        static const struct { const char *name; unsigned px; } clock[] = {
            { "clock-136", 136u }, { "clock-30", 30u }, { "mono-64", 64u }, { "ui-72-xlight", 72u },
        };
        for (size_t i = 0; i < sizeof(clock) / sizeof(clock[0]); i++) {
            n = drop_lines(text, n, "font", clock[i].name);
            snprintf(line, sizeof(line), "font %s system:%s %u digits", clock[i].name, ctx->face_clock, clock[i].px);
            n = add_line(text, n, cap, line);
        }
        *has = 1;
    }
    for (uint32_t s = 0; s < SL_POINTER_STATES; s++) {
        const char *p = ctx->pointer[s];
        if (!p[0]) continue;
        // "FILE SIZE HX HY" (checked when read): the numbers as they are
        char file[64];
        const char *sp = strchr(p, ' ');
        if (!sp || (size_t)(sp - p) >= sizeof(file)) continue;
        memcpy(file, p, (size_t)(sp - p));
        file[sp - p] = '\0';
        n = drop_lines(text, n, "cursor", sl_pointer_states[s]);
        snprintf(line, sizeof(line), "cursor %s pointers:%s %s cursor", sl_pointer_states[s], file, sp + 1);
        n = add_line(text, n, cap, line);
        *has = 1;
        *pointers = 1;
    }
    if (ctx->bar_layout[0]) {
        snprintf(line, sizeof(line), "metrics window layout=%s", ctx->bar_layout);
        n = add_line(text, n, cap, line);
        *has = 1;
    }
    text[n] = '\0';
    return n;
}

void sl_skin_colors_apply(sl_ctx_t *ctx) {
    if (!ctx || !ctx->skin_loaded) return;
    uint8_t night = sl_ui_runtime_night();
    sl_ui_theme_t th;
    sl_ui_theme_runtime_get(&th);
    const char *names[NCOLS] = { night ? "ground-n" : "ground", night ? "shadow-n" : "shadow",
                                 night ? "light-n" : "light", night ? "outline-n" : "outline", "accent", "neon" };
    // the outline as strong as the shadows are faint (0 with the shadows opaque)
    sl_ui_color_t outline = th.colors[SL_UI_COLOR_OUTLINE];
    outline.a = sl_ui_outline_alpha(&th.colors[SL_UI_COLOR_OUTLINE], &th.colors[SL_UI_COLOR_SHADOW_DARK],
                                    &th.colors[SL_UI_COLOR_SHADOW_LIGHT]);
    const sl_ui_color_t cols[NCOLS] = { th.colors[SL_UI_COLOR_BG_CANVAS], th.colors[SL_UI_COLOR_SHADOW_DARK],
                                        th.colors[SL_UI_COLOR_SHADOW_LIGHT], outline,
                                        th.colors[SL_UI_COLOR_ACCENT], th.colors[SL_UI_COLOR_NEON] };

    static char recipe[RECIPE_MAX], theme[RECIPE_MAX];
    size_t rn = 0, tn = 0;
    if (peos_read_file(RECIPE, (size_t)path_len(RECIPE), recipe, sizeof(recipe) - 1u, &rn) < 0) {
        g_want = 0u;
        overlay_drop(ctx);   // no recipe in this image: the skin as it was baked
        return;
    }
    recipe[rn] = '\0';
    // The theme's own skin (Settings keeps it at most RECIPE_MAX: petheme.h).
    int has_theme = peos_read_file(THEME_RECIPE, (size_t)path_len(THEME_RECIPE), theme, sizeof(theme) - 1u, &tn) >= 0 &&
                    tn > 0u;
    theme[has_theme ? tn : 0] = '\0';
    if (!has_theme) tn = 0u;
    int theme_file = has_theme;
    // Settings' cursors (phase 13): PeOS's own (the theme's cursor lines
    // out), or an installed theme's set (its lines in, the theme's out).
    if (ctx->cursor_set[0]) {
        tn = drop_cursor_lines(theme, tn);
        if (strcmp(ctx->cursor_set, "peos") != 0) {
            size_t cn = 0;
            if (tn + 1u < sizeof(theme) &&
                peos_read_file(CURSORS_RECIPE, (size_t)path_len(CURSORS_RECIPE), theme + tn + 1u,
                               sizeof(theme) - tn - 2u, &cn) >= 0 && cn > 0u) {
                theme[tn] = '\n';
                tn += cn + 1u;
                theme[tn] = '\0';
                has_theme = 1;
            }
        }
    }
    // Settings' Font (phase 12): its face for every ui role, over the skin's
    // and the theme's; the sizes of those roles are baked again from it.
    if (ctx->ui_face[0]) {
        static const char *const roles[] = { "ui", "ui-medium", "ui-light", "ui-xlight", "ui-semi" };
        for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
            int w = snprintf(theme + tn, sizeof(theme) - tn, "\nface %s system:%s\n", roles[i], ctx->ui_face);
            if (w > 0 && (size_t)w < sizeof(theme) - tn) tn += (size_t)w;
        }
        has_theme = 1;
    }
    // Over the theme (phase 19, step 7): what Settings gives for one role or
    // one state goes after the theme's own lines, the lines it replaces out.
    int pointers = 0;
    tn = over_theme(ctx, theme, tn, sizeof(theme), &has_theme, &pointers);
    // The letters the atlases lack come from these faces' files.
    uint64_t gprint = fnv(fnv(1469598103934665603ull, recipe, rn), theme, tn);
    if (gprint != g_glyph_print) {
        g_glyph_print = gprint;
        sl_glyphs_faces(recipe, has_theme ? theme : NULL, THEME_DIR, ctx->ui_face);
    }
    // The recipe's own colours (the outline then has no alpha) and no theme
    // skin: nothing to bake.
    int same = !has_theme;
    for (int i = 0; i < 3 && same; i++) {
        uint8_t rgb[3];
        if (recipe_color(recipe, names[i], rgb) != 0 || rgb[0] != cols[i].r || rgb[1] != cols[i].g ||
            rgb[2] != cols[i].b || cols[i].a != 255u)
            same = 0;
    }
    if (same) {
        if (g_overlay_on) printf("starlight: skin: the system's own\n");
        g_want = 0u;
        overlay_drop(ctx);
        return;
    }
    uint64_t print = fnv(1469598103934665603ull, &night, 1);
    for (int i = 0; i < NCOLS; i++) print = fnv(print, &cols[i], sizeof(cols[i]));
    print = fnv(print, recipe, rn);
    if (has_theme) print = fnv(print, theme, tn);
    if (theme_file) print = theme_files_print(print, THEME_DIR);
    if (ctx->cursor_set[0] && strcmp(ctx->cursor_set, "peos") != 0) print = theme_files_print(print, CURSORS_DIR);
    if (pointers) print = theme_files_print(print, POINTERS_DIR);
    g_want = print;
    if (g_overlay_on && print == g_overlay_print) return;   // this one already
    // being baked: the thread writes the cache before it is done, and puts
    // it on itself (installing it from the cache too did it twice)
    if (g_job.tid && print == g_job.print) return;

    char path[96];
    snprintf(path, sizeof(path), CACHE_DIR "/skin-%016llx.slsk", (unsigned long long)print);
    uint64_t t0 = peos_time_ns();
    sl_skin_t next;
    memset(&next, 0, sizeof(next));
    if (peos_is_file(path, strlen(path)) > 0 && sl_skin_load(&next, path)) {
        install(ctx, &next, print, "from the cache", peos_time_ns() - t0);
        return;
    }
    if (g_job.tid) return;   // one bake at a time: the tick starts this one after it
    if (print == g_failed) return;   // it did not bake: the skin as it is
    if (print == g_empty) {          // nothing comes out other: the system's own
        overlay_drop(ctx);
        return;
    }

    // Baked on a thread: the skin of before stays on until it is done.
    g_job.recipe = malloc(rn + 1u);
    g_job.theme = has_theme ? malloc(tn + 1u) : NULL;
    if (!g_job.recipe || (has_theme && !g_job.theme)) {
        free(g_job.recipe);
        free(g_job.theme);
        g_job.recipe = g_job.theme = NULL;
        return;
    }
    memcpy(g_job.recipe, recipe, rn + 1u);
    if (has_theme) memcpy(g_job.theme, theme, tn + 1u);
    g_job.print = print;
    g_job.night = night;
    for (int i = 0; i < NCOLS; i++) {
        g_job.names[i] = names[i];   // string literals
        g_job.cols[i] = cols[i];
    }
    snprintf(g_job.path, sizeof(g_job.path), "%s", path);
    g_job.base = &ctx->skin;
    g_job.ok = g_job.kept = g_job.empty = 0;
    g_job.done = 0u;
    g_job.tid = peos_thread_spawn(job_thread, NULL, g_job_stack + sizeof(g_job_stack));
    if (g_job.tid <= 0) {   // no thread: bake here, the screen waits
        g_job.tid = 0;
        job_run();
        g_job.done = 1u;
        g_job.tid = -1;   // collected by the tick below, without a wait
        sl_skin_colors_tick(ctx);
        return;
    }
    printf("starlight: skin %016llx: baking on a thread%s\n", (unsigned long long)print,
           has_theme ? " (the theme's skin)" : "");
}

int sl_skin_colors_busy(void) {
    return g_job.tid != 0;
}

void sl_skin_colors_tick(sl_ctx_t *ctx) {
    if (!g_job.tid || !__atomic_load_n(&g_job.done, __ATOMIC_ACQUIRE)) return;
    if (g_job.tid > 0) {
        int st = 0;
        (void)peos_waitpid((uint64_t)g_job.tid, &st);
    }
    g_job.tid = 0;
    free(g_job.recipe);
    free(g_job.theme);
    g_job.recipe = g_job.theme = NULL;
    if (!g_job.ok) {
        if (g_job.res.line)
            printf("starlight: skin: cannot bake it (%s line %d: %s), the skin as it was\n",
                   g_job.res.theme_line ? "the theme's skin.cfg," : "skin.cfg,", g_job.res.line, g_job.res.error);
        else
            printf("starlight: skin: cannot bake it (%s), the skin as it was\n",
                   g_job.res.error[0] ? g_job.res.error : "a bad file");
        g_failed = g_job.print;
    } else if (g_job.empty) {   // nothing comes out other: the system's skin
        printf("starlight: skin %016llx: nothing to bake, the system's own (%u ms)\n",
               (unsigned long long)g_job.print, (unsigned)(g_job.ns / 1000000u));
        g_empty = g_job.print;
        if (g_job.print == g_want) overlay_drop(ctx);
    } else {
        if (!g_job.kept) printf("starlight: skin: cannot keep it in %s\n", CACHE_DIR);
        if (g_job.print == g_want) {
            printf("starlight: skin %016llx: %d pieces, %d of the system's again, %d of the theme's\n",
                   (unsigned long long)g_job.print, g_job.res.entries, g_job.res.from_system, g_job.res.from_theme);
            install(ctx, &g_job.next, g_job.print, "baked", g_job.ns);
        } else {   // the theme changed meanwhile: only kept for later
            sl_skin_free(&g_job.next);
            if (g_job.kept) cache_list_use(g_job.print);
        }
    }
    // The theme wants another one: its turn now.
    if (g_want && g_want != g_overlay_print && g_want != g_empty && g_want != g_failed) sl_skin_colors_apply(ctx);
}
