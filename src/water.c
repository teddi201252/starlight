#include "water.h"

#define STEP (1.0f / 240.0f)
#define SPEED2 (190.0f * 190.0f)   // how fast a wave runs, squared: one swing from wall to wall is 0.9 s
#define DRAG 1.5f                  // calm after three or four seconds
#define THICK 45.0f                // the small ripples go first
#define PULL (15.0f * 15.0f)       // the level's spring, and its brake: a little past, then there
#define BRAKE 17.0f
#define HIGHEST 24.0f              // no wave higher than this
#define PUSH_UP 6.0f               // px/s of the surface for each px the level is moved
#define PUSH_SIDE 6.0f

static float absf(float a) {
    return a < 0.0f ? -a : a;
}

void sl_water_still(sl_water_t *w, float level) {
    for (int i = 0; i < SL_WATER_N; i++) w->h[i] = w->v[i] = 0.0f;
    w->level = w->target = level;
    w->level_v = w->left = 0.0f;
    w->ready = 1u;
    w->moving = 0u;
}

// As much water as before: only its shape changes.
static void even(float *a) {
    float m = 0.0f;
    for (int i = 0; i < SL_WATER_N; i++) m += a[i];
    m /= (float)SL_WATER_N;
    for (int i = 0; i < SL_WATER_N; i++) a[i] -= m;
}

void sl_water_to(sl_water_t *w, float level, float x) {
    if (!w->ready) {
        sl_water_still(w, level);
        return;
    }
    float d = level - w->target;
    if (d == 0.0f) return;
    w->target = level;
    if (d > 60.0f) d = 60.0f;
    if (d < -60.0f) d = -60.0f;
    for (int i = 0; i < SL_WATER_N; i++) {   // a bump by the hand, 18 px to each side
        float u = ((float)(i * SL_WATER_DX) - x) / 18.0f;
        w->v[i] += d * PUSH_UP / (1.0f + u * u * u * u);
    }
    even(w->v);
    w->moving = 1u;
}

void sl_water_side(sl_water_t *w, float px) {
    if (!w->ready || px == 0.0f) return;
    if (px > 40.0f) px = 40.0f;
    if (px < -40.0f) px = -40.0f;
    for (int i = 0; i < SL_WATER_N; i++)
        w->v[i] += px * PUSH_SIDE * ((float)(2 * i) / (float)(SL_WATER_N - 1) - 1.0f);
    w->moving = 1u;
}

void sl_water_bob(sl_water_t *w, float px) {
    if (!w->ready || px == 0.0f) return;
    if (px > 40.0f) px = 40.0f;
    if (px < -40.0f) px = -40.0f;
    for (int i = 0; i < SL_WATER_N; i++) {
        float u = (float)(2 * i) / (float)(SL_WATER_N - 1) - 1.0f;
        w->v[i] += px * 0.6f * PUSH_SIDE * (1.0f / 3.0f - u * u);
    }
    even(w->v);
    w->moving = 1u;
}

int sl_water_step(sl_water_t *w, float dt) {
    if (!w->moving) return 0;
    if (dt > 0.05f) dt = 0.05f;   // a frame that came late: slower, never a jump
    w->left += dt;
    const float k = SPEED2 / (float)(SL_WATER_DX * SL_WATER_DX), t = THICK / (float)(SL_WATER_DX * SL_WATER_DX);
    while (w->left >= STEP) {
        float a[SL_WATER_N];
        w->left -= STEP;
        for (int i = 0; i < SL_WATER_N; i++) {   // the walls send it back
            int l = i ? i - 1 : 0, r = i + 1 < SL_WATER_N ? i + 1 : i;
            a[i] = k * (w->h[l] + w->h[r] - 2.0f * w->h[i]) + t * (w->v[l] + w->v[r] - 2.0f * w->v[i]) - DRAG * w->v[i];
        }
        float top = 0.0f;
        for (int i = 0; i < SL_WATER_N; i++) {
            w->v[i] += a[i] * STEP;
            w->h[i] += w->v[i] * STEP;
            if (absf(w->h[i]) > top) top = absf(w->h[i]);
        }
        if (top > HIGHEST)
            for (int i = 0; i < SL_WATER_N; i++) {
                w->h[i] *= HIGHEST / top;
                w->v[i] *= 0.9f;
            }
        w->level_v += (PULL * (w->target - w->level) - BRAKE * w->level_v) * STEP;
        w->level += w->level_v * STEP;
    }
    even(w->h);
    float most = absf(w->target - w->level) + absf(w->level_v) * 0.05f;
    for (int i = 0; i < SL_WATER_N; i++) {
        float e = absf(w->h[i]) + absf(w->v[i]) * 0.05f;
        if (e > most) most = e;
    }
    if (most < 0.35f) sl_water_still(w, w->target);   // less than what is seen
    return w->moving;
}

float sl_water_at(const sl_water_t *w, float x) {
    float p = x / (float)SL_WATER_DX;
    if (p < 0.0f) p = 0.0f;
    int i = (int)p;
    if (i > SL_WATER_N - 2) i = SL_WATER_N - 2;
    float f = p - (float)i;
    if (f > 1.0f) f = 1.0f;
    float h = w->h[i] + (w->h[i + 1] - w->h[i]) * f;
    // little water makes little waves: none under the bottom
    if (w->level < 24.0f) h *= w->level > 0.0f ? w->level / 24.0f : 0.0f;
    return w->level + h;
}
