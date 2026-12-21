#include "win_bar.h"

#include <string.h>

int sl_bar_layout_parse(const char *w, sl_bar_layout_t *out, const char **why) {
    sl_bar_layout_t t;
    memset(&t, 0, sizeof(t));
    const char *dummy;
    if (!why) why = &dummy;
    if (!w) {
        *why = "no layout";
        return 0;
    }
    uint8_t seen = 0u;
    int part = 0;
    const char *p = w;
    for (;;) {
        const char *end = p;
        while (*end && *end != ':') end++;
        if (part > 2) {
            *why = "not three parts LEFT:MIDDLE:RIGHT";
            return 0;
        }
        for (const char *q = p; q < end;) {
            const char *c = q;
            while (c < end && *c != ',') c++;
            size_t n = (size_t)(c - q);
            int it = n == 5 && !strncmp(q, "close", 5) ? SL_BAR_CLOSE
                     : n == 3 && !strncmp(q, "min", 3) ? SL_BAR_MIN
                     : n == 3 && !strncmp(q, "max", 3) ? SL_BAR_MAX
                     : n == 3 && !strncmp(q, "dot", 3) ? SL_BAR_DOT
                     : n == 5 && !strncmp(q, "title", 5) ? SL_BAR_TITLE
                                                         : -1;
            if (it < 0) {
                *why = "an item that is not close, min, max, dot or title";
                return 0;
            }
            if (seen & (1u << it)) {
                *why = "an item twice";
                return 0;
            }
            seen |= (uint8_t)(1u << it);
            if (part == 1) {
                if (it != SL_BAR_TITLE) {
                    *why = "only the title goes in the middle";
                    return 0;
                }
                t.title_mid = 1u;
            } else {
                int sd = part == 2;
                if (it == SL_BAR_TITLE && ((sd == 0 && c != end) || (sd == 1 && t.nside[1] != 0u))) {
                    *why = "the title must be last on the left, first on the right";
                    return 0;
                }
                t.side[sd][t.nside[sd]++] = (int8_t)it;
            }
            if (it <= SL_BAR_MAX) t.btn[t.nbtn++] = (int8_t)it;
            q = c < end ? c + 1 : c;
        }
        part++;
        if (!*end) break;
        p = end + 1;
    }
    if (part != 3) {
        *why = "not three parts LEFT:MIDDLE:RIGHT";
        return 0;
    }
    *out = t;
    return 1;
}

void sl_bar_layout_keys(sl_bar_layout_t *l, int buttons_right, int title_left, int accent_dot, const int8_t *order,
                        uint8_t nbtn) {
    memset(l, 0, sizeof(*l));
    if (nbtn > 3u) nbtn = 3u;
    for (uint8_t i = 0u; i < nbtn; i++) l->btn[l->nbtn++] = order[i];
    if (!buttons_right) {   // the buttons left from the edge, the dot right
        for (uint8_t i = 0u; i < nbtn; i++) l->side[0][l->nside[0]++] = order[i];
        if (title_left) l->side[0][l->nside[0]++] = SL_BAR_TITLE;
        if (accent_dot) l->side[1][l->nside[1]++] = SL_BAR_DOT;
    } else {                // the dot left, the buttons right, written left to right
        if (accent_dot) l->side[0][l->nside[0]++] = SL_BAR_DOT;
        if (title_left) l->side[0][l->nside[0]++] = SL_BAR_TITLE;
        for (uint8_t i = 0u; i < nbtn; i++) l->side[1][l->nside[1]++] = order[nbtn - 1u - i];
    }
    l->title_mid = !title_left;
}

static uint32_t item_w(const sl_bar_sizes_t *z, int it) { return it == SL_BAR_DOT ? 10u : z->btn; }

void sl_bar_place(const sl_bar_layout_t *l, const sl_bar_sizes_t *z, uint32_t w, sl_bar_place_t *b) {
    memset(b, 0, sizeof(*b));
    int32_t W = (int32_t)w;
    // the left side, from the left edge
    int32_t cur = -1, prev = -1;
    for (uint8_t i = 0u; i < l->nside[0]; i++) {
        int it = l->side[0][i];
        if (it == SL_BAR_TITLE) {
            b->title = 1u;
            b->tl = cur < 0 ? (int32_t)z->title_x : cur + 12;
            break;
        }
        int32_t start = it == SL_BAR_DOT ? (int32_t)z->pad_x : (int32_t)z->btn_x;
        int32_t gap = (prev >= 0 && prev <= SL_BAR_MAX && it <= SL_BAR_MAX) ? (int32_t)z->btn_gap : 12;
        b->x[it] = cur < 0 ? start : cur + gap;
        b->on[it] = 1u;
        cur = b->x[it] + (int32_t)item_w(z, it);
        prev = it;
    }
    int32_t left_end = cur < 0 ? (int32_t)z->title_x : cur + 12;
    // the right side, from the right edge inwards
    cur = -1;
    prev = -1;
    for (int i = (int)l->nside[1] - 1; i >= 0; i--) {
        int it = l->side[1][i];
        if (it == SL_BAR_TITLE) {
            b->title = 3u;
            b->tr = cur < 0 ? W - (int32_t)z->title_x : cur - 12;
            break;
        }
        int32_t start = it == SL_BAR_DOT ? (int32_t)z->pad_x : (int32_t)z->btn_x;
        int32_t gap = (prev >= 0 && prev <= SL_BAR_MAX && it <= SL_BAR_MAX) ? (int32_t)z->btn_gap : 12;
        int32_t r = cur < 0 ? W - start : cur - gap;
        b->x[it] = r - (int32_t)item_w(z, it);
        b->on[it] = 1u;
        cur = b->x[it];
        prev = it;
    }
    int32_t right_end = cur < 0 ? W - (int32_t)z->title_x : cur - 12;
    if (l->title_mid) {
        b->title = 2u;
        b->tl = left_end;
        b->tr = right_end;
    } else if (b->title == 1u) {
        b->tr = right_end;
    } else if (b->title == 3u) {
        b->tl = left_end;
    }
}
