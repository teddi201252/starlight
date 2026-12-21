// The skin over the system's: see skin_theme.h (docs/skin-colors-plan.md,
// phase 8).
#include "render/skin_theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOKS 24

typedef struct {
    char *tok[TOKS];
    int n;
    int line;
    int theme;
} line_t;

typedef struct {
    line_t *v;
    int n, cap;
    char *text[2];              // the copies the tokens point into: the system's, the theme's
} lines_t;

// The recipe's lines split in tokens ('#' starts a comment). No strtok: one
// state for the whole program, and this runs on a thread.
static int split(lines_t *out, const char *recipe, int theme) {
    size_t len = strlen(recipe);
    char *text = malloc(len + 1u);
    if (!text) return -1;
    memcpy(text, recipe, len + 1u);
    int lineno = 0;
    for (char *l = text; l && *l;) {
        char *next = strchr(l, '\n');
        if (next) *next++ = '\0';
        lineno++;
        char *hash = strchr(l, '#');
        if (hash) *hash = '\0';
        line_t ln;
        memset(&ln, 0, sizeof(ln));
        for (char *p = l; *p && ln.n < TOKS;) {
            while (*p == ' ' || *p == '\t' || *p == '\r') *p++ = '\0';
            if (!*p) break;
            ln.tok[ln.n++] = p;
            while (*p && *p != ' ' && *p != '\t' && *p != '\r') p++;
        }
        l = next;
        if (!ln.n) continue;
        ln.line = lineno;
        ln.theme = theme;
        if (out->n == out->cap) {
            int cap = out->cap ? out->cap * 2 : 256;
            line_t *grown = realloc(out->v, (size_t)cap * sizeof(*grown));
            if (!grown) {
                free(text);
                return -1;
            }
            out->v = grown;
            out->cap = cap;
        }
        out->v[out->n++] = ln;
    }
    out->text[theme] = text;
    return 0;
}

static int is_def(const char *k) {
    return !strcmp(k, "color") || !strcmp(k, "ground") || !strcmp(k, "style") || !strcmp(k, "face");
}

// The system's lines that come out other with other colours.
static int is_colour_sprite(const char *k) {
    return !strcmp(k, "surface") || !strcmp(k, "tilebase") || !strcmp(k, "shape");
}

// The lines whose second token names what they bake, for the modes.
static int is_named_sprite(const char *k) {
    return is_colour_sprite(k) || !strcmp(k, "tile") || !strcmp(k, "filetile") || !strcmp(k, "appicon") ||
           !strcmp(k, "mask") || !strcmp(k, "shapemask") || !strcmp(k, "cursor") || !strcmp(k, "font") ||
           !strcmp(k, "control");
}

static int ends_n(const char *name) {
    size_t l = strlen(name);
    return l > 2u && name[l - 2u] == '-' && name[l - 1u] == 'n';
}

// A line of the same recipe that bakes NAME-n.
static int has_night(const lines_t *ls, const line_t *ln) {
    char want[SKB_NAME + 4];
    if (snprintf(want, sizeof(want), "%s-n", ln->tok[1]) >= (int)sizeof(want)) return 0;
    for (int i = 0; i < ls->n; i++) {
        const line_t *o = &ls->v[i];
        if (o->theme == ln->theme && o->n >= 2 && !strcmp(o->tok[0], ln->tok[0]) && !strcmp(o->tok[1], want)) return 1;
    }
    return 0;
}

// Baked in this mode? By day no "-n" piece; at night none with a "-n" one.
static int for_mode(const lines_t *ls, const line_t *ln, int night) {
    if (ln->n < 2 || !is_named_sprite(ln->tok[0])) return 1;
    if (!night) return !ends_n(ln->tok[1]);
    return !has_night(ls, ln);
}

// The style a system line is baked with, and whether it sits on the ground.
static const char *line_style(const line_t *ln, int *opaque) {
    const char *k = ln->tok[0];
    *opaque = 0;
    if (!strcmp(k, "surface") && ln->n == 3 && !strncmp(ln->tok[2], "image=", 6)) return NULL;
    if (!strcmp(k, "surface") && ln->n >= 4) {
        *opaque = 1;
        for (int i = 4; i < ln->n; i++) {
            if (!strcmp(ln->tok[i], "alpha")) *opaque = 0;
        }
        return ln->tok[2];
    }
    if (!strcmp(k, "tilebase") && ln->n >= 5) {
        *opaque = ln->n == 5;
        return ln->tok[2];
    }
    if (!strcmp(k, "shape") && ln->n >= 4) return ln->tok[3];
    return NULL;
}

// A colour of the bake by name, or NULL.
static const skb_var_t *var_of(const skb_t *s, const char *name) {
    for (int i = 0; i < s->var_count; i++) {
        if (!strcmp(s->vars[i].name, name)) return &s->vars[i];
    }
    return NULL;
}

// The system's "image NAME" line a "surface X image=NAME" uses, if its tint
// is a colour of the theme ("tint=$accent") that comes out other than the
// system's alone (phase 17): then both are baked again.
static const line_t *tinted_image(const lines_t *ls, const line_t *surf, const skb_t *s, const skb_t *ref) {
    const char *img = surf->tok[2] + 6;
    for (int i = 0; i < ls->n; i++) {
        const line_t *ln = &ls->v[i];
        if (ln->theme || ln->n < 3 || strcmp(ln->tok[0], "image") || strcmp(ln->tok[1], img)) continue;
        for (int k = 3; k < ln->n; k++) {
            if (strncmp(ln->tok[k], "tint=$", 6)) continue;
            const skb_var_t *a = var_of(s, ln->tok[k] + 6), *b = var_of(ref, ln->tok[k] + 6);
            if (!a || !b) return NULL;
            if (memcmp(&a->rgb, &b->rgb, sizeof(a->rgb)) || a->alpha != b->alpha) return ln;
        }
        return NULL;
    }
    return NULL;
}

// The theme's own masks first (its shapemask lines), then the main skin's.
typedef struct {
    skb_t *s;
    const skt_job_t *job;
} mask_ctx_t;

static const uint8_t *both_masks(void *user, const char *name, int *w, int *h) {
    mask_ctx_t *m = user;
    for (int i = 0; i < m->s->entry_count; i++) {
        const skb_entry_t *en = &m->s->entries[i];
        if (en->e.kind != SLSK_KIND_MASK || strcmp(en->e.name, name) != 0) continue;
        *w = en->e.width;
        *h = en->e.height;
        return en->data;
    }
    return m->job->base_mask ? m->job->base_mask(m->job->base_mask_user, name, w, h) : NULL;
}

static void lines_free(lines_t *ls) {
    free(ls->text[0]);
    free(ls->text[1]);
    free(ls->v);
}

static int run(skb_t *s, const line_t *ln, skt_result_t *res) {
    int r = skb_recipe_line(s, (char **)ln->tok, ln->n);
    if (r > 0) return 0;
    if (r == 0) skb_fail(s, "unknown line", ln->tok[0]);
    res->line = ln->line;
    res->theme_line = ln->theme;
    return -1;
}

uint8_t *skt_bake(const skt_job_t *job, size_t *len, skt_result_t *res) {
    static skb_t s, ref;   // a few KB of styles each: not on a thread's stack
    memset(res, 0, sizeof(*res));
    *len = 0;
    lines_t ls;
    memset(&ls, 0, sizeof(ls));
    if (split(&ls, job->base, 0) < 0 || (job->theme && split(&ls, job->theme, 1) < 0)) {
        lines_free(&ls);
        snprintf(res->error, sizeof(res->error), "out of memory");
        return NULL;
    }

    skb_init(&s);
    skb_init(&ref);
    mask_ctx_t mc = { &s, job };
    s.mask = both_masks;
    s.mask_user = &mc;
    s.read = job->read;
    s.read_user = job->read_user;
    s.replace = 1;
    for (int i = 0; i < job->ncolours; i++)
        (void)skb_var_set(&s, job->colour_names[i], job->colours[i], job->alphas[i], 1);

    uint8_t *file = NULL;
    int ok = 1;
    // The definitions: the system's, then the theme's over them (its colours
    // give way to the theme.cfg's ones, set above). ref: the system's alone,
    // to see which of its pieces come out other.
    for (int pass = 0; pass < 2 && ok; pass++) {
        for (int i = 0; i < ls.n && ok; i++) {
            const line_t *ln = &ls.v[i];
            if (ln->theme != pass || !is_def(ln->tok[0])) continue;
            if (run(&s, ln, res) != 0) ok = 0;
            if (ok && pass == 0 && skb_recipe_line(&ref, (char **)ln->tok, ln->n) < 0) ok = 0;
        }
    }
    // The system's fonts whose face is another file now (phase 12): the
    // theme's, or the one Settings chose.
    for (int i = 0; i < ls.n && ok; i++) {
        const line_t *ln = &ls.v[i];
        if (ln->theme || strcmp(ln->tok[0], "font") != 0 || ln->n < 4) continue;
        const char *a = skb_face_file(&s, ln->tok[2]), *b = skb_face_file(&ref, ln->tok[2]);
        if (!a || !b || !strcmp(a, b)) continue;
        int before = s.entry_count;
        if (run(&s, ln, res) != 0) ok = 0;
        res->from_system += s.entry_count - before;
    }
    // The system's pieces that come out other.
    for (int i = 0; i < ls.n && ok; i++) {
        const line_t *ln = &ls.v[i];
        if (ln->theme || !is_colour_sprite(ln->tok[0]) || !for_mode(&ls, ln, job->night)) continue;
        int opaque = 0;
        const char *name = line_style(ln, &opaque);
        if (!name && !strcmp(ln->tok[0], "surface")) {
            // a picture (phase 11): again only if it is tinted with a colour of
            // the theme that comes out other (phase 17)
            const line_t *im = tinted_image(&ls, ln, &s, &ref);
            if (!im) continue;
            int before = s.entry_count;
            if (run(&s, im, res) != 0 || run(&s, ln, res) != 0) ok = 0;
            res->from_system += s.entry_count - before;
            continue;
        }
        const skb_style_t *a = name ? skb_find_style(&s, name) : NULL, *b = name ? skb_find_style(&ref, name) : NULL;
        int other = !a || !b || memcmp(a, b, sizeof(*a)) != 0 ||
                    (opaque && memcmp(&s.ground, &ref.ground, sizeof(s.ground)) != 0);
        if (!other) continue;
        int before = s.entry_count;
        if (run(&s, ln, res) != 0) ok = 0;
        res->from_system += s.entry_count - before;
    }
    // Every line of the theme's recipe (its definitions are in already).
    s.entry_flags = SLSK_FLAG_THEME;
    for (int i = 0; i < ls.n && ok; i++) {
        const line_t *ln = &ls.v[i];
        if (!ln->theme || is_def(ln->tok[0]) || !for_mode(&ls, ln, job->night)) continue;
        if (run(&s, ln, res) != 0) ok = 0;
    }
    if (ok) {
        for (int i = 0; i < s.entry_count; i++) {
            if (s.entries[i].e.flags & SLSK_FLAG_THEME) res->from_theme++;
        }
        // a system piece baked again and then the theme's: counted once, as the theme's
        res->from_system = s.entry_count - res->from_theme;
        res->entries = s.entry_count;
        if (s.entry_count > 0) {
            *len = skb_write(&s, &file);
            if (!*len) {
                snprintf(res->error, sizeof(res->error), "out of memory");
                ok = 0;
            }
        }
    }
    if (!ok && !res->error[0]) snprintf(res->error, sizeof(res->error), "%s", s.error[0] ? s.error : ref.error);
    skb_free(&s);
    skb_free(&ref);
    lines_free(&ls);
    if (!ok) {
        free(file);
        *len = 0;
        return NULL;
    }
    return file;
}
