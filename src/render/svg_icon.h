#ifndef SL_SVG_ICON_H
#define SL_SVG_ICON_H

#include <stdint.h>

// An app icon drawn from its SVG at size x size, premultiplied BGRA: the
// same pixels tools/slskin bakes ("appicon"), for the sizes only Artemis
// draws (56 and 112), so they are not in the skin. NULL when the file is
// missing or not an SVG. The caller frees it.
uint8_t *sl_svg_icon(const char *path, uint32_t size);

#endif
