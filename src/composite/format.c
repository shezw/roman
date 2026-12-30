/*
 * Roman — Row-Level Pixel Format Conversions (RGB565 + Bayer Dithering, RGBA8888)
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

/* Convert premultiplied ARGB32 row to RGB565 (optional 4x4 Bayer dithering & byte-swap). */
void ROMAN_SCALAR_FN(argb_to_rgb565)(uint16_t *dst, const uint32_t *src, int32_t count,
                                     int32_t x, int32_t y, bool swap_bytes, bool dither) {
    if (count <= 0 || dst == NULL || src == NULL) return;
    if (!dither) {
        if (!swap_bytes) {
            for (int32_t i = 0; i < count; i++) {
                uint32_t p = src[i];
                dst[i] = (uint16_t)((((p >> 19) & 31u) << 11) | (((p >> 10) & 63u) << 5) | ((p >> 3) & 31u));
            }
        } else {
            for (int32_t i = 0; i < count; i++) {
                uint32_t p = src[i];
                uint16_t v = (uint16_t)((((p >> 19) & 31u) << 11) | (((p >> 10) & 63u) << 5) | ((p >> 3) & 31u));
                dst[i] = (uint16_t)((v << 8) | (v >> 8));
            }
        }
        return;
    }
    if (!swap_bytes) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t p = src[i];
            uint32_t t = roman_bayer4(x + i, y);
            uint32_t d5 = t >> 1;
            uint32_t d6 = t >> 2;
            uint32_t r0 = ((p >> 16) & 255u) + d5;
            uint32_t g0 = ((p >> 8) & 255u) + d6;
            uint32_t b0 = (p & 255u) + d5;
            uint32_t r = (r0 > 255u ? 255u : r0) >> 3;
            uint32_t g = (g0 > 255u ? 255u : g0) >> 2;
            uint32_t b = (b0 > 255u ? 255u : b0) >> 3;
            dst[i] = (uint16_t)((r << 11) | (g << 5) | b);
        }
    } else {
        for (int32_t i = 0; i < count; i++) {
            uint32_t p = src[i];
            uint32_t t = roman_bayer4(x + i, y);
            uint32_t d5 = t >> 1;
            uint32_t d6 = t >> 2;
            uint32_t r0 = ((p >> 16) & 255u) + d5;
            uint32_t g0 = ((p >> 8) & 255u) + d6;
            uint32_t b0 = (p & 255u) + d5;
            uint32_t r = (r0 > 255u ? 255u : r0) >> 3;
            uint32_t g = (g0 > 255u ? 255u : g0) >> 2;
            uint32_t b = (b0 > 255u ? 255u : b0) >> 3;
            uint16_t v = (uint16_t)((r << 11) | (g << 5) | b);
            dst[i] = (uint16_t)((v << 8) | (v >> 8));
        }
    }
}

/* Expand RGB565 row to opaque ARGB32 (0xFFRRGGBB) with exact bit replication. */
void ROMAN_SCALAR_FN(rgb565_to_argb)(uint32_t *dst, const uint16_t *src, int32_t count, bool swap_bytes) {
    if (count <= 0 || dst == NULL || src == NULL) return;
    if (!swap_bytes) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t v = (uint32_t)src[i];
            uint32_t r5 = (v >> 11) & 31u;
            uint32_t g6 = (v >> 5) & 63u;
            uint32_t b5 = v & 31u;
            uint32_t r = (r5 << 3) | (r5 >> 2);
            uint32_t g = (g6 << 2) | (g6 >> 4);
            uint32_t b = (b5 << 3) | (b5 >> 2);
            dst[i] = 0xff000000u | (r << 16) | (g << 8) | b;
        }
    } else {
        for (int32_t i = 0; i < count; i++) {
            uint16_t raw = src[i];
            uint32_t v = (uint32_t)(uint16_t)((raw << 8) | (raw >> 8));
            uint32_t r5 = (v >> 11) & 31u;
            uint32_t g6 = (v >> 5) & 63u;
            uint32_t b5 = v & 31u;
            uint32_t r = (r5 << 3) | (r5 >> 2);
            uint32_t g = (g6 << 2) | (g6 >> 4);
            uint32_t b = (b5 << 3) | (b5 >> 2);
            dst[i] = 0xff000000u | (r << 16) | (g << 8) | b;
        }
    }
}

/* Convert native premultiplied ARGB32 row to byte-order [R, G, B, A]. */
void ROMAN_SCALAR_FN(argb_to_rgba8888)(uint8_t *dst, const uint32_t *src, int32_t count, bool unpremultiply) {
    if (count <= 0 || dst == NULL || src == NULL) return;
    if (!unpremultiply) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t p = src[i];
            size_t o = (size_t)i * 4u;
            dst[o]     = (uint8_t)((p >> 16) & 255u);
            dst[o + 1] = (uint8_t)((p >> 8) & 255u);
            dst[o + 2] = (uint8_t)(p & 255u);
            dst[o + 3] = (uint8_t)(p >> 24);
        }
        return;
    }
    for (int32_t i = 0; i < count; i++) {
        uint32_t p = src[i];
        uint32_t a = p >> 24;
        size_t o = (size_t)i * 4u;
        if (a == 0u) {
            dst[o] = 0; dst[o + 1] = 0; dst[o + 2] = 0; dst[o + 3] = 0;
        } else if (a == 255u) {
            dst[o]     = (uint8_t)((p >> 16) & 255u);
            dst[o + 1] = (uint8_t)((p >> 8) & 255u);
            dst[o + 2] = (uint8_t)(p & 255u);
            dst[o + 3] = 255;
        } else {
            uint32_t half = a >> 1;
            uint32_t r = (((p >> 16) & 255u) * 255u + half) / a;
            uint32_t g = (((p >> 8) & 255u) * 255u + half) / a;
            uint32_t b = ((p & 255u) * 255u + half) / a;
            dst[o]     = (uint8_t)(r > 255u ? 255u : r);
            dst[o + 1] = (uint8_t)(g > 255u ? 255u : g);
            dst[o + 2] = (uint8_t)(b > 255u ? 255u : b);
            dst[o + 3] = (uint8_t)a;
        }
    }
}
