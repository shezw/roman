/*
 * Roman — Inverse Homography Perspective Row Sampling
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

static inline uint32_t projected_pair(uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                                      uint32_t wa, uint32_t wb, uint32_t wc, uint32_t wd) {
    const uint32_t mask = 0x00ff00ffu;
    uint32_t sum = (a & mask) * wa + (b & mask) * wb + (c & mask) * wc + (d & mask) * wd;
    return ((sum + 0x00800080u) >> 8) & mask;
}

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif
void ROMAN_SCALAR_FN(project_row)(uint32_t *row, int32_t count, uint32_t *source,
                                  int32_t width, int32_t height, size_t pitch,
                                  double *inverse, int32_t x, int32_t y) {
    double cy = (double)y + 0.5;
    double cx0 = (double)x + 0.5;
    float un0 = (float)(inverse[0] * cx0 + inverse[1] * cy + inverse[2]);
    float vn0 = (float)(inverse[3] * cx0 + inverse[4] * cy + inverse[5]);
    float w0  = (float)(inverse[6] * cx0 + inverse[7] * cy + inverse[8]);
    float du = (float)inverse[0];
    float dv = (float)inverse[3];
    float dw = (float)inverse[6];
    float max_u = (float)width * 256.0f + 256.0f;
    float max_v = (float)height * 256.0f + 256.0f;
    for (int32_t i = 0; i < count; i++) {
        float fi = (float)i;
        float w = w0 + fi * dw;
        if (!(w > 0.0f)) {
            row[i] = 0u;
            continue;
        }
        float un = un0 + fi * du;
        float vn = vn0 + fi * dv;
        float scale = 256.0f / w;
        float u = un * scale + 128.0f;
        float v = vn * scale + 128.0f;
        if (!(u >= 0.0f && v >= 0.0f && u < max_u && v < max_v)) {
            row[i] = 0u;
            continue;
        }
        uint32_t ix = (uint32_t)(u + 0.5f);
        uint32_t iy = (uint32_t)(v + 0.5f);
        int32_t l = (int32_t)(ix >> 8) - 1;
        int32_t t = (int32_t)(iy >> 8) - 1;
        if (l >= width || t >= height) {
            row[i] = 0u;
            continue;
        }
        uint32_t fx = ix & 255u;
        uint32_t fy = iy & 255u;
        uint32_t wa = ((256u - fx) * (256u - fy)) >> 8;
        uint32_t wb = (fx * (256u - fy)) >> 8;
        uint32_t wc = ((256u - fx) * fy) >> 8;
        uint32_t wd = 256u - wa - wb - wc;
        uint32_t a = 0u, b = 0u, c = 0u, d = 0u;
        if (l >= 0 && l + 1 < width && t >= 0 && t + 1 < height) {
            size_t p = (size_t)t * pitch + (size_t)l;
            size_t q = p + pitch;
            a = source[p]; b = source[p + 1u];
            c = source[q]; d = source[q + 1u];
        } else {
            if (t >= 0) {
                size_t p = (size_t)t * pitch;
                if (l >= 0) a = source[p + (size_t)l];
                if (l + 1 < width) b = source[p + (size_t)(l + 1)];
            }
            if (t + 1 < height) {
                size_t q = (size_t)(t + 1) * pitch;
                if (l >= 0) c = source[q + (size_t)l];
                if (l + 1 < width) d = source[q + (size_t)(l + 1)];
            }
        }
        row[i] = projected_pair(a, b, c, d, wa, wb, wc, wd) |
                 (projected_pair(a >> 8, b >> 8, c >> 8, d >> 8, wa, wb, wc, wd) << 8);
    }
}

#endif /* !ROMAN_LITE */
