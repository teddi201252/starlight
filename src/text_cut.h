#pragma once

// Texts cut to a width with an ellipsis, a whole character at a time.

#include "render/blit.h"

#include <stddef.h>
#include <stdint.h>

// The start of the character before byte n of s.
size_t sl_text_back(const char *s, size_t n);
void sl_text_cut_end(const slsk_font_t *f, char *s, size_t cap, uint32_t w);
// A path: the middle goes, its start (which disk, which folder) and its end
// (the folder itself) stay.
void sl_text_cut_middle(const slsk_font_t *f, char *s, size_t cap, uint32_t w);
