#pragma once

// Which app bundles open without asking (docs/release-1.0.0-plan.md, phase
// 21, hole A), and texts written by an app made safe to show. Pure C, no
// files read: the host tests check it (tests/host/test_bundle_path.c).

#include <stddef.h>

// The longest path of a bundle Starlight opens (its slot keeps no more).
#define SL_BUNDLE_PATH_MAX 160u

// The absolute path in, written one way only: no "//", "." or "..", no "/"
// at the end ("/apps/../documents/x.app/" is "/documents/x.app"). 0: not
// absolute, or it does not fit.
int sl_bundle_path_clean(const char *in, char *out, size_t cap);

// A clean path that is an app of the catalog by its place: NAME.app directly
// in /system/apps or /apps, nothing deeper. A link there is not one: the
// caller looks (peos_stat_ex).
int sl_bundle_path_in_catalog(const char *clean);

// A text an app chose (its name, its folder), for a line of Starlight's own:
// valid UTF-8, no control characters, no marks that turn the writing round
// or cannot be seen; runs of spaces become one.
void sl_plain_text(const char *in, char *out, size_t cap);
