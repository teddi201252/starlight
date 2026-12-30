// The letters the atlases lack, from the font files: see glyphs.h.
#include "render/glyphs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "peos/peos.h"
#include "render/blit.h"
#include "render/skin_bake.h"
#include "ui_sdk.h"   // sl_ui_runtime_version
#include "stb/ttf_check.h"

#define SYSTEM_FONTS "/starlight/fonts"
#define SKIN_FONTS "/starlight/skin/fonts"
#define SKIN_DIR "/starlight/skin"
#define NAMES_MAX 96
#define FILES_MAX 24
#define FILE_MAX_BYTES (32u * 1024u * 1024u)
#define LOADED_MAX_BYTES (64u * 1024u * 1024u)
#define CACHE_SLOTS 512u

typedef struct {
    char path[128];
    uint8_t *data;              // read at the first glyph asked of it
    skb_ttf_t *ttf;
    uint8_t failed;             // not there, or not a font: not tried again
} gfile_t;

static struct {
    const sl_skin_t *skin;
    char names[NAMES_MAX][SLSK_NAME_MAX];   // the atlases' names
    int8_t name_file[NAMES_MAX];            // their face's file, -1 none
    int nnames;
    gfile_t files[FILES_MAX];
    int nfiles;
    size_t loaded;
    uint32_t seen;              // the skin's version the pointers below are of
    const slsk_font_t *ptr[NAMES_MAX];
    uint32_t generation;        // moves on with every change of the faces: the cache's
} g;

typedef struct {
    uint32_t generation;
    uint32_t version;           // the skin's: after a change an atlas may sit where another was
    const slsk_font_t *font;
    uint32_t cp;
    slsk_glyph_t glyph;         // advance 0 and no bitmap: none of the files has it
    uint8_t *bmp;
} slot_t;

static slot_t g_cache[CACHE_SLOTS];

int sl_glyphs_system_path(const char *name, char *out, size_t cap) {
    if (!name[0] || name[0] == '.' || strchr(name, '/') || strlen(name) > 80u) return -1;
    peos_stat_t st;
    snprintf(out, cap, SYSTEM_FONTS "/%s", name);
    if (peos_stat(out, strlen(out), &st, sizeof(st)) == 0 && !st.is_dir) return 0;
    snprintf(out, cap, SKIN_FONTS "/%s", name);
    return 0;
}

static int file_index(const char *path) {
    for (int i = 0; i < g.nfiles; i++) {
        if (!strcmp(g.files[i].path, path)) return i;
    }
    if (g.nfiles == FILES_MAX) return -1;
    gfile_t *f = &g.files[g.nfiles];
    memset(f, 0, sizeof(*f));
    snprintf(f->path, sizeof(f->path), "%s", path);
    return g.nfiles++;
}

static void drop_all(void) {
    for (int i = 0; i < g.nfiles; i++) {
        skb_ttf_close(g.files[i].ttf);
        free(g.files[i].data);
    }
    for (uint32_t i = 0; i < CACHE_SLOTS; i++) {
        free(g_cache[i].bmp);
        memset(&g_cache[i], 0, sizeof(g_cache[i]));
    }
    g.nfiles = g.nnames = 0;
    g.loaded = 0;
    g.seen = 0;
    memset(g.ptr, 0, sizeof(g.ptr));
}

// A recipe's face and font lines: role -> file, font name -> role.
typedef struct {
    char role[32];
    char path[128];
} face_t;

static void read_recipe(const char *text, const char *dir, face_t *faces, int *nf, int ui_fixed) {
    if (!text) return;
    const char *p = text;
    while (*p) {
        const char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        char line[256];
        if (len >= sizeof(line)) len = sizeof(line) - 1u;
        memcpy(line, p, len);
        line[len] = '\0';
        p = end ? end + 1 : p + len;
        char *hash = strchr(line, '#');
        if (hash) *hash = '\0';
        char k[16], a[64], b[128];
        int n = sscanf(line, "%15s %63s %127s", k, a, b);
        if (n == 3 && !strcmp(k, "face")) {
            // Settings' face holds the ui roles over the skin's (ui, ui-medium...)
            if (ui_fixed && !strncmp(a, "ui", 2) && (a[2] == '\0' || a[2] == '-')) continue;
            char path[128];
            if (!strncmp(b, "system:", 7)) {
                if (sl_glyphs_system_path(b + 7, path, sizeof(path)) != 0) continue;
            } else if (snprintf(path, sizeof(path), "%s/%s", dir, b) >= (int)sizeof(path)) {
                continue;
            }
            int at = *nf;
            for (int i = 0; i < *nf; i++) {
                if (!strcmp(faces[i].role, a)) at = i;
            }
            if (at >= 32) continue;
            snprintf(faces[at].role, sizeof(faces[at].role), "%s", a);
            snprintf(faces[at].path, sizeof(faces[at].path), "%s", path);
            if (at == *nf) (*nf)++;
        } else if (n == 3 && !strcmp(k, "font") && g.nnames < NAMES_MAX && strlen(a) < SLSK_NAME_MAX) {
            int at = g.nnames;
            for (int i = 0; i < g.nnames; i++) {
                if (!strcmp(g.names[i], a)) at = i;
            }
            // the role, kept in the file slot as -2 - index of the face, resolved below
            int fi = -1;
            for (int i = 0; i < *nf; i++) {
                if (!strcmp(faces[i].role, b)) fi = -2 - i;
            }
            if (fi == -1 && strchr(b, '.')) {   // a file of its own (the recipes before phase 12)
                char path[128];
                snprintf(path, sizeof(path), "%s/%s", dir, b);
                fi = file_index(path);
            }
            snprintf(g.names[at], sizeof(g.names[at]), "%s", a);
            g.name_file[at] = (int8_t)fi;
            if (at == g.nnames) g.nnames++;
        }
    }
}

void sl_glyphs_faces(const char *system_recipe, const char *theme_recipe, const char *theme_dir,
                     const char *ui_face) {
    drop_all();
    g.generation++;
    static face_t faces[32];
    int nf = 0;
    memset(faces, 0, sizeof(faces));
    if (ui_face && ui_face[0]) {   // Settings' face for every ui role
        static const char *const ui_roles[] = { "ui", "ui-medium", "ui-light", "ui-xlight", "ui-semi" };
        char path[128];
        if (sl_glyphs_system_path(ui_face, path, sizeof(path)) == 0) {
            for (size_t i = 0; i < sizeof(ui_roles) / sizeof(ui_roles[0]); i++) {
                snprintf(faces[nf].role, sizeof(faces[nf].role), "%s", ui_roles[i]);
                snprintf(faces[nf].path, sizeof(faces[nf].path), "%s", path);
                nf++;
            }
        }
    }
    int fixed = nf > 0;
    // the faces first (the theme's over the system's), then the fonts
    read_recipe(system_recipe, SKIN_DIR, faces, &nf, fixed);
    if (theme_recipe) read_recipe(theme_recipe, theme_dir, faces, &nf, fixed);
    for (int i = 0; i < nf; i++) (void)file_index(faces[i].path);
    // the roles' fonts once more, now that every face is known
    g.nnames = 0;
    read_recipe(system_recipe, SKIN_DIR, faces, &nf, fixed);
    if (theme_recipe) read_recipe(theme_recipe, theme_dir, faces, &nf, fixed);
    for (int i = 0; i < g.nnames; i++) {
        if (g.name_file[i] <= -2) g.name_file[i] = (int8_t)file_index(faces[-2 - g.name_file[i]].path);
    }
    // PeOS's own fonts after the faces: the scripts the faces have not
    static char list[4096];
    uint64_t r = peos_readdir(SYSTEM_FONTS, strlen(SYSTEM_FONTS), list, sizeof(list) - 1u);
    if ((int64_t)r >= 0) {
        list[sizeof(list) - 1u] = '\0';
        for (char *l = list; *l;) {
            char *nl = strchr(l, '\n');
            if (nl) *nl = '\0';
            size_t len = strlen(l);
            if (len > 4u && (!strcmp(l + len - 4u, ".ttf") || !strcmp(l + len - 4u, ".otf"))) {
                char path[128];
                snprintf(path, sizeof(path), SYSTEM_FONTS "/%s", l);
                (void)file_index(path);
            }
            if (!nl) break;
            l = nl + 1;
        }
    }
}

static const uint8_t *sl_glyphs_missing(const slsk_font_t *font, uint32_t cp, slsk_glyph_t *out);

void sl_glyphs_init(const sl_skin_t *skin) {
    g.skin = skin;
    g_sl_text_missing = sl_glyphs_missing;
}

static skb_ttf_t *open_file(gfile_t *f) {
    if (f->ttf || f->failed) return f->ttf;
    f->failed = 1;
    peos_stat_t st;
    if (peos_stat(f->path, strlen(f->path), &st, sizeof(st)) != 0 || st.is_dir || st.size > FILE_MAX_BYTES ||
        g.loaded + st.size > LOADED_MAX_BYTES)
        return NULL;
    int ours = !strncmp(f->path, SYSTEM_FONTS "/", sizeof(SYSTEM_FONTS));
    uint8_t *buf = calloc(1, (size_t)st.size + (ours ? 1u : TTF_PAD));
    size_t n = 0;
    if (!buf || peos_read_file(f->path, strlen(f->path), buf, (size_t)st.size, &n) < 0) {
        free(buf);
        return NULL;
    }
    // a theme's font is anybody's: looked at first (stb/ttf_check.h)
    f->ttf = ours || ttf_check(buf, n) ? skb_ttf_open(buf, n) : NULL;
    if (!f->ttf) {
        free(buf);
        return NULL;
    }
    f->data = buf;
    f->failed = 0;
    g.loaded += n;
    return f->ttf;
}

// The face's file of an atlas, -1 if none.
static int face_of(const slsk_font_t *font) {
    if (!g.skin) return -1;
    uint32_t v = sl_ui_runtime_version();
    if (g.seen != v) {   // the skin changed: the atlases moved
        memset(g.ptr, 0, sizeof(g.ptr));
        g.seen = v;
    }
    for (int i = 0; i < g.nnames; i++) {
        if (!g.ptr[i]) {
            const slsk_entry_t *e = sl_skin_find(g.skin, g.names[i]);
            g.ptr[i] = (e && e->kind == SLSK_KIND_FONT) ? sl_skin_font(g.skin, e) : NULL;
        }
        if (g.ptr[i] == font) return g.name_file[i];
    }
    return -1;
}

static const uint8_t *sl_glyphs_missing(const slsk_font_t *font, uint32_t cp, slsk_glyph_t *out) {
    memset(out, 0, sizeof(*out));
    if (!font || cp < 32u || cp == 0xFFFDu) return NULL;
    uint32_t h = (uint32_t)(((uintptr_t)font >> 4) * 2654435761u) ^ (cp * 40503u);
    slot_t *s = &g_cache[h % CACHE_SLOTS];
    uint32_t version = sl_ui_runtime_version();
    if (s->generation == g.generation && s->version == version && s->font == font && s->cp == cp) {
        *out = s->glyph;
        return s->bmp;
    }
    // the atlas's own face, then the other faces' files and PeOS's fonts in
    // their order (JetBrains Mono, the mono face, has Greek and Cyrillic)
    int own = face_of(font);
    uint8_t *bmp = NULL;
    slsk_glyph_t gl;
    memset(&gl, 0, sizeof(gl));
    for (int k = -1; k < g.nfiles; k++) {
        int i = k < 0 ? own : k;
        if (i < 0 || (k >= 0 && i == own)) continue;
        skb_ttf_t *t = open_file(&g.files[i]);
        if (!t || !skb_ttf_has(t, cp)) continue;
        if (skb_ttf_glyph(t, font->px, cp, &gl, &bmp) == 0) break;
    }
    // into its slot, the one there before out
    free(s->bmp);
    s->generation = g.generation;
    s->version = version;
    s->font = font;
    s->cp = cp;
    s->glyph = gl;
    s->bmp = bmp;
    *out = gl;
    return bmp;
}
