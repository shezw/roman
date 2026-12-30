/*
 * Roman — 4x5 RGBA Color Matrix Filter
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

static inline uint32_t matrix_component(float x, float limit) {
    if (!(x > 0.0f)) return 0u;
    if (x >= limit) return (uint32_t)limit;
    return (uint32_t)(x + 0.5f);
}

static inline float matrix_transfer(const float *m, float r, float g, float b, float a) {
    return m[0] * r + m[1] * g + m[2] * b + m[3] * a + m[4] * 255.0f;
}

void ROMAN_SCALAR_FN(matrix)(uint32_t *pixels, size_t count, float *m) {
    for (size_t i = 0; i < count; i++) {
        uint32_t v = pixels[i];
        float a = (float)(v >> 24);
        float f = a > 0.0f ? 255.0f / a : 0.0f;
        float r = (float)((v >> 16) & 255u) * f;
        float g = (float)((v >> 8) & 255u) * f;
        float b = (float)(v & 255u) * f;
        uint32_t alpha = matrix_component(matrix_transfer(&m[15], r, g, b, a), 255.0f);
        float cap = (float)alpha;
        float k = cap / 255.0f;
        uint32_t red   = matrix_component(matrix_transfer(&m[0],  r, g, b, a) * k, cap);
        uint32_t green = matrix_component(matrix_transfer(&m[5],  r, g, b, a) * k, cap);
        uint32_t blue  = matrix_component(matrix_transfer(&m[10], r, g, b, a) * k, cap);
        pixels[i] = (alpha << 24) | (red << 16) | (green << 8) | blue;
    }
}

#endif /* !ROMAN_LITE */
