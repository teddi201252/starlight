#include "text_cut.h"

#include <stdio.h>
#include <string.h>

size_t sl_text_back(const char *s, size_t n) {
    while (n > 0u && ((unsigned char)s[--n] & 0xC0u) == 0x80u) {}
    return n;
}

void sl_text_cut_end(const slsk_font_t *f, char *s, size_t cap, uint32_t w) {
    if (sl_text_width(f, s) <= w) return;
    size_t n = strlen(s);
    if (n + 4u > cap) n = cap - 4u;
    do {
        n = sl_text_back(s, n);
        memcpy(s + n, "\xE2\x80\xA6", 4u);
    } while (n > 0u && sl_text_width(f, s) > w);
}

void sl_text_cut_middle(const slsk_font_t *f, char *s, size_t cap, uint32_t w) {
    if (sl_text_width(f, s) <= w) return;
    char out[300];
    size_t len = strlen(s), a = sl_text_back(s, len / 2u + 1u), b = a;   // kept: before a, from b on
    do {
        if (a > (len - b) / 2u) a = sl_text_back(s, a);
        else if (b < len) {
            b++;
            while (b < len && ((unsigned char)s[b] & 0xC0u) == 0x80u) b++;
        }
        snprintf(out, sizeof(out), "%.*s\xE2\x80\xA6%s", (int)a, s, s + b);
    } while ((a > 0u || b < len) && sl_text_width(f, out) > w);
    snprintf(s, cap, "%s", out);
}
