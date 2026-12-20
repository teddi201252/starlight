#pragma once

// The letters a font's atlas lacks, drawn from its font file when they come
// (docs/skin-colors-plan.md, phase 12): Latin Extended, Greek, Cyrillic,
// CJK... The atlases keep Latin-1 and a few symbols; a face's file, then
// PeOS's own fonts (/starlight/fonts), give the rest. Glyphs are kept in a
// cache, the ones no file has too: text with only atlas letters costs
// nothing more.

#include <stddef.h>
#include <stdint.h>

#include "render/skin.h"

// Where the fonts come from: the system's recipe (files relative to
// /starlight/skin), the theme's (relative to its folder) and Settings' face
// for the ui roles ("system:NAME", or NULL). Read again at each change;
// what the cache holds of the old files goes.
void sl_glyphs_faces(const char *system_recipe, const char *theme_recipe, const char *theme_dir,
                     const char *ui_face);

// The skin the atlases are in (Starlight's main one; the theme's lies over it).
void sl_glyphs_init(const sl_skin_t *skin);

// A file name "system:NAME" -> its path in PeOS (/starlight/fonts, then the
// skin's fonts): 0, or -1 when the name is not a plain one.
int sl_glyphs_system_path(const char *name, char *out, size_t cap);
