// The file of what the user gave each app: see given.h.
#include "given.h"

#include "peos/peos.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GIVEN_TEXT_MAX (SL_GIVEN_MAX * (8u + SL_BUNDLE_PATH_MAX + PEOS_PATH_MAX_PREFIX))

static sl_given_list_t g_given;

// A new file, then its name: whole after a power cut, the old or the new.
static int given_save(void) {
    char *text = (char *)malloc(GIVEN_TEXT_MAX);
    if (!text) return 0;
    size_t len = sl_given_format(&g_given, text, GIVEN_TEXT_MAX);
    int ok = len || g_given.n == 0u;
    (void)peos_mkdir(SL_GIVEN_DIR, sizeof(SL_GIVEN_DIR) - 1u);
    ok = ok && peos_write_file(SL_GIVEN_FILE ".new", sizeof(SL_GIVEN_FILE ".new") - 1u, text, len, PEOS_O_TRUNC) >= 0;
    ok = ok && rename(SL_GIVEN_FILE ".new", SL_GIVEN_FILE) == 0;
    free(text);
    if (!ok) printf("starlight: given: " SL_GIVEN_FILE " cannot be written\n");
    return ok;
}

void sl_given_load(int (*installed)(const char *bundle)) {
    g_given.n = 0u;
    char *text = (char *)malloc(GIVEN_TEXT_MAX);
    size_t len = 0u;
    if (text && peos_read_file(SL_GIVEN_FILE, sizeof(SL_GIVEN_FILE) - 1u, text, GIVEN_TEXT_MAX, &len) == 0)
        sl_given_parse(&g_given, text, len);
    free(text);
    uint32_t before = g_given.n;
    for (uint32_t i = 0u; i < g_given.n;) {
        if (installed(g_given.item[i].bundle)) {
            i++;
            continue;
        }
        char gone[SL_BUNDLE_PATH_MAX], path[PEOS_PATH_MAX_PREFIX];
        strcpy(gone, g_given.item[i].bundle);
        strcpy(path, g_given.item[i].grant.prefix);
        (void)sl_given_drop(&g_given, gone, path);
    }
    if (before) printf("starlight: given: %u folders, %u of apps no longer here\n", (unsigned)before, (unsigned)(before - g_given.n));
    if (g_given.n != before) (void)given_save();
}

uint32_t sl_given_for(const char *bundle, peos_path_grant_t *out, uint32_t max) {
    return sl_given_of(&g_given, bundle, out, max);
}

int sl_given_add(const char *bundle, const peos_path_grant_t *g) {
    int r = sl_given_put(&g_given, bundle, g);
    return r == 0 || (r > 0 && given_save());
}

int sl_given_remove(const char *bundle, const char *path) {
    return sl_given_drop(&g_given, bundle, path) && given_save();
}
