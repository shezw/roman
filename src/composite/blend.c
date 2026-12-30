/*
 * Roman — Porter-Duff & Separable Blend Row Compositor
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

const uint32_t ROMAN_CLEAR    = 0u;
const uint32_t ROMAN_SRC      = 1u;
const uint32_t ROMAN_DST      = 2u;
const uint32_t ROMAN_OVER     = 3u;
const uint32_t ROMAN_DST_OVER = 4u;
const uint32_t ROMAN_IN       = 5u;
const uint32_t ROMAN_DST_IN   = 6u;
const uint32_t ROMAN_OUT      = 7u;
const uint32_t ROMAN_DST_OUT  = 8u;
const uint32_t ROMAN_ATOP     = 9u;
const uint32_t ROMAN_DST_ATOP = 10u;
const uint32_t ROMAN_XOR      = 11u;
const uint32_t ROMAN_ADD      = 12u;
const uint32_t ROMAN_MULTIPLY = 13u;
const uint32_t ROMAN_SCREEN   = 14u;
const uint32_t ROMAN_OVERLAY  = 15u;
const uint32_t ROMAN_DARKEN   = 16u;
const uint32_t ROMAN_LIGHTEN  = 17u;

static inline uint32_t roman_mix_pair(uint32_t a, uint32_t wa, uint32_t b, uint32_t wb) {
    const uint32_t mask = 0x00ff00ffu;
    uint32_t v = (a & mask) * wa + (b & mask) * wb + 0x00800080u;
    return ((v + ((v >> 8) & mask)) >> 8) & mask;
}

static inline uint32_t roman_mix(uint32_t a, uint32_t wa, uint32_t b, uint32_t wb) {
    return roman_mix_pair(a, wa, b, wb) | (roman_mix_pair(a >> 8, wa, b >> 8, wb) << 8);
}

uint32_t roman_compose(uint32_t s, uint32_t d, uint32_t op) {
    uint32_t sa = s >> 24;
    uint32_t da = d >> 24;
    if (op == ROMAN_OVER) return s + roman_scale(d, 255u - sa);
    if (op == ROMAN_CLEAR) return 0u;
    if (op == ROMAN_SRC) return s;
    if (op == ROMAN_DST) return d;
    if (op == ROMAN_DST_OVER) return d + roman_scale(s, 255u - da);
    if (op == ROMAN_IN) return roman_scale(s, da);
    if (op == ROMAN_DST_IN) return roman_scale(d, sa);
    if (op == ROMAN_OUT) return roman_scale(s, 255u - da);
    if (op == ROMAN_DST_OUT) return roman_scale(d, 255u - sa);
    if (op == ROMAN_ATOP) return roman_mix(s, da, d, 255u - sa);
    if (op == ROMAN_DST_ATOP) return roman_mix(s, 255u - da, d, sa);
    if (op == ROMAN_XOR) return roman_mix(s, 255u - da, d, 255u - sa);
    if (op == ROMAN_ADD) {
        uint32_t res = 0u;
        for (uint32_t k = 0u; k < 32u; k += 8u) {
            uint32_t v = ((s >> k) & 255u) + ((d >> k) & 255u);
            res |= (v > 255u ? 255u : v) << k;
        }
        return res;
    }
    if (op == ROMAN_SCREEN) {
        uint32_t res = 0u;
        for (uint32_t k = 0u; k < 32u; k += 8u) {
            uint32_t a = (s >> k) & 255u;
            uint32_t b = (d >> k) & 255u;
            uint32_t v = a + b - roman_div255(a * b);
            res |= (v > 255u ? 255u : v) << k;
        }
        return res;
    }
    if (op > ROMAN_LIGHTEN && op != ROMAN_HARD_LIGHT &&
        op != ROMAN_DIFFERENCE && op != ROMAN_EXCLUSION) {
        return roman_advanced(s, d, op);
    }
    uint32_t inv_sa = 255u - sa;
    uint32_t inv_da = 255u - da;
    uint32_t result = (sa + roman_div255(da * inv_sa)) << 24;
    for (uint32_t k = 0u; k < 24u; k += 8u) {
        uint32_t a = (s >> k) & 255u;
        uint32_t b = (d >> k) & 255u;
        uint32_t overlap = a * b;
        if (op == ROMAN_OVERLAY) {
            overlap = 2u * b <= da ? 2u * a * b : sa * da - 2u * (sa - a) * (da - b);
        } else if (op == ROMAN_HARD_LIGHT) {
            overlap = 2u * a <= sa ? 2u * a * b : sa * da - 2u * (sa - a) * (da - b);
        } else if (op == ROMAN_DARKEN) {
            overlap = a * da < b * sa ? a * da : b * sa;
        } else if (op == ROMAN_LIGHTEN) {
            overlap = a * da > b * sa ? a * da : b * sa;
        } else if (op == ROMAN_DIFFERENCE) {
            uint32_t ad = a * da, bs = b * sa;
            overlap = ad > bs ? ad - bs : bs - ad;
        } else if (op == ROMAN_EXCLUSION) {
            overlap = a * da + b * sa - 2u * a * b;
        }
        uint32_t v = roman_div255(a * inv_da + b * inv_sa + overlap);
        result |= (v > 255u ? 255u : v) << k;
    }
    return result;
}

static void roman_compose_full(uint32_t *dst, const uint32_t *src, int32_t count, uint32_t op) {
    if (op == ROMAN_OVER) { ROMAN_SCALAR_FN(over_row)(dst, src, count, 255u); return; }
    if (op == ROMAN_DST) return;
    if (op == ROMAN_SRC) {
        for (int32_t i = 0; i < count; i++) dst[i] = src[i];
        return;
    }
    if (op == ROMAN_CLEAR) {
        for (int32_t i = 0; i < count; i++) dst[i] = 0u;
        return;
    }
    if (op == ROMAN_IN) {
        for (int32_t i = 0; i < count; i++) {
            dst[i] = roman_scale(src[i], dst[i] >> 24);
        }
        return;
    }
    if (op == ROMAN_DST_IN) {
        for (int32_t i = 0; i < count; i++) {
            dst[i] = roman_scale(dst[i], src[i] >> 24);
        }
        return;
    }
    if (op == ROMAN_OUT) {
        for (int32_t i = 0; i < count; i++) {
            dst[i] = roman_scale(src[i], 255u - (dst[i] >> 24));
        }
        return;
    }
    if (op == ROMAN_DST_OUT) {
        for (int32_t i = 0; i < count; i++) {
            dst[i] = roman_scale(dst[i], 255u - (src[i] >> 24));
        }
        return;
    }
    if (op == ROMAN_DST_OVER) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t d = dst[i];
            uint32_t inv = 255u - (d >> 24);
            if (inv != 0u) dst[i] = d + roman_scale(src[i], inv);
        }
        return;
    }
    if (op == ROMAN_ATOP) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i], d = dst[i];
            dst[i] = roman_mix(s, d >> 24, d, 255u - (s >> 24));
        }
        return;
    }
    if (op == ROMAN_DST_ATOP) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i], d = dst[i];
            dst[i] = roman_mix(s, 255u - (d >> 24), d, s >> 24);
        }
        return;
    }
    if (op == ROMAN_XOR) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i], d = dst[i];
            dst[i] = roman_mix(s, 255u - (d >> 24), d, 255u - (s >> 24));
        }
        return;
    }
    if (op == ROMAN_ADD) {
        const uint32_t mask = 0x00ff00ffu;
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i], d = dst[i];
            uint32_t lo = (s & mask) + (d & mask);
            uint32_t hi = ((s >> 8) & mask) + ((d >> 8) & mask);
            uint32_t cl = (lo >> 8) & 0x00010001u;
            uint32_t ch = (hi >> 8) & 0x00010001u;
            uint32_t sl = (lo | ((cl << 8) - cl)) & mask;
            uint32_t sh = (hi | ((ch << 8) - ch)) & mask;
            dst[i] = sl | (sh << 8);
        }
        return;
    }
    if (op == ROMAN_SCREEN) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s == 0u) continue;
            uint32_t d = dst[i];
            uint32_t sb = s & 255u, db = d & 255u;
            uint32_t sg = (s >> 8) & 255u, dg = (d >> 8) & 255u;
            uint32_t sr = (s >> 16) & 255u, dr = (d >> 16) & 255u;
            uint32_t sa = s >> 24, da = d >> 24;
            dst[i] = (sb + db - roman_div255(sb * db)) |
                     ((sg + dg - roman_div255(sg * dg)) << 8) |
                     ((sr + dr - roman_div255(sr * dr)) << 16) |
                     ((sa + da - roman_div255(sa * da)) << 24);
        }
        return;
    }
    if (op == ROMAN_MULTIPLY) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s == 0u) continue;
            uint32_t d = dst[i];
            uint32_t sa = s >> 24, da = d >> 24;
            uint32_t inv_sa = 255u - sa, inv_da = 255u - da;
            uint32_t sb = s & 255u, db = d & 255u;
            uint32_t sg = (s >> 8) & 255u, dg = (d >> 8) & 255u;
            uint32_t sr = (s >> 16) & 255u, dr = (d >> 16) & 255u;
            dst[i] = roman_div255(sb * inv_da + db * inv_sa + sb * db) |
                     (roman_div255(sg * inv_da + dg * inv_sa + sg * dg) << 8) |
                     (roman_div255(sr * inv_da + dr * inv_sa + sr * dr) << 16) |
                     ((sa + roman_div255(da * inv_sa)) << 24);
        }
        return;
    }
    if (op == ROMAN_DARKEN) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s == 0u) continue;
            uint32_t d = dst[i];
            uint32_t sa = s >> 24, da = d >> 24;
            uint32_t inv_sa = 255u - sa, inv_da = 255u - da;
            uint32_t sb = s & 255u, db = d & 255u;
            uint32_t sg = (s >> 8) & 255u, dg = (d >> 8) & 255u;
            uint32_t sr = (s >> 16) & 255u, dr = (d >> 16) & 255u;
            uint32_t ob = sb * da < db * sa ? sb * da : db * sa;
            uint32_t og = sg * da < dg * sa ? sg * da : dg * sa;
            uint32_t or_ = sr * da < dr * sa ? sr * da : dr * sa;
            dst[i] = roman_div255(sb * inv_da + db * inv_sa + ob) |
                     (roman_div255(sg * inv_da + dg * inv_sa + og) << 8) |
                     (roman_div255(sr * inv_da + dr * inv_sa + or_) << 16) |
                     ((sa + roman_div255(da * inv_sa)) << 24);
        }
        return;
    }
    if (op == ROMAN_LIGHTEN) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s == 0u) continue;
            uint32_t d = dst[i];
            uint32_t sa = s >> 24, da = d >> 24;
            uint32_t inv_sa = 255u - sa, inv_da = 255u - da;
            uint32_t sb = s & 255u, db = d & 255u;
            uint32_t sg = (s >> 8) & 255u, dg = (d >> 8) & 255u;
            uint32_t sr = (s >> 16) & 255u, dr = (d >> 16) & 255u;
            uint32_t ob = sb * da > db * sa ? sb * da : db * sa;
            uint32_t og = sg * da > dg * sa ? sg * da : dg * sa;
            uint32_t or_ = sr * da > dr * sa ? sr * da : dr * sa;
            dst[i] = roman_div255(sb * inv_da + db * inv_sa + ob) |
                     (roman_div255(sg * inv_da + dg * inv_sa + og) << 8) |
                     (roman_div255(sr * inv_da + dr * inv_sa + or_) << 16) |
                     ((sa + roman_div255(da * inv_sa)) << 24);
        }
        return;
    }
    if (op == ROMAN_DIFFERENCE) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s == 0u) continue;
            uint32_t d = dst[i];
            uint32_t sa = s >> 24, da = d >> 24;
            uint32_t inv_sa = 255u - sa, inv_da = 255u - da;
            uint32_t sb = s & 255u, db = d & 255u;
            uint32_t sg = (s >> 8) & 255u, dg = (d >> 8) & 255u;
            uint32_t sr = (s >> 16) & 255u, dr = (d >> 16) & 255u;
            uint32_t adb = sb * da, bsb = db * sa, ob = adb > bsb ? adb - bsb : bsb - adb;
            uint32_t adg = sg * da, bsg = dg * sa, og = adg > bsg ? adg - bsg : bsg - adg;
            uint32_t adr = sr * da, bsr = dr * sa, or_ = adr > bsr ? adr - bsr : bsr - adr;
            dst[i] = roman_div255(sb * inv_da + db * inv_sa + ob) |
                     (roman_div255(sg * inv_da + dg * inv_sa + og) << 8) |
                     (roman_div255(sr * inv_da + dr * inv_sa + or_) << 16) |
                     ((sa + roman_div255(da * inv_sa)) << 24);
        }
        return;
    }
    if (op == ROMAN_EXCLUSION) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s == 0u) continue;
            uint32_t d = dst[i];
            uint32_t sa = s >> 24, da = d >> 24;
            uint32_t inv_sa = 255u - sa, inv_da = 255u - da;
            uint32_t sb = s & 255u, db = d & 255u;
            uint32_t sg = (s >> 8) & 255u, dg = (d >> 8) & 255u;
            uint32_t sr = (s >> 16) & 255u, dr = (d >> 16) & 255u;
            uint32_t ob = sb * da + db * sa - 2u * sb * db;
            uint32_t og = sg * da + dg * sa - 2u * sg * dg;
            uint32_t or_ = sr * da + dr * sa - 2u * sr * dr;
            dst[i] = roman_div255(sb * inv_da + db * inv_sa + ob) |
                     (roman_div255(sg * inv_da + dg * inv_sa + og) << 8) |
                     (roman_div255(sr * inv_da + dr * inv_sa + or_) << 16) |
                     ((sa + roman_div255(da * inv_sa)) << 24);
        }
        return;
    }
    if (op == ROMAN_OVERLAY || op == ROMAN_HARD_LIGHT) {
        bool is_overlay = (op == ROMAN_OVERLAY);
        for (int32_t i = 0; i < count; i++) {
            uint32_t s = src[i];
            if (s == 0u) continue;
            uint32_t d = dst[i];
            uint32_t sa = s >> 24, da = d >> 24;
            uint32_t inv_sa = 255u - sa, inv_da = 255u - da;
            uint32_t sada = sa * da;
            uint32_t sb = s & 255u, db = d & 255u;
            uint32_t sg = (s >> 8) & 255u, dg = (d >> 8) & 255u;
            uint32_t sr = (s >> 16) & 255u, dr = (d >> 16) & 255u;
            uint32_t ob = (is_overlay ? 2u * db <= da : 2u * sb <= sa) ? 2u * sb * db : sada - 2u * (sa - sb) * (da - db);
            uint32_t og = (is_overlay ? 2u * dg <= da : 2u * sg <= sa) ? 2u * sg * dg : sada - 2u * (sa - sg) * (da - dg);
            uint32_t or_ = (is_overlay ? 2u * dr <= da : 2u * sr <= sa) ? 2u * sr * dr : sada - 2u * (sa - sr) * (da - dr);
            dst[i] = roman_div255(sb * inv_da + db * inv_sa + ob) |
                     (roman_div255(sg * inv_da + dg * inv_sa + og) << 8) |
                     (roman_div255(sr * inv_da + dr * inv_sa + or_) << 16) |
                     ((sa + roman_div255(da * inv_sa)) << 24);
        }
        return;
    }
    roman_advanced_row(dst, src, count, op);
}

void ROMAN_SCALAR_FN(layer_row)(uint32_t *dst, uint32_t *src, uint32_t *mask,
                                int32_t count, uint32_t opacity, uint32_t op) {
    if (opacity == 0u) return;
    if (mask == NULL) {
        if (op == ROMAN_OVER) { ROMAN_SCALAR_FN(over_row)(dst, src, count, opacity); return; }
        if (opacity == 255u) { roman_compose_full(dst, src, count, op); return; }
        if (op >= ROMAN_ADD) {
            for (int32_t x = 0; x < count; x++) {
                uint32_t p = src[x];
                if (p != 0u) dst[x] = roman_compose(roman_scale(p, opacity), dst[x], op);
            }
            return;
        }
        for (int32_t x = 0; x < count; x++) {
            dst[x] = roman_compose(roman_scale(src[x], opacity), dst[x], op);
        }
        return;
    }
    if (op == ROMAN_OVER) {
        for (int32_t x = 0; x < count; x++) {
            uint32_t m = mask[x] >> 24;
            if (m == 0u) continue;
            uint32_t a = opacity == 255u ? m : roman_div255(m * opacity);
            if (a == 0u) continue;
            uint32_t p = src[x];
            if (p == 0u) continue;
            if (a < 255u) p = roman_scale(p, a);
            uint32_t inv = 255u - (p >> 24);
            dst[x] = inv == 0u ? p : p + roman_scale(dst[x], inv);
        }
        return;
    }
    for (int32_t x = 0; x < count; x++) {
        uint32_t a = roman_div255((mask[x] >> 24) * opacity);
        if (a != 0u) dst[x] = roman_compose(roman_scale(src[x], a), dst[x], op);
    }
}

static inline float roman_overlap(float start, float end, float at) {
    float lo = start > at ? start : at;
    float hi = end < at + 1.0f ? end : at + 1.0f;
    return hi > lo ? hi - lo : 0.0f;
}

void ROMAN_SCALAR_FN(composite_row)(uint32_t *dst, uint32_t *src, uint32_t *mask,
                                    int32_t count, uint32_t op,
                                    float left, float right, float top, float bottom, bool opaque) {
    bool full = (mask == NULL && left <= 0.0f && right >= (float)count && top <= 0.0f && bottom >= 1.0f);
    if (full && !opaque) {
        roman_compose_full(dst, src, count, op);
        return;
    }
    if (mask != NULL && !opaque && op == ROMAN_SRC) {
        for (int32_t i = 0; i < count; i++) {
            uint32_t m = mask[i] >> 24;
            if (m == 255u) dst[i] = src[i];
            else if (m != 0u) dst[i] = roman_mix(src[i], m, dst[i], 255u - m);
        }
        return;
    }
    if (mask == NULL && !opaque && top <= 0.0f && bottom >= 1.0f) {
        if (right <= 0.0f || left >= (float)count || left >= right) return;
        int32_t start = left <= 0.0f ? 0 : (int32_t)left;
        int32_t end = right >= (float)count ? count : ((int32_t)right + (right > (float)(int32_t)right ? 1 : 0));
        if (end > count) end = count;
        int32_t mid_l = left <= 0.0f ? 0 : ((int32_t)left + (left > (float)(int32_t)left ? 1 : 0));
        int32_t mid_r = right >= (float)count ? count : (int32_t)right;
        if (mid_l < mid_r) {
            if (start < mid_l) {
                uint32_t m = (uint32_t)(roman_overlap(left, right, (float)start) * 255.0f + 0.5f);
                if (m > 0u) {
                    uint32_t out = roman_compose(src[start], dst[start], op);
                    dst[start] = m == 255u ? out : roman_mix(out, m, dst[start], 255u - m);
                }
            }
            roman_compose_full(&dst[mid_l], &src[mid_l], mid_r - mid_l, op);
            if (mid_r < end) {
                uint32_t m = (uint32_t)(roman_overlap(left, right, (float)mid_r) * 255.0f + 0.5f);
                if (m > 0u) {
                    uint32_t out = roman_compose(src[mid_r], dst[mid_r], op);
                    dst[mid_r] = m == 255u ? out : roman_mix(out, m, dst[mid_r], 255u - m);
                }
            }
            return;
        }
    }
    float height = roman_overlap(top, bottom, 0.0f);
    for (int32_t i = 0; i < count; i++) {
        uint32_t m = 255u;
        if (mask != NULL) m = mask[i] >> 24;
        else if (!full) {
            float area = height * roman_overlap(left, right, (float)i);
            m = (uint32_t)(area * 255.0f + 0.5f);
        }
        uint32_t d = dst[i];
        if (m > 0u) {
            uint32_t out = roman_compose(src[i], d, op);
            d = m == 255u ? out : roman_mix(out, m, d, 255u - m);
        }
        dst[i] = opaque ? (d | 0xff000000u) : d;
    }
}

void ROMAN_SCALAR_FN(tint_row)(uint32_t *dst, int32_t count, uint8_t *mask, size_t stride,
                               uint32_t fx, uint32_t fy, bool inverse, bool behind, uint32_t argb) {
    uint32_t ink = roman_premultiply(argb);
    const uint32_t pm = 0x00ff00ffu;
    const uint32_t round = 0x00800080u;
    uint32_t ink_lo = ink & pm;
    uint32_t ink_hi = (ink >> 8) & pm;
    bool interp = (fx != 0u || fy != 0u);
    uint32_t inv_fx = 128u - fx;
    uint32_t inv_fy = 128u - fy;
    size_t dx = fx == 0u ? 0u : 1u;
    size_t dy = fy == 0u ? 0u : stride;
    if (!behind) {
        for (int32_t i = 0; i < count; i++) {
            size_t x = (size_t)i;
            uint32_t m = (uint32_t)mask[x];
            if (interp) {
                uint32_t top = m * inv_fx + (uint32_t)mask[x + dx] * fx;
                uint32_t bot = (uint32_t)mask[x + dy] * inv_fx + (uint32_t)mask[x + dy + dx] * fx;
                m = (top * inv_fy + bot * fy) >> 14;
            }
            if (inverse) m = 255u - m;
            if (m == 0u) {
                dst[i] = 0u;
            } else {
                uint32_t v_lo = ink_lo * m + round;
                uint32_t v_hi = ink_hi * m + round;
                dst[i] = (((v_lo + ((v_lo >> 8) & pm)) >> 8) & pm) |
                         ((((v_hi + ((v_hi >> 8) & pm)) >> 8) & pm) << 8);
            }
        }
        return;
    }
    for (int32_t i = 0; i < count; i++) {
        uint32_t d = dst[i];
        uint32_t inv_da = 255u - (d >> 24);
        if (inv_da == 0u) continue;
        size_t x = (size_t)i;
        uint32_t m = (uint32_t)mask[x];
        if (interp) {
            uint32_t top = m * inv_fx + (uint32_t)mask[x + dx] * fx;
            uint32_t bot = (uint32_t)mask[x + dy] * inv_fx + (uint32_t)mask[x + dy + dx] * fx;
            m = (top * inv_fy + bot * fy) >> 14;
        }
        if (inverse) m = 255u - m;
        if (m == 0u) continue;
        uint32_t v_lo = ink_lo * m + round;
        uint32_t v_hi = ink_hi * m + round;
        uint32_t s_lo = ((v_lo + ((v_lo >> 8) & pm)) >> 8) & pm;
        uint32_t s_hi = ((v_hi + ((v_hi >> 8) & pm)) >> 8) & pm;
        if (inv_da == 255u) {
            dst[i] = s_lo | (s_hi << 8);
        } else {
            uint32_t t_lo = s_lo * inv_da + round;
            uint32_t t_hi = s_hi * inv_da + round;
            uint32_t r_lo = ((t_lo + ((t_lo >> 8) & pm)) >> 8) & pm;
            uint32_t r_hi = ((t_hi + ((t_hi >> 8) & pm)) >> 8) & pm;
            dst[i] = d + (r_lo | (r_hi << 8));
        }
    }
}

#endif /* !ROMAN_LITE */
