/*
 * Roman — Linear, Radial & Conic Gradient Ramp and Strip Sampling
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

static float roman_atan2_turns(float y, float x) {
    float ax = x < 0.0f ? -x : x;
    float ay = y < 0.0f ? -y : y;
    if (ax == 0.0f && ay == 0.0f) return 0.0f;
    bool swap = ay > ax;
    float z = swap ? ax / ay : ay / ax;
    float z2 = z * z;
    float r = z * (0.1591336f + z2 * (-0.0525688f + z2 * (0.0286703f + z2 * (-0.0135493f + z2 * 0.0033160f))));
    if (swap) r = 0.25f - r;
    if (x < 0.0f) r = 0.5f - r;
    if (y < 0.0f) r = 1.0f - r;
    if (r >= 1.0f) r -= 1.0f;
    if (r < 0.0f) r += 1.0f;
    return r;
}

static float conic_t(float u, float v, float start_rad, float sweep_rad) {
    float ang = roman_atan2_turns(v, u) - start_rad * 0.15915494f;
    int32_t cell = (int32_t)ang;
    if (ang < (float)cell) cell--;
    ang -= (float)cell;
    if (sweep_rad > 0.0f) return ang * (6.2831853f / sweep_rad);
    return ang;
}

static uint32_t roman_interpolate(uint32_t a, uint32_t b, float s) {
    float alpha = (float)(a >> 24) * (1.0f - s) + (float)(b >> 24) * s;
    uint32_t result = (uint32_t)(alpha + 0.5f) << 24;
    for (uint32_t k = 0u; k < 24u; k += 8u) {
        float x0 = (float)((a >> k) & 255u);
        float x1 = (float)((b >> k) & 255u);
        result |= (uint32_t)(((x0 + (x1 - x0) * s) * alpha / 255.0f) + 0.5f) << k;
    }
    return result;
}

static inline uint32_t roman_ramp_lookup_dither(const uint32_t *ramp, float t, uint8_t spread, float bias) {
    if (t != t) return 0u;
    if (spread == 0u) {
        if (t <= 0.0f) return ramp[0];
        if (t >= 1.0f) return ramp[512];
        int32_t idx = (int32_t)(t * 512.0f + bias);
        return ramp[idx < 0 ? 0 : (idx > 512 ? 512 : idx)];
    }
    if (__builtin_fabsf(t) >= 16777216.0f) t = 0.0f;
    int32_t cell = (int32_t)t;
    if (t < (float)cell) cell--;
    t -= (float)cell;
    if (spread == 1u && (cell & 1) != 0) t = 1.0f - t;
    int32_t idx = (int32_t)(t * 512.0f + bias);
    return ramp[idx < 0 ? 0 : (idx > 512 ? 512 : idx)];
}

ROMAN_INTERNAL uint32_t roman_ink_sample(const RomanInk *ink, float x, float y) {
    if (roman_image_valid(&ink->texture)) {
        uint32_t texel = roman_image_sample(&ink->texture,
            ink->a * x + ink->c * y + ink->e,
            ink->b * x + ink->d * y + ink->f, ink->nearest);
        return roman_scale(texel, ink->color >> 24);
    }
    if (ink->stop_count == 0u) return ink->color;
    float t = ink->a * x + ink->c * y + ink->e;
    if (ink->conic) {
        float v = ink->b * x + ink->d * y + ink->f;
        t = conic_t(t, v, ink->fx, ink->fy);
    } else if (ink->radial) {
        float v = ink->b * x + ink->d * y + ink->f;
        float u = t - ink->fx;
        float w = v - ink->fy;
        float dr = 1.0f - ink->fr;
        float a = ink->fx * ink->fx + ink->fy * ink->fy - dr * dr;
        float b = u * ink->fx + w * ink->fy - ink->fr * dr;
        float c = u * u + w * w - ink->fr * ink->fr;
        if (a == 0.0f) {
            if (b == 0.0f) return 0u;
            t = -c / (2.0f * b);
        } else {
            float det = b * b - a * c;
            if (!(det >= 0.0f)) return 0u;
            float root = __builtin_sqrtf(det);
            float q = b > 0.0f ? -b - root : -b + root;
            float t0 = q / a;
            float t1 = q == 0.0f ? t0 : c / q;
            t = t0 > t1 ? t0 : t1;
            if (ink->fr + t * dr < 0.0f) t = t0 > t1 ? t1 : t0;
        }
        if (!(ink->fr + t * dr >= 0.0f)) return 0u;
    }
    if (t != t) return 0u;
    if (ink->spread != 0u) {
        if (__builtin_fabsf(t) >= 16777216.0f) t = 0.0f;
        int32_t cell = (int32_t)t;
        if (t < (float)cell) cell--;
        t -= (float)cell;
        if (ink->spread == 1u && (cell & 1) != 0) t = 1.0f - t;
    }
    size_t last = ink->stop_count - 1u;
    if (t < ink->stops[0].offset) return roman_premultiply(ink->stops[0].color);
    if (t >= ink->stops[last].offset) return roman_premultiply(ink->stops[last].color);
    size_t lo = 0u, hi = last;
    while (hi - lo > 1u) {
        size_t mid = (lo + hi) / 2u;
        if (t < ink->stops[mid].offset) hi = mid;
        else lo = mid;
    }
    float s = (t - ink->stops[lo].offset) / (ink->stops[hi].offset - ink->stops[lo].offset);
    return roman_interpolate(ink->stops[lo].color, ink->stops[hi].color, s);
}

ROMAN_INTERNAL bool roman_gradient_ramp(const RomanInk *ink, uint32_t *lut) {
    if (roman_image_valid(&ink->texture) || ink->stop_count < 2u) return false;
    size_t last = ink->stop_count - 1u;
    if (ink->stops[0].offset < 0.0f || ink->stops[last].offset > 1.0f) return false;
    const float min_gap = 0.04f;
    for (size_t k = 0; k < last; k++) {
        float gap = ink->stops[k + 1u].offset - ink->stops[k].offset;
        if (gap < 0.0f) return false;
        if (gap < min_gap && ink->stops[k].color != ink->stops[k + 1u].color) return false;
    }
    uint32_t pre_first = roman_premultiply(ink->stops[0].color);
    uint32_t pre_last = roman_premultiply(ink->stops[last].color);
    int32_t cur = 0;
    for (size_t k = 0; k < last; k++) {
        float o0 = ink->stops[k].offset;
        float o1 = ink->stops[k + 1u].offset;
        int32_t start = (int32_t)(o0 * 512.0f);
        if ((float)start < o0 * 512.0f) start++;
        if (start > 513) start = 513;
        while (cur < start) { lut[cur] = pre_first; cur++; }
        if (o1 <= o0) continue;
        int32_t end = (int32_t)(o1 * 512.0f);
        if (end >= 513) end = 512;
        uint32_t c0 = ink->stops[k].color;
        uint32_t c1 = ink->stops[k + 1u].color;
        int32_t a0 = (int32_t)(c0 >> 24);
        int32_t r0 = (int32_t)((c0 >> 16) & 255u);
        int32_t g0 = (int32_t)((c0 >> 8) & 255u);
        int32_t b0 = (int32_t)(c0 & 255u);
        int32_t da = (int32_t)(c1 >> 24) - a0;
        int32_t dr = (int32_t)((c1 >> 16) & 255u) - r0;
        int32_t dg = (int32_t)((c1 >> 8) & 255u) - g0;
        int32_t db = (int32_t)(c1 & 255u) - b0;
        float inv_span = 1.0f / ((o1 - o0) * 512.0f);
        float s0 = ((float)cur - o0 * 512.0f) * inv_span;
        const float scale20 = 1048576.0f;
        float drq_f = (float)dr * inv_span * scale20;
        float dgq_f = (float)dg * inv_span * scale20;
        float dbq_f = (float)db * inv_span * scale20;
        int32_t drq = (int32_t)(drq_f + (drq_f >= 0.0f ? 0.5f : -0.5f));
        int32_t dgq = (int32_t)(dgq_f + (dgq_f >= 0.0f ? 0.5f : -0.5f));
        int32_t dbq = (int32_t)(dbq_f + (dbq_f >= 0.0f ? 0.5f : -0.5f));
        float dr0_f = (float)dr * s0 * scale20;
        float dg0_f = (float)dg * s0 * scale20;
        float db0_f = (float)db * s0 * scale20;
        int32_t dr0 = (int32_t)(dr0_f + (dr0_f >= 0.0f ? 0.5f : -0.5f));
        int32_t dg0 = (int32_t)(dg0_f + (dg0_f >= 0.0f ? 0.5f : -0.5f));
        int32_t db0 = (int32_t)(db0_f + (db0_f >= 0.0f ? 0.5f : -0.5f));
        if (a0 == 255 && da == 0) {
            int32_t rq = (r0 << 20) + 524288 + dr0;
            int32_t gq = (g0 << 20) + 524288 + dg0;
            int32_t bq = (b0 << 20) + 524288 + db0;
            for (; cur <= end; cur++) {
                uint32_t rr = (uint32_t)(rq >> 20);
                uint32_t gg = (uint32_t)(gq >> 20);
                uint32_t bb = (uint32_t)(bq >> 20);
                lut[cur] = 0xff000000u | (rr << 16) | (gg << 8) | bb;
                rq += drq; gq += dgq; bq += dbq;
            }
        } else {
            float daq_f = (float)da * inv_span * scale20;
            int32_t daq = (int32_t)(daq_f + (daq_f >= 0.0f ? 0.5f : -0.5f));
            float da0_f = (float)da * s0 * scale20;
            int32_t da0 = (int32_t)(da0_f + (da0_f >= 0.0f ? 0.5f : -0.5f));
            int32_t aq = (a0 << 20) + 2048 + da0;
            int32_t rq = (r0 << 20) + 2048 + dr0;
            int32_t gq = (g0 << 20) + 2048 + dg0;
            int32_t bq = (b0 << 20) + 2048 + db0;
            for (; cur <= end; cur++) {
                uint32_t aq8 = (uint32_t)(aq >> 12);
                uint32_t rq8 = (uint32_t)(rq >> 12);
                uint32_t gq8 = (uint32_t)(gq >> 12);
                uint32_t bq8 = (uint32_t)(bq >> 12);
                uint32_t aa = (aq8 + 128u) >> 8;
                uint32_t af = aq8 + ((aq8 + 128u) >> 8);
                uint32_t rr = (rq8 * af + 0x800000u) >> 24;
                uint32_t gg = (gq8 * af + 0x800000u) >> 24;
                uint32_t bb = (bq8 * af + 0x800000u) >> 24;
                lut[cur] = (aa << 24) | (rr << 16) | (gg << 8) | bb;
                aq += daq; rq += drq; gq += dgq; bq += dbq;
            }
        }
    }
    while (cur < 513) { lut[cur] = pre_last; cur++; }
    return true;
}

ROMAN_INTERNAL void roman_sample_strip(const RomanInk *ink, uint32_t *row, int32_t x, int32_t y, int32_t count) {
    if (!ink->radial && !ink->conic && ink->spread == 0u && ink->stop_count == 2u &&
        ink->stops[0].offset == 0.0f && ink->stops[1].offset == 1.0f) {
        uint32_t a = ink->stops[0].color;
        uint32_t b = ink->stops[1].color;
        float t0 = ink->a * ((float)x + 0.5f) + ink->c * ((float)y + 0.5f) + ink->e;
        float dt = ink->a;
        if (t0 >= -64.0f && t0 <= 64.0f && dt >= -64.0f && dt <= 64.0f &&
            t0 + dt * (float)count >= -64.0f && t0 + dt * (float)count <= 64.0f) {
            uint32_t pre_a = roman_premultiply(a);
            uint32_t pre_b = roman_premultiply(b);
            int32_t a0 = (int32_t)(a >> 24);
            int32_t r0 = (int32_t)((a >> 16) & 255u);
            int32_t g0 = (int32_t)((a >> 8) & 255u);
            int32_t b0 = (int32_t)(a & 255u);
            int32_t da = (int32_t)(b >> 24) - a0;
            int32_t dr = (int32_t)((b >> 16) & 255u) - r0;
            int32_t dg = (int32_t)((b >> 8) & 255u) - g0;
            int32_t db = (int32_t)(b & 255u) - b0;
            int32_t tq = (int32_t)(t0 * 16777216.0f + (t0 >= 0.0f ? 0.5f : -0.5f));
            int32_t dtq = (int32_t)(dt * 16777216.0f + (dt >= 0.0f ? 0.5f : -0.5f));
            if (dt >= -1.0f && dt <= 1.0f && count <= 256) {
                int32_t i = 0;
                if (dtq > 0) {
                    while (i < count && tq <= 0) { row[i] = pre_a; tq += dtq; i++; }
                } else if (dtq < 0) {
                    while (i < count && tq >= 16777216) { row[i] = pre_b; tq += dtq; i++; }
                }
                int32_t mid_end = i;
                if (dtq > 0 && i < count && tq < 16777216) {
                    int32_t steps = (16777215 - tq) / dtq + 1;
                    mid_end = i + steps < count ? i + steps : count;
                } else if (dtq < 0 && i < count && tq > 0) {
                    int32_t steps = (tq - 1) / (-dtq) + 1;
                    mid_end = i + steps < count ? i + steps : count;
                } else if (dtq == 0 && tq > 0 && tq < 16777216) {
                    mid_end = count;
                }
                if (i < mid_end) {
                    const float scale20 = 1048576.0f;
                    float t_start = t0 + dt * (float)i;
                    float da_f = (float)da * dt * scale20;
                    float dr_f = (float)dr * dt * scale20;
                    float dg_f = (float)dg * dt * scale20;
                    float db_f = (float)db * dt * scale20;
                    int32_t daq = (int32_t)(da_f + (da_f >= 0.0f ? 0.5f : -0.5f));
                    int32_t drq = (int32_t)(dr_f + (dr_f >= 0.0f ? 0.5f : -0.5f));
                    int32_t dgq = (int32_t)(dg_f + (dg_f >= 0.0f ? 0.5f : -0.5f));
                    int32_t dbq = (int32_t)(db_f + (db_f >= 0.0f ? 0.5f : -0.5f));
                    float dr0_f = (float)dr * t_start * scale20;
                    float dg0_f = (float)dg * t_start * scale20;
                    float db0_f = (float)db * t_start * scale20;
                    int32_t dr0 = (int32_t)(dr0_f + (dr0_f >= 0.0f ? 0.5f : -0.5f));
                    int32_t dg0 = (int32_t)(dg0_f + (dg0_f >= 0.0f ? 0.5f : -0.5f));
                    int32_t db0 = (int32_t)(db0_f + (db0_f >= 0.0f ? 0.5f : -0.5f));
                    if (a0 == 255 && da == 0) {
                        if (ink->dither) {
                            int32_t rq = (r0 << 20) + dr0;
                            int32_t gq = (g0 << 20) + dg0;
                            int32_t bq = (b0 << 20) + db0;
                            for (; i < mid_end; i++) {
                                int32_t d = (int32_t)((roman_bayer4(x + i, y) * 2u + 1u) << 15);
                                int32_t rr = (rq + d) >> 20; if (rr < 0) rr = 0; if (rr > 255) rr = 255;
                                int32_t gg = (gq + d) >> 20; if (gg < 0) gg = 0; if (gg > 255) gg = 255;
                                int32_t bb = (bq + d) >> 20; if (bb < 0) bb = 0; if (bb > 255) bb = 255;
                                row[i] = 0xff000000u | ((uint32_t)rr << 16) | ((uint32_t)gg << 8) | (uint32_t)bb;
                                rq += drq; gq += dgq; bq += dbq;
                            }
                        } else {
                            int32_t rq = (r0 << 20) + 524288 + dr0;
                            int32_t gq = (g0 << 20) + 524288 + dg0;
                            int32_t bq = (b0 << 20) + 524288 + db0;
                            for (; i < mid_end; i++) {
                                uint32_t rr = (uint32_t)(rq >> 20);
                                uint32_t gg = (uint32_t)(gq >> 20);
                                uint32_t bb = (uint32_t)(bq >> 20);
                                row[i] = 0xff000000u | (rr << 16) | (gg << 8) | bb;
                                rq += drq; gq += dgq; bq += dbq;
                            }
                        }
                    } else {
                        float da0_f = (float)da * t_start * scale20;
                        int32_t da0 = (int32_t)(da0_f + (da0_f >= 0.0f ? 0.5f : -0.5f));
                        int32_t aq = (a0 << 20) + 2048 + da0;
                        int32_t rq = (r0 << 20) + 2048 + dr0;
                        int32_t gq = (g0 << 20) + 2048 + dg0;
                        int32_t bq = (b0 << 20) + 2048 + db0;
                        for (; i < mid_end; i++) {
                            uint32_t aq8 = (uint32_t)(aq >> 12);
                            uint32_t rq8 = (uint32_t)(rq >> 12);
                            uint32_t gq8 = (uint32_t)(gq >> 12);
                            uint32_t bq8 = (uint32_t)(bq >> 12);
                            uint32_t aa = (aq8 + 128u) >> 8;
                            uint32_t af = (aq8 * 65793u + 32768u) >> 16;
                            uint32_t rr = (rq8 * af + 0x800000u) >> 24;
                            uint32_t gg = (gq8 * af + 0x800000u) >> 24;
                            uint32_t bb = (bq8 * af + 0x800000u) >> 24;
                            row[i] = (aa << 24) | (rr << 16) | (gg << 8) | bb;
                            aq += daq; rq += drq; gq += dgq; bq += dbq;
                        }
                    }
                }
                uint32_t tail_color = (dtq > 0 || (dtq == 0 && tq >= 16777216)) ? pre_b : pre_a;
                while (i < count) { row[i] = tail_color; i++; }
                return;
            }
            if (a0 == 255 && da == 0) {
                int32_t r0_16 = (r0 << 16) + 32768;
                int32_t g0_16 = (g0 << 16) + 32768;
                int32_t b0_16 = (b0 << 16) + 32768;
                for (int32_t i = 0; i < count; i++) {
                    if (tq <= 0) row[i] = pre_a;
                    else if (tq >= 16777216) row[i] = pre_b;
                    else {
                        int32_t s = (tq + 128) >> 8;
                        uint32_t rr = (uint32_t)((r0_16 + dr * s) >> 16);
                        uint32_t gg = (uint32_t)((g0_16 + dg * s) >> 16);
                        uint32_t bb = (uint32_t)((b0_16 + db * s) >> 16);
                        row[i] = 0xff000000u | (rr << 16) | (gg << 8) | bb;
                    }
                    tq += dtq;
                }
                return;
            }
            int32_t a0_16 = (a0 << 16) + 128;
            int32_t r0_16 = (r0 << 16) + 128;
            int32_t g0_16 = (g0 << 16) + 128;
            int32_t b0_16 = (b0 << 16) + 128;
            for (int32_t i = 0; i < count; i++) {
                if (tq <= 0) row[i] = pre_a;
                else if (tq >= 16777216) row[i] = pre_b;
                else {
                    int32_t s = (tq + 128) >> 8;
                    uint32_t aq8 = (uint32_t)((a0_16 + da * s) >> 8);
                    uint32_t rq8 = (uint32_t)((r0_16 + dr * s) >> 8);
                    uint32_t gq8 = (uint32_t)((g0_16 + dg * s) >> 8);
                    uint32_t bq8 = (uint32_t)((b0_16 + db * s) >> 8);
                    uint32_t aa = (aq8 + 128u) >> 8;
                    uint32_t af = (aq8 * 65793u + 32768u) >> 16;
                    uint32_t rr = (rq8 * af + 0x800000u) >> 24;
                    uint32_t gg = (gq8 * af + 0x800000u) >> 24;
                    uint32_t bb = (bq8 * af + 0x800000u) >> 24;
                    row[i] = (aa << 24) | (rr << 16) | (gg << 8) | bb;
                }
                tq += dtq;
            }
            return;
        }
        float v = ink->c * ((float)y + 0.5f);
        for (int32_t i = 0; i < count; i++) {
            float t = ink->a * ((float)(x + i) + 0.5f) + v + ink->e;
            row[i] = roman_interpolate(a, b, t > 0.0f ? (t < 1.0f ? t : 1.0f) : 0.0f);
        }
        return;
    }
    for (int32_t i = 0; i < count; i++) {
        row[i] = roman_ink_sample(ink, (float)(x + i) + 0.5f, (float)y + 0.5f);
    }
}

void ROMAN_SCALAR_FN(sample_strip_ramp)(const RomanInk *ink, uint32_t *ramp, uint32_t *row,
                                        int32_t x, int32_t y, int32_t count) {
    if (count <= 0) return;
    if (roman_image_valid(&ink->texture)) {
        float fy = (float)y + 0.5f;
        roman_image_sample_affine_at(&ink->texture, row, x, count,
            ink->a * 0.5f + ink->c * fy + ink->e,
            ink->b * 0.5f + ink->d * fy + ink->f,
            ink->a, ink->b, ink->nearest, ink->color >> 24);
        return;
    }
    if (ink->stop_count == 0u) {
        for (int32_t i = 0; i < count; i++) row[i] = ink->color;
        return;
    }
    if (ink->conic && ramp != NULL) {
        float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
        float u = ink->a * fx + ink->c * fy + ink->e;
        float v = ink->b * fx + ink->d * fy + ink->f;
        float du = ink->a, dv = ink->b;
        uint8_t spread = ink->spread;
        bool dither = ink->dither;
        bool seam_aa = (spread == 0u && ramp[0] != ramp[512]);
        float step_r = 0.0f;
        if (seam_aa) {
            float s2 = du * du + dv * dv + ink->c * ink->c + ink->d * ink->d;
            step_r = __builtin_sqrtf(s2 * 0.5f) * 0.15915494f;
        }
        for (int32_t i = 0; i < count; i++) {
            float t = conic_t(u, v, ink->fx, ink->fy);
            float bias = dither ? (((float)roman_bayer4(x + i, y) + 0.5f) * 0.0625f) : 0.5f;
            uint32_t col = roman_ramp_lookup_dither(ramp, t, spread, bias);
            if (seam_aa && t >= 0.0f && t <= 1.0f) {
                float r2 = u * u + v * v;
                if (r2 > 1e-6f) {
                    float sw = step_r / __builtin_sqrtf(r2);
                    if (sw > 0.125f) sw = 0.125f;
                    float hw = sw * 0.5f;
                    if (t < hw || t > 1.0f - hw) {
                        float w_start = t < hw ? (0.5f + t / sw) : (0.5f - (1.0f - t) / sw);
                        uint32_t f0 = (uint32_t)(w_start * 255.0f + 0.5f);
                        if (f0 > 255u) f0 = 255u;
                        col = roman_scale(ramp[0], f0) + roman_scale(ramp[512], 255u - f0);
                    }
                }
            }
            row[i] = col;
            u += du; v += dv;
        }
        return;
    }
    if (ink->radial && ramp != NULL) {
        float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
        float u = ink->a * fx + ink->c * fy + ink->e - ink->fx;
        float v = ink->b * fx + ink->d * fy + ink->f - ink->fy;
        float du = ink->a, dv = ink->b;
        uint8_t spread = ink->spread;
        bool dither = ink->dither;
        if (ink->fx == 0.0f && ink->fy == 0.0f && ink->fr >= 0.0f && ink->fr < 1.0f) {
            if (ink->fr == 0.0f) {
                if (dv == 0.0f) {
                    float v2 = v * v;
                    if (spread == 0u && !dither) {
                        for (int32_t i = 0; i < count; i++) {
                            float d2 = u * u + v2;
                            row[i] = d2 >= 1.0f ? ramp[512] : ramp[(int32_t)(__builtin_sqrtf(d2) * 512.0f + 0.5f)];
                            u += du;
                        }
                        return;
                    }
                    for (int32_t i = 0; i < count; i++) {
                        float bias = dither ? (((float)roman_bayer4(x + i, y) + 0.5f) * 0.0625f) : 0.5f;
                        row[i] = roman_ramp_lookup_dither(ramp, __builtin_sqrtf(u * u + v2), spread, bias);
                        u += du;
                    }
                    return;
                }
                for (int32_t i = 0; i < count; i++) {
                    float bias = dither ? (((float)roman_bayer4(x + i, y) + 0.5f) * 0.0625f) : 0.5f;
                    row[i] = roman_ramp_lookup_dither(ramp, __builtin_sqrtf(u * u + v * v), spread, bias);
                    u += du; v += dv;
                }
                return;
            }
            float fr = ink->fr, inv_dr = 1.0f / (1.0f - fr), fr2 = fr * fr;
            if (spread == 0u && !dither) {
                if (dv == 0.0f) {
                    float v2 = v * v;
                    for (int32_t i = 0; i < count; i++) {
                        float d2 = u * u + v2;
                        if (d2 <= fr2) row[i] = ramp[0];
                        else if (d2 >= 1.0f) row[i] = ramp[512];
                        else row[i] = ramp[(int32_t)(((__builtin_sqrtf(d2) - fr) * inv_dr) * 512.0f + 0.5f)];
                        u += du;
                    }
                    return;
                }
                for (int32_t i = 0; i < count; i++) {
                    float d2 = u * u + v * v;
                    if (d2 <= fr2) row[i] = ramp[0];
                    else if (d2 >= 1.0f) row[i] = ramp[512];
                    else row[i] = ramp[(int32_t)(((__builtin_sqrtf(d2) - fr) * inv_dr) * 512.0f + 0.5f)];
                    u += du; v += dv;
                }
                return;
            }
            for (int32_t i = 0; i < count; i++) {
                float t = (__builtin_sqrtf(u * u + v * v) - fr) * inv_dr;
                float bias = dither ? (((float)roman_bayer4(x + i, y) + 0.5f) * 0.0625f) : 0.5f;
                row[i] = roman_ramp_lookup_dither(ramp, t, spread, bias);
                u += du; v += dv;
            }
            return;
        }
        float dr = 1.0f - ink->fr;
        float a = ink->fx * ink->fx + ink->fy * ink->fy - dr * dr;
        if (ink->fr >= 0.0f && ink->fr < 1.0f && a < -1e-5f) {
            float inv_a = 1.0f / a;
            float fr2 = ink->fr * ink->fr;
            float b = u * ink->fx + v * ink->fy - ink->fr * dr;
            float db = du * ink->fx + dv * ink->fy;
            if (spread == 0u && !dither) {
                if (dv == 0.0f) {
                    float v2_fr2 = v * v - fr2;
                    for (int32_t i = 0; i < count; i++) {
                        float c = u * u + v2_fr2;
                        float det = b * b - a * c;
                        float t = (-b - __builtin_sqrtf(det > 0.0f ? det : 0.0f)) * inv_a;
                        float ct = t <= 0.0f ? 0.0f : (t >= 1.0f ? 1.0f : t);
                        row[i] = ramp[(int32_t)(ct * 512.0f + 0.5f)];
                        u += du; b += db;
                    }
                    return;
                }
                for (int32_t i = 0; i < count; i++) {
                    float c = u * u + v * v - fr2;
                    float det = b * b - a * c;
                    float t = (-b - __builtin_sqrtf(det > 0.0f ? det : 0.0f)) * inv_a;
                    float ct = t <= 0.0f ? 0.0f : (t >= 1.0f ? 1.0f : t);
                    row[i] = ramp[(int32_t)(ct * 512.0f + 0.5f)];
                    u += du; v += dv; b += db;
                }
                return;
            }
            for (int32_t i = 0; i < count; i++) {
                float c = u * u + v * v - fr2;
                float det = b * b - a * c;
                float t = (-b - __builtin_sqrtf(det > 0.0f ? det : 0.0f)) * inv_a;
                float bias = dither ? (((float)roman_bayer4(x + i, y) + 0.5f) * 0.0625f) : 0.5f;
                row[i] = roman_ramp_lookup_dither(ramp, t, spread, bias);
                u += du; v += dv; b += db;
            }
            return;
        }
    }
    if (!ink->radial && !ink->conic && ramp != NULL) {
        float t_base = ink->a * 0.5f + ink->c * ((float)y + 0.5f) + ink->e;
        float dt = ink->a;
        if (t_base >= -16384.0f && t_base <= 16384.0f && dt >= -4096.0f && dt <= 4096.0f) {
            double tb = (double)t_base * 16777216.0;
            double ds = (double)dt * 16777216.0;
            int64_t tq0 = (int64_t)(tb + (tb >= 0.0 ? 0.5 : -0.5));
            int64_t dtq = (int64_t)(ds + (ds >= 0.0 ? 0.5 : -0.5));
            int64_t tq = tq0 + (int64_t)x * dtq;
            if (ink->dither) {
                for (int32_t i = 0; i < count; i++) {
                    int64_t bias = ((int64_t)roman_bayer4(x + i, y) * 2 + 1) << 10;
                    int64_t v = tq;
                    if (ink->spread == 0u) {
                        v = v < 0 ? 0 : (v > 16777216 ? 16777216 : v);
                    } else if (ink->spread == 2u) {
                        v = v & 16777215;
                    } else {
                        int64_t f = v & 16777215;
                        v = ((v >> 24) & 1) != 0 ? 16777216 - f : f;
                    }
                    int32_t idx = (int32_t)((v + bias) >> 15);
                    row[i] = ramp[idx > 512 ? 512 : idx];
                    tq += dtq;
                }
                return;
            }
            if (ink->spread == 0u) {
                for (int32_t i = 0; i < count; i++) {
                    int64_t c = tq < 0 ? 0 : (tq > 16777216 ? 16777216 : tq);
                    row[i] = ramp[(int32_t)((c + 16384) >> 15)];
                    tq += dtq;
                }
                return;
            }
            if (ink->spread == 2u) {
                for (int32_t i = 0; i < count; i++) {
                    int64_t f = tq & 16777215;
                    row[i] = ramp[(int32_t)((f + 16384) >> 15)];
                    tq += dtq;
                }
                return;
            }
            for (int32_t i = 0; i < count; i++) {
                int64_t f = tq & 16777215;
                int64_t u = ((tq >> 24) & 1) != 0 ? 16777216 - f : f;
                row[i] = ramp[(int32_t)((u + 16384) >> 15)];
                tq += dtq;
            }
            return;
        }
    }
    roman_sample_strip(ink, row, x, y, count);
}

#endif /* !ROMAN_LITE */
