// The list of what the user gave each app, and its text: see given.h.
#include "given.h"

#include "peos/path_rules.h"

#include <string.h>

static int given_ok(const char *bundle, const peos_path_grant_t *g) {
    return bundle && strlen(bundle) < SL_BUNDLE_PATH_MAX && peos_path_normal(bundle) && sl_bundle_path_in_catalog(bundle) &&
           (g->rights & PEOS_PATH_READ) && !(g->rights & ~PEOS_PATH_RIGHTS_ALL) && peos_path_give(g->prefix) == PEOS_GIVE_OK;
}

static void given_out(sl_given_list_t *l, uint32_t i) {
    memmove(&l->item[i], &l->item[i + 1u], (l->n - i - 1u) * sizeof(l->item[0]));
    l->n--;
}

int sl_given_put(sl_given_list_t *l, const char *bundle, const peos_path_grant_t *g) {
    if (!given_ok(bundle, g)) return -1;
    for (uint32_t i = 0u; i < l->n; i++) {
        if (strcmp(l->item[i].bundle, bundle) == 0 && peos_path_below(g->prefix, l->item[i].grant.prefix) &&
            (l->item[i].grant.rights & g->rights) == g->rights)
            return 0;
    }
    for (uint32_t i = 0u; i < l->n;) {
        if (strcmp(l->item[i].bundle, bundle) == 0 && peos_path_below(l->item[i].grant.prefix, g->prefix) &&
            (g->rights & l->item[i].grant.rights) == l->item[i].grant.rights)
            given_out(l, i);
        else i++;
    }
    if (l->n >= SL_GIVEN_MAX) return -1;
    sl_given_t *e = &l->item[l->n++];
    memset(e, 0, sizeof(*e));
    strcpy(e->bundle, bundle);
    e->grant.rights = g->rights;
    strcpy(e->grant.prefix, g->prefix);
    return 1;
}

int sl_given_drop(sl_given_list_t *l, const char *bundle, const char *path) {
    for (uint32_t i = 0u; i < l->n; i++) {
        if (strcmp(l->item[i].bundle, bundle) != 0 || strcmp(l->item[i].grant.prefix, path) != 0) continue;
        given_out(l, i);
        return 1;
    }
    return 0;
}

uint32_t sl_given_of(const sl_given_list_t *l, const char *bundle, peos_path_grant_t *out, uint32_t max) {
    uint32_t n = 0u;
    for (uint32_t i = 0u; bundle && i < l->n; i++) {
        if (strcmp(l->item[i].bundle, bundle) != 0) continue;
        if (n < max) out[n] = l->item[i].grant;
        n++;
    }
    return n;
}

void sl_given_parse(sl_given_list_t *l, const char *text, size_t len) {
    l->n = 0u;
    for (size_t at = 0u; at < len;) {
        size_t end = at;
        while (end < len && text[end] != '\n') end++;
        char line[8u + SL_BUNDLE_PATH_MAX + PEOS_PATH_MAX_PREFIX];
        size_t n = end - at;
        if (n && n < sizeof(line) && !memchr(text + at, '\0', n)) {
            memcpy(line, text + at, n);
            line[n] = '\0';
            char *bundle = strchr(line, '\t'), *path = bundle ? strchr(bundle + 1, '\t') : NULL;
            if (path) {
                *bundle++ = '\0';
                *path++ = '\0';
                peos_path_grant_t g;
                memset(&g, 0, sizeof(g));
                g.rights = strcmp(line, "rw") == 0 ? PEOS_PATH_RIGHTS_ALL : strcmp(line, "r") == 0 ? PEOS_PATH_READ : 0u;
                if (strlen(path) < sizeof(g.prefix)) {
                    strcpy(g.prefix, path);
                    (void)sl_given_put(l, bundle, &g);
                }
            }
        }
        at = end + 1u;
    }
}

size_t sl_given_format(const sl_given_list_t *l, char *out, size_t cap) {
    size_t n = 0u;
    for (uint32_t i = 0u; i < l->n; i++) {
        const char *part[6] = { l->item[i].grant.rights == PEOS_PATH_RIGHTS_ALL ? "rw" : "r", "\t", l->item[i].bundle, "\t",
                                l->item[i].grant.prefix, "\n" };
        for (int k = 0; k < 6; k++) {
            size_t m = strlen(part[k]);
            if (n + m >= cap) return 0u;
            memcpy(out + n, part[k], m);
            n += m;
        }
    }
    if (n < cap) out[n] = '\0';
    return n;
}
