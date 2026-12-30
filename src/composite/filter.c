/*
 * Roman — Separable Box/Gaussian Filters & Clamped Backdrop Halo
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

static void roman_filter_axis(uint8_t *dst, const uint8_t *src, size_t rows, size_t length,
                              size_t pitch, size_t step, size_t channels, size_t radius,
                              const uint32_t *weights) {
    if (channels == 4u) {
        if (weights == NULL) {
            uint64_t inv = ((1ull << 32) + (uint64_t)(2u * radius)) / (uint64_t)(2u * radius + 1u);
            for (size_t row = 0; row < rows; row++) {
                size_t base = row * pitch;
                uint32_t s0 = (uint32_t)radius, s1 = s0, s2 = s0, s3 = s0;
                for (size_t i = 0; i < radius && i < length; i++) {
                    size_t p = base + i * step;
                    s0 += src[p]; s1 += src[p + 1]; s2 += src[p + 2]; s3 += src[p + 3];
                }
                for (size_t i = 0; i < length; i++) {
                    if (radius < length - i) {
                        size_t p = base + (i + radius) * step;
                        s0 += src[p]; s1 += src[p + 1]; s2 += src[p + 2]; s3 += src[p + 3];
                    }
                    size_t o = base + i * step;
                    dst[o]     = (uint8_t)(((uint64_t)s0 * inv) >> 32);
                    dst[o + 1] = (uint8_t)(((uint64_t)s1 * inv) >> 32);
                    dst[o + 2] = (uint8_t)(((uint64_t)s2 * inv) >> 32);
                    dst[o + 3] = (uint8_t)(((uint64_t)s3 * inv) >> 32);
                    if (i >= radius) {
                        size_t p = base + (i - radius) * step;
                        s0 -= src[p]; s1 -= src[p + 1]; s2 -= src[p + 2]; s3 -= src[p + 3];
                    }
                }
            }
            return;
        }
        for (size_t row = 0; row < rows; row++) {
            size_t base = row * pitch;
            for (size_t i = 0; i < length; i++) {
                size_t first = i > radius ? i - radius : 0u;
                size_t end = radius < length - i ? i + radius + 1u : length;
                uint32_t s0 = 32768u, s1 = 32768u, s2 = 32768u, s3 = 32768u;
                for (size_t j = first; j < end; j++) {
                    uint32_t w = weights[j + radius - i];
                    size_t p = base + j * step;
                    s0 += (uint32_t)src[p] * w;
                    s1 += (uint32_t)src[p + 1] * w;
                    s2 += (uint32_t)src[p + 2] * w;
                    s3 += (uint32_t)src[p + 3] * w;
                }
                size_t o = base + i * step;
                dst[o]     = (uint8_t)(s0 >> 16);
                dst[o + 1] = (uint8_t)(s1 >> 16);
                dst[o + 2] = (uint8_t)(s2 >> 16);
                dst[o + 3] = (uint8_t)(s3 >> 16);
            }
        }
        return;
    }
    if (weights == NULL) {
        uint64_t inv = ((1ull << 32) + (uint64_t)(2u * radius)) / (uint64_t)(2u * radius + 1u);
        for (size_t row = 0; row < rows; row++) {
            size_t base = row * pitch;
            uint32_t sum = (uint32_t)radius;
            for (size_t i = 0; i < radius && i < length; i++) sum += src[base + i * step];
            for (size_t i = 0; i < length; i++) {
                if (radius < length - i) sum += src[base + (i + radius) * step];
                dst[base + i * step] = (uint8_t)(((uint64_t)sum * inv) >> 32);
                if (i >= radius) sum -= src[base + (i - radius) * step];
            }
        }
        return;
    }
    for (size_t row = 0; row < rows; row++) {
        size_t base = row * pitch;
        for (size_t i = 0; i < length; i++) {
            size_t first = i > radius ? i - radius : 0u;
            size_t end = radius < length - i ? i + radius + 1u : length;
            uint32_t sum = 32768u;
            for (size_t j = first; j < end; j++) {
                sum += (uint32_t)src[base + j * step] * weights[j + radius - i];
            }
            dst[base + i * step] = (uint8_t)(sum >> 16);
        }
    }
}

bool ROMAN_SCALAR_FN(filter)(uint8_t *pixels, uint8_t *scratch, size_t w, size_t h,
                             size_t channels, size_t radius, uint32_t *weights) {
    if (pixels == NULL || scratch == NULL || pixels == scratch || w == 0u || h == 0u ||
        (channels != 1u && channels != 4u) || radius > 1024u) return false;
    size_t pitch = w * channels;
    if (pitch / channels != w || (pitch * h) / pitch != h) return false;
    if (weights != NULL) {
        uint32_t left = 65536u;
        for (size_t i = 0; i <= 2u * radius; i++) {
            if (weights[i] > left) return false;
            left -= weights[i];
        }
        if (left != 0u) return false;
    }
    roman_filter_axis(scratch, pixels, h, w, pitch, channels, channels, radius, weights);
    roman_filter_axis(pixels, scratch, w, h, channels, pitch, channels, radius, weights);
    return true;
}

static void roman_filter_axis_clamp(uint8_t *dst, const uint8_t *src, size_t rows, size_t length,
                                    size_t pitch, size_t step, size_t channels, size_t radius) {
    uint64_t inv = ((1ull << 32) + (uint64_t)(2u * radius)) / (uint64_t)(2u * radius + 1u);
    size_t last = length - 1u;
    if (channels == 4u) {
        for (size_t row = 0; row < rows; row++) {
            size_t base = row * pitch;
            size_t p0 = base, pn = base + last * step;
            uint32_t w0 = (uint32_t)(radius + 1u);
            uint32_t s0 = (uint32_t)radius + (uint32_t)src[p0] * w0;
            uint32_t s1 = (uint32_t)radius + (uint32_t)src[p0 + 1] * w0;
            uint32_t s2 = (uint32_t)radius + (uint32_t)src[p0 + 2] * w0;
            uint32_t s3 = (uint32_t)radius + (uint32_t)src[p0 + 3] * w0;
            for (size_t k = 1; k <= radius; k++) {
                size_t p = k <= last ? base + k * step : pn;
                s0 += src[p]; s1 += src[p + 1]; s2 += src[p + 2]; s3 += src[p + 3];
            }
            if (length > 2u * radius + 1u) {
                size_t mid_e = last - radius;
                uint32_t a0 = src[p0], a1 = src[p0 + 1], a2 = src[p0 + 2], a3 = src[p0 + 3];
                uint32_t b0 = src[pn], b1 = src[pn + 1], b2 = src[pn + 2], b3 = src[pn + 3];
                for (size_t i = 0; i < radius; i++) {
                    size_t o = base + i * step;
                    dst[o]     = (uint8_t)(((uint64_t)s0 * inv) >> 32);
                    dst[o + 1] = (uint8_t)(((uint64_t)s1 * inv) >> 32);
                    dst[o + 2] = (uint8_t)(((uint64_t)s2 * inv) >> 32);
                    dst[o + 3] = (uint8_t)(((uint64_t)s3 * inv) >> 32);
                    size_t add_p = base + (i + radius + 1u) * step;
                    s0 = s0 + src[add_p]     - a0;
                    s1 = s1 + src[add_p + 1] - a1;
                    s2 = s2 + src[add_p + 2] - a2;
                    s3 = s3 + src[add_p + 3] - a3;
                }
                for (size_t i = radius; i < mid_e; i++) {
                    size_t o = base + i * step;
                    dst[o]     = (uint8_t)(((uint64_t)s0 * inv) >> 32);
                    dst[o + 1] = (uint8_t)(((uint64_t)s1 * inv) >> 32);
                    dst[o + 2] = (uint8_t)(((uint64_t)s2 * inv) >> 32);
                    dst[o + 3] = (uint8_t)(((uint64_t)s3 * inv) >> 32);
                    size_t add_p = base + (i + radius + 1u) * step;
                    size_t sub_p = base + (i - radius) * step;
                    s0 = s0 + src[add_p]     - src[sub_p];
                    s1 = s1 + src[add_p + 1] - src[sub_p + 1];
                    s2 = s2 + src[add_p + 2] - src[sub_p + 2];
                    s3 = s3 + src[add_p + 3] - src[sub_p + 3];
                }
                for (size_t i = mid_e; i < length; i++) {
                    size_t o = base + i * step;
                    dst[o]     = (uint8_t)(((uint64_t)s0 * inv) >> 32);
                    dst[o + 1] = (uint8_t)(((uint64_t)s1 * inv) >> 32);
                    dst[o + 2] = (uint8_t)(((uint64_t)s2 * inv) >> 32);
                    dst[o + 3] = (uint8_t)(((uint64_t)s3 * inv) >> 32);
                    size_t sub_p = base + (i - radius) * step;
                    s0 = s0 + b0 - src[sub_p];
                    s1 = s1 + b1 - src[sub_p + 1];
                    s2 = s2 + b2 - src[sub_p + 2];
                    s3 = s3 + b3 - src[sub_p + 3];
                }
            } else {
                for (size_t i = 0; i < length; i++) {
                    size_t o = base + i * step;
                    dst[o]     = (uint8_t)(((uint64_t)s0 * inv) >> 32);
                    dst[o + 1] = (uint8_t)(((uint64_t)s1 * inv) >> 32);
                    dst[o + 2] = (uint8_t)(((uint64_t)s2 * inv) >> 32);
                    dst[o + 3] = (uint8_t)(((uint64_t)s3 * inv) >> 32);
                    size_t add_p = (i + radius + 1u <= last) ? base + (i + radius + 1u) * step : pn;
                    size_t sub_p = (i >= radius) ? base + (i - radius) * step : p0;
                    s0 = s0 + src[add_p]     - src[sub_p];
                    s1 = s1 + src[add_p + 1] - src[sub_p + 1];
                    s2 = s2 + src[add_p + 2] - src[sub_p + 2];
                    s3 = s3 + src[add_p + 3] - src[sub_p + 3];
                }
            }
        }
        return;
    }
    for (size_t row = 0; row < rows; row++) {
        size_t base = row * pitch;
        size_t p0 = base, pn = base + last * step;
        uint32_t sum = (uint32_t)radius + (uint32_t)src[p0] * (uint32_t)(radius + 1u);
        for (size_t k = 1; k <= radius; k++) {
            sum += src[k <= last ? base + k * step : pn];
        }
        for (size_t i = 0; i < length; i++) {
            dst[base + i * step] = (uint8_t)(((uint64_t)sum * inv) >> 32);
            size_t add_p = (i + radius + 1u <= last) ? base + (i + radius + 1u) * step : pn;
            size_t sub_p = (i >= radius) ? base + (i - radius) * step : p0;
            sum = sum + src[add_p] - src[sub_p];
        }
    }
}

bool ROMAN_SCALAR_FN(filter_clamp)(uint8_t *pixels, uint8_t *scratch, size_t w, size_t h,
                                   size_t channels, size_t radius) {
    if (pixels == NULL || scratch == NULL || pixels == scratch || w == 0u || h == 0u ||
        (channels != 1u && channels != 4u) || radius > 1024u) return false;
    size_t pitch = w * channels;
    if (pitch / channels != w || (pitch * h) / pitch != h) return false;
    if (radius == 0u) return true;
    roman_filter_axis_clamp(scratch, pixels, h, w, pitch, channels, channels, radius);
    roman_filter_axis_clamp(pixels, scratch, w, h, channels, pitch, channels, radius);
    return true;
}

void roman_halo(uint32_t *dst, int32_t w, int32_t h, uint32_t *src,
                int32_t sw, int32_t sh, int32_t x, int32_t y) {
    if (sw <= 0 || sh <= 0 || w <= 0 || h <= 0) return;
    int32_t left_n = x < 0 ? (-x < w ? -x : w) : 0;
    int32_t mid_end = sw - x;
    if (mid_end < left_n) mid_end = left_n;
    if (mid_end > w) mid_end = w;
    for (int32_t j = 0; j < h; j++) {
        int32_t v = y + j < 0 ? 0 : (y + j >= sh ? sh - 1 : y + j);
        const uint32_t *srow = &src[(size_t)v * (size_t)sw];
        uint32_t *drow = &dst[(size_t)j * (size_t)w];
        if (left_n > 0) {
            uint32_t p0 = srow[0];
            for (int32_t i = 0; i < left_n; i++) drow[i] = p0;
        }
        if (mid_end > left_n) {
            int32_t sx = x + left_n;
            int32_t n = mid_end - left_n;
            for (int32_t i = 0; i < n; i++) drow[left_n + i] = srow[sx + i];
        }
        if (mid_end < w) {
            uint32_t pn = srow[sw - 1];
            for (int32_t i = mid_end; i < w; i++) drow[i] = pn;
        }
    }
}

#endif /* !ROMAN_LITE */
