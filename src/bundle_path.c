#include "bundle_path.h"

#include <stdint.h>
#include <string.h>

int sl_bundle_path_clean(const char *in, char *out, size_t cap) {
    if (!in || !out || cap < 2u || in[0] != '/') return 0;
    size_t n = 0u;   // out holds "/a/b" without a "/" at the end; "" is the root
    const char *p = in;
    while (*p) {
        while (*p == '/') p++;
        const char *s = p;
        while (*p && *p != '/') p++;
        size_t len = (size_t)(p - s);
        if (len == 0u || (len == 1u && s[0] == '.')) continue;
        if (len == 2u && s[0] == '.' && s[1] == '.') {
            while (n > 0u && out[n - 1u] != '/') n--;
            if (n > 0u) n--;
            continue;
        }
        if (n + 1u + len >= cap) return 0;
        out[n++] = '/';
        memcpy(out + n, s, len);
        n += len;
    }
    if (n == 0u) out[n++] = '/';
    out[n] = '\0';
    return 1;
}

int sl_bundle_path_in_catalog(const char *clean) {
    static const char *const dirs[2] = { "/system/apps/", "/apps/" };
    for (uint32_t i = 0u; clean && i < 2u; i++) {
        size_t d = strlen(dirs[i]);
        if (strncmp(clean, dirs[i], d) != 0) continue;
        const char *name = clean + d;
        size_t n = strlen(name);
        return n > 4u && !strchr(name, '/') && strcmp(name + n - 4u, ".app") == 0;
    }
    return 0;
}

// One character of UTF-8 at s: its length, 0 when it is not a valid one.
static uint32_t utf8_one(const unsigned char *s, uint32_t *cp) {
    uint32_t len, c = s[0];
    if (c < 0x80u) {
        *cp = c;
        return 1u;
    }
    if (c >= 0xC2u && c <= 0xDFu) { len = 2u; c &= 0x1Fu; }
    else if (c >= 0xE0u && c <= 0xEFu) { len = 3u; c &= 0x0Fu; }
    else if (c >= 0xF0u && c <= 0xF4u) { len = 4u; c &= 0x07u; }
    else return 0u;
    for (uint32_t i = 1u; i < len; i++) {
        if ((s[i] & 0xC0u) != 0x80u) return 0u;   // the end of the string too
        c = (c << 6) | (s[i] & 0x3Fu);
    }
    if ((len == 3u && c < 0x800u) || (len == 4u && c < 0x10000u) || c > 0x10FFFFu || (c >= 0xD800u && c <= 0xDFFFu)) return 0u;
    *cp = c;
    return len;
}

static int is_blank(uint32_t c) {
    return c <= 0x20u || c == 0xA0u || c == 0x1680u || (c >= 0x2000u && c <= 0x200Au) || c == 0x2028u || c == 0x2029u ||
           c == 0x202Fu || c == 0x205Fu || c == 0x3000u || c == 0x2800u;
}

// Nothing to see, or it changes how what is near it is written.
static int is_hidden(uint32_t c) {
    return (c >= 0x7Fu && c < 0xA0u) || c == 0xADu || c == 0x34Fu || c == 0x61Cu || c == 0x115Fu || c == 0x1160u ||
           (c >= 0x180Bu && c <= 0x180Eu) || (c >= 0x200Bu && c <= 0x200Fu) || (c >= 0x202Au && c <= 0x202Eu) ||
           (c >= 0x2060u && c <= 0x206Fu) || c == 0x3164u || (c >= 0xFE00u && c <= 0xFE0Fu) || c == 0xFEFFu ||
           c == 0xFFA0u || (c >= 0xFFF0u && c <= 0xFFFBu) || (c >= 0xE0000u && c <= 0xE0FFFu);
}

void sl_plain_text(const char *in, char *out, size_t cap) {
    if (!out || cap == 0u) return;
    size_t n = 0u;
    int space = 0;
    const unsigned char *s = (const unsigned char *)(in ? in : "");
    while (*s) {
        uint32_t cp = 0u, len = utf8_one(s, &cp);
        const char *put = (const char *)s;
        if (len == 0u) {
            put = "?";
            s++;
            len = 1u;
        } else {
            s += len;
            if (is_blank(cp)) {
                space = n > 0u;
                continue;
            }
            if (is_hidden(cp)) continue;
        }
        if (n + (space ? 1u : 0u) + len >= cap) break;
        if (space) out[n++] = ' ';
        space = 0;
        memcpy(out + n, put, len);
        n += len;
    }
    out[n] = '\0';
}
