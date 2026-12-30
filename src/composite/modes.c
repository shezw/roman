/*
 * Roman — W3C CSS Non-Separable & Advanced Blend Modes
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

const uint32_t ROMAN_COLOR_DODGE = 18u;
const uint32_t ROMAN_COLOR_BURN  = 19u;
const uint32_t ROMAN_HARD_LIGHT  = 20u;
const uint32_t ROMAN_SOFT_LIGHT  = 21u;
const uint32_t ROMAN_DIFFERENCE  = 22u;
const uint32_t ROMAN_EXCLUSION   = 23u;
const uint32_t ROMAN_HUE         = 24u;
const uint32_t ROMAN_SATURATION  = 25u;
const uint32_t ROMAN_COLOR       = 26u;
const uint32_t ROMAN_LUMINOSITY  = 27u;

/* Exact round((30*r + 59*g + 11*b) / 100) for channels in 0..65025 without division. */
static inline int32_t lum_int(int32_t r, int32_t g, int32_t b) {
    uint64_t s = (uint64_t)(30 * r + 59 * g + 11 * b);
    return (int32_t)((s * 42949673ull + 2147483648ull) >> 32);
}

static inline int32_t min3_i32(int32_t a, int32_t b, int32_t c) {
    int32_t m = a < b ? a : b;
    return m < c ? m : c;
}

static inline int32_t max3_i32(int32_t a, int32_t b, int32_t c) {
    int32_t m = a > b ? a : b;
    return m > c ? m : c;
}

static void set_sat_int(int32_t *c, int32_t sat) {
    int32_t lo = min3_i32(c[0], c[1], c[2]);
    int32_t hi = max3_i32(c[0], c[1], c[2]);
    int32_t span = hi - lo;
    if (span == 0) {
        c[0] = 0; c[1] = 0; c[2] = 0;
        return;
    }
    uint32_t u_sat = (uint32_t)sat;
    uint32_t u_span = (uint32_t)span;
    uint32_t half = u_span >> 1;
    for (int32_t k = 0; k < 3; k++) {
        if (c[k] == lo) c[k] = 0;
        else if (c[k] == hi) c[k] = sat;
        else c[k] = (int32_t)(((uint32_t)(c[k] - lo) * u_sat + half) / u_span);
    }
}

static inline int32_t clip_scale(int32_t x, int32_t l, uint32_t num, uint32_t den) {
    if (x >= l) return l + (int32_t)(((uint32_t)(x - l) * num) / den);
    return l - (int32_t)(((uint32_t)(l - x) * num) / den);
}

static void set_lum_int(int32_t *c, int32_t l, int32_t limit) {
    int32_t bias = l - lum_int(c[0], c[1], c[2]);
    c[0] += bias;
    c[1] += bias;
    c[2] += bias;
    int32_t lo = min3_i32(c[0], c[1], c[2]);
    int32_t hi = max3_i32(c[0], c[1], c[2]);
    if (lo < 0) {
        uint32_t den = (uint32_t)(l - lo);
        uint32_t ul = (uint32_t)l;
        c[0] = clip_scale(c[0], l, ul, den);
        c[1] = clip_scale(c[1], l, ul, den);
        c[2] = clip_scale(c[2], l, ul, den);
    } else if (hi > limit) {
        uint32_t den = (uint32_t)(hi - l);
        uint32_t rem = (uint32_t)(limit - l);
        c[0] = clip_scale(c[0], l, rem, den);
        c[1] = clip_scale(c[1], l, rem, den);
        c[2] = clip_scale(c[2], l, rem, den);
    }
}

static inline uint32_t dodge_ch(uint32_t a, uint32_t b, uint32_t sa, uint32_t da, uint32_t sa2, uint32_t area) {
    if (b == 0u) return 0u;
    uint32_t den = sa - a;
    if (b * sa >= den * da) return area;
    return (b * sa2 + (den >> 1)) / den;
}

static inline uint32_t burn_ch(uint32_t a, uint32_t b, uint32_t sa, uint32_t da, uint32_t sa2, uint32_t area) {
    if (b == da) return area;
    uint32_t db = da - b;
    if (db * sa >= a * da) return 0u;
    return area - (db * sa2 + (a >> 1)) / a;
}

static inline float soft_ch(float s, float d) {
    if (s <= 0.5f) return d - (1.0f - 2.0f * s) * d * (1.0f - d);
    float curve = d <= 0.25f ? ((16.0f * d - 12.0f) * d + 4.0f) * d : __builtin_sqrtf(d);
    return d + (2.0f * s - 1.0f) * (curve - d);
}

static inline uint32_t pack_overlap(uint32_t sr, uint32_t sg, uint32_t sb,
                                    uint32_t dr, uint32_t dg, uint32_t db,
                                    uint32_t sa, uint32_t da,
                                    uint32_t or_, uint32_t og, uint32_t ob) {
    uint32_t inv_sa = 255u - sa;
    uint32_t inv_da = 255u - da;
    uint32_t cap = sa + roman_div255(da * inv_sa);
    uint32_t r = roman_div255(sr * inv_da + dr * inv_sa + or_);
    uint32_t g = roman_div255(sg * inv_da + dg * inv_sa + og);
    uint32_t b = roman_div255(sb * inv_da + db * inv_sa + ob);
    return (cap << 24) |
           ((r > cap ? cap : r) << 16) |
           ((g > cap ? cap : g) << 8) |
           (b > cap ? cap : b);
}

static uint32_t blend_dodge(uint32_t s, uint32_t d) {
    uint32_t sa = s >> 24, da = d >> 24;
    if (sa == 0u) return d;
    if (da == 0u) return s;
    uint32_t sa2 = sa * sa, area = sa * da;
    uint32_t sr = (s >> 16) & 255u, sg = (s >> 8) & 255u, sb = s & 255u;
    uint32_t dr = (d >> 16) & 255u, dg = (d >> 8) & 255u, db = d & 255u;
    return pack_overlap(sr, sg, sb, dr, dg, db, sa, da,
        dodge_ch(sr, dr, sa, da, sa2, area),
        dodge_ch(sg, dg, sa, da, sa2, area),
        dodge_ch(sb, db, sa, da, sa2, area));
}

static uint32_t blend_burn(uint32_t s, uint32_t d) {
    uint32_t sa = s >> 24, da = d >> 24;
    if (sa == 0u) return d;
    if (da == 0u) return s;
    uint32_t sa2 = sa * sa, area = sa * da;
    uint32_t sr = (s >> 16) & 255u, sg = (s >> 8) & 255u, sb = s & 255u;
    uint32_t dr = (d >> 16) & 255u, dg = (d >> 8) & 255u, db = d & 255u;
    return pack_overlap(sr, sg, sb, dr, dg, db, sa, da,
        burn_ch(sr, dr, sa, da, sa2, area),
        burn_ch(sg, dg, sa, da, sa2, area),
        burn_ch(sb, db, sa, da, sa2, area));
}

static uint32_t blend_soft(uint32_t s, uint32_t d) {
    uint32_t sa_u = s >> 24, da_u = d >> 24;
    if (sa_u == 0u) return d;
    if (da_u == 0u) return s;
    float sa = (float)sa_u, da = (float)da_u;
    float inv_sa = 1.0f / sa, inv_da = 1.0f / da;
    float area = sa * da;
    uint32_t sr = (s >> 16) & 255u, sg = (s >> 8) & 255u, sb = s & 255u;
    uint32_t dr = (d >> 16) & 255u, dg = (d >> 8) & 255u, db = d & 255u;
    uint32_t or_ = (uint32_t)(soft_ch((float)sr * inv_sa, (float)dr * inv_da) * area + 0.5f);
    uint32_t og  = (uint32_t)(soft_ch((float)sg * inv_sa, (float)dg * inv_da) * area + 0.5f);
    uint32_t ob  = (uint32_t)(soft_ch((float)sb * inv_sa, (float)db * inv_da) * area + 0.5f);
    return pack_overlap(sr, sg, sb, dr, dg, db, sa_u, da_u, or_, og, ob);
}

static uint32_t blend_hsl(uint32_t s, uint32_t d, uint32_t op) {
    uint32_t sa = s >> 24, da = d >> 24;
    if (sa == 0u) return d;
    if (da == 0u) return s;
    int32_t area = (int32_t)(sa * da);
    uint32_t sr = (s >> 16) & 255u, sg = (s >> 8) & 255u, sb = s & 255u;
    uint32_t dr = (d >> 16) & 255u, dg = (d >> 8) & 255u, db = d & 255u;
    int32_t sc[3] = { (int32_t)(sr * da), (int32_t)(sg * da), (int32_t)(sb * da) };
    int32_t dc[3] = { (int32_t)(dr * sa), (int32_t)(dg * sa), (int32_t)(db * sa) };
    int32_t *mix = sc;
    if (op == ROMAN_LUMINOSITY) {
        mix = dc;
        set_lum_int(mix, lum_int(sc[0], sc[1], sc[2]), area);
    } else if (op == ROMAN_COLOR) {
        set_lum_int(mix, lum_int(dc[0], dc[1], dc[2]), area);
    } else if (op == ROMAN_HUE) {
        set_sat_int(mix, max3_i32(dc[0], dc[1], dc[2]) - min3_i32(dc[0], dc[1], dc[2]));
        set_lum_int(mix, lum_int(dc[0], dc[1], dc[2]), area);
    } else {
        int32_t ld = lum_int(dc[0], dc[1], dc[2]);
        mix = dc;
        set_sat_int(mix, max3_i32(sc[0], sc[1], sc[2]) - min3_i32(sc[0], sc[1], sc[2]));
        set_lum_int(mix, ld, area);
    }
    return pack_overlap(sr, sg, sb, dr, dg, db, sa, da,
        mix[0] > 0 ? (uint32_t)mix[0] : 0u,
        mix[1] > 0 ? (uint32_t)mix[1] : 0u,
        mix[2] > 0 ? (uint32_t)mix[2] : 0u);
}

ROMAN_INTERNAL uint32_t roman_advanced(uint32_t s, uint32_t d, uint32_t op) {
    if (op > ROMAN_LUMINOSITY || (s >> 24) == 0u) return d;
    if ((d >> 24) == 0u) return s;
    if (op == ROMAN_COLOR_DODGE) return blend_dodge(s, d);
    if (op == ROMAN_COLOR_BURN) return blend_burn(s, d);
    if (op == ROMAN_SOFT_LIGHT) return blend_soft(s, d);
    if (op >= ROMAN_HUE) return blend_hsl(s, d, op);
    return d;
}

ROMAN_INTERNAL void roman_advanced_row(uint32_t *dst, const uint32_t *src, int32_t count, uint32_t op) {
    if (op == ROMAN_COLOR_DODGE) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s != 0u) dst[i] = blend_dodge(s, dst[i]);
        }
        return;
    }
    if (op == ROMAN_COLOR_BURN) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s != 0u) dst[i] = blend_burn(s, dst[i]);
        }
        return;
    }
    if (op == ROMAN_SOFT_LIGHT) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s != 0u) dst[i] = blend_soft(s, dst[i]);
        }
        return;
    }
    if (op >= ROMAN_HUE && op <= ROMAN_LUMINOSITY) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s != 0u) dst[i] = blend_hsl(s, dst[i], op);
        }
        return;
    }
}

#endif /* !ROMAN_LITE */
