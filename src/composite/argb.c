/*
 * Roman — Associated ARGB32 Pixel & Span Primitives
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

/* One source-over operation per pixel, including pixels crossed by several edges. */
void ROMAN_SCALAR_FN(span)(uint32_t *row, int32_t begin, int32_t end, uint32_t src, int32_t samples) {
    if (samples <= 0 || begin >= end) return;
    if (samples < 256) {
        uint32_t coverage = (uint32_t)((samples * 255 + 128) >> 8);
        src = roman_scale(src, coverage);
    }
    if (src == 0u) return;
    uint32_t inverse = 255u - (src >> 24);
    if (inverse == 0u) {
        int32_t x = begin;
        for (; x + 4 <= end; x += 4) {
            row[x]     = src;
            row[x + 1] = src;
            row[x + 2] = src;
            row[x + 3] = src;
        }
        for (; x < end; x++) row[x] = src;
    } else {
        for (int32_t x = begin; x < end; x++) {
            row[x] = src + roman_scale(row[x], inverse);
        }
    }
}

/* Premultiplied rows, distinct source and destination. No color conversion. */
void ROMAN_SCALAR_FN(over_row)(uint32_t *dst, const uint32_t *src, int32_t count, uint32_t opacity) {
    if (opacity == 0u) return;
    for (int32_t x = 0; x < count; x++) {
        uint32_t p = src[x];
        if (p == 0u) continue;
        if (opacity < 255u) p = roman_scale(p, opacity);
        uint32_t inv = 255u - (p >> 24);
        dst[x] = inv == 0u ? p : p + roman_scale(dst[x], inv);
    }
}

/* Two horizontal 7-bit phases, then one vertical interpolation. Round only
 * after both axes so premultiplied channels stay bounded by interpolated alpha. */
static inline uint32_t roman_lerp_pair(uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                                       uint32_t fx, uint32_t fy) {
    const uint32_t m = 0x00ff00ffu;
    uint32_t top = (a & m) * (128u - fx) + (b & m) * fx;
    uint32_t bottom = (c & m) * (128u - fx) + (d & m) * fx;
    uint32_t lo = (top & 65535u) * (128u - fy) + (bottom & 65535u) * fy;
    uint32_t hi = (top >> 16) * (128u - fy) + (bottom >> 16) * fy;
    return (lo >> 14) | ((hi >> 14) << 16);
}

ROMAN_INTERNAL uint32_t roman_bilinear(uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                                       uint32_t fx, uint32_t fy) {
    return roman_lerp_pair(a, b, c, d, fx, fy) |
           (roman_lerp_pair(a >> 8, b >> 8, c >> 8, d >> 8, fx, fy) << 8);
}

/* Multiply associated channels by mask alpha, including destination alpha. */
void ROMAN_SCALAR_FN(mask_row)(uint32_t *row, uint32_t *mask, int32_t count) {
    for (int32_t i = 0; i < count; i++) {
        uint32_t m = mask[i] >> 24;
        if (m == 255u) continue;
        row[i] = m == 0u ? 0u : roman_scale(row[i], m);
    }
}

/* A8 glyph coverage can target either a color surface or another mask. */
void ROMAN_SCALAR_FN(ink_row)(uint32_t *dst, uint8_t *alpha, uint8_t *mask, int32_t count, uint32_t argb) {
    uint32_t ink = roman_premultiply(argb);
    uint32_t ia = ink >> 24;
    if (ia == 0u) return;
    if (dst != NULL) {
        const uint32_t pm = 0x00ff00ffu;
        const uint32_t round = 0x00800080u;
        uint32_t ink_lo = ink & pm;
        uint32_t ink_hi = (ink >> 8) & pm;
        if (ia < 255u) {
            for (int32_t i = 0; i < count; i++) {
                uint32_t m = (uint32_t)mask[i];
                if (m == 0u) continue;
                uint32_t v_lo = ink_lo * m + round;
                uint32_t v_hi = ink_hi * m + round;
                uint32_t s_lo = ((v_lo + ((v_lo >> 8) & pm)) >> 8) & pm;
                uint32_t s_hi = ((v_hi + ((v_hi >> 8) & pm)) >> 8) & pm;
                uint32_t inv = 255u - (s_hi >> 16);
                uint32_t d = dst[i];
                uint32_t d_lo = (d & pm) * inv + round;
                uint32_t d_hi = ((d >> 8) & pm) * inv + round;
                uint32_t r_lo = s_lo + (((d_lo + ((d_lo >> 8) & pm)) >> 8) & pm);
                uint32_t r_hi = s_hi + (((d_hi + ((d_hi >> 8) & pm)) >> 8) & pm);
                dst[i] = r_lo | (r_hi << 8);
            }
            return;
        }
        for (int32_t i = 0; i < count; i++) {
            uint32_t m = (uint32_t)mask[i];
            if (m == 0u) continue;
            if (m == 255u) { dst[i] = ink; continue; }
            uint32_t v_lo = ink_lo * m + round;
            uint32_t v_hi = ink_hi * m + round;
            uint32_t s_lo = ((v_lo + ((v_lo >> 8) & pm)) >> 8) & pm;
            uint32_t s_hi = ((v_hi + ((v_hi >> 8) & pm)) >> 8) & pm;
            uint32_t inv = 255u - m;
            uint32_t d = dst[i];
            uint32_t d_lo = (d & pm) * inv + round;
            uint32_t d_hi = ((d >> 8) & pm) * inv + round;
            uint32_t r_lo = s_lo + (((d_lo + ((d_lo >> 8) & pm)) >> 8) & pm);
            uint32_t r_hi = s_hi + (((d_hi + ((d_hi >> 8) & pm)) >> 8) & pm);
            dst[i] = r_lo | (r_hi << 8);
        }
    } else if (alpha != NULL) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t m = (uint32_t)mask[i];
            if (m == 0u) continue;
            uint32_t sa = ia == 255u ? m : roman_div255(ia * m);
            uint32_t d = (uint32_t)alpha[i];
            alpha[i] = (uint8_t)(sa + roman_div255(d * (255u - sa)));
        }
    }
}

/* Forward traversal permits compacting a buffer in place. */
void ROMAN_SCALAR_FN(extract_alpha)(uint32_t *src, uint8_t *dst, size_t count) {
    for (size_t i = 0; i < count; i++) dst[i] = (uint8_t)(src[i] >> 24);
}
