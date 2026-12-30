#pragma once

// The folders (and files) the user gave an app in Starlight's window
// (docs/release-1.0.0-plan.md, phase 21, question 16): remembered by the
// app's bundle in SL_GIVEN_FILE, a private place no app's grant reaches
// unless it names it (peos/path_rules.h). Only for the apps of the catalog.

#include "bundle_path.h"
#include "peos/path_scope_abi.h"

#include <stddef.h>
#include <stdint.h>

#define SL_GIVEN_DIR "/starlight/config/grants"
#define SL_GIVEN_FILE SL_GIVEN_DIR "/given.cfg"
#define SL_GIVEN_MAX 256u

typedef struct {
    char bundle[SL_BUNDLE_PATH_MAX];
    peos_path_grant_t grant;
} sl_given_t;

typedef struct {
    sl_given_t item[SL_GIVEN_MAX];
    uint32_t n;
} sl_given_list_t;

// ---- the list and its text (given_list.c: pure, tests/host/test_given.c)
//
// A line each: "r" or "rw", the bundle, the folder, a tab between them. A
// line that is not one, or that gives what cannot be given (peos_path_give),
// is left out: the file may have been changed from outside.
void sl_given_parse(sl_given_list_t *l, const char *text, size_t len);
size_t sl_given_format(const sl_given_list_t *l, char *out, size_t cap);   // its length, 0: it does not fit
// One more: what the app has already is not said twice, and one it had
// inside the new one goes. 1: the list changed, 0: nothing new, -1: no.
int sl_given_put(sl_given_list_t *l, const char *bundle, const peos_path_grant_t *g);
int sl_given_drop(sl_given_list_t *l, const char *bundle, const char *path);   // 1: it was there
uint32_t sl_given_of(const sl_given_list_t *l, const char *bundle, peos_path_grant_t *out, uint32_t max);   // how many it has

// ---- the file (given.c)
void sl_given_load(int (*installed)(const char *bundle));   // the lines of an app no longer there go
uint32_t sl_given_for(const char *bundle, peos_path_grant_t *out, uint32_t max);
int sl_given_add(const char *bundle, const peos_path_grant_t *g);      // 0: not kept (the disk)
int sl_given_remove(const char *bundle, const char *path);
