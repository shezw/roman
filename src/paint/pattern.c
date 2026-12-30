/*
 * Roman — Normalized Device-to-Texture Pattern Sampling
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

static int32_t roman_cut(const double *src, int32_t n, double *dst, double a, double b, double c) {
    if (n == 0) return 0;
    int32_t count = 0;
    double x = src[n - 2], y = src[n - 1];
    double d = a * x + b * y + c;
    for (int32_t i = 0; i < n; i += 2) {
        double u = src[i], v = src[i + 1];
        double t = a * u + b * v + c;
        if ((d < 0.0) != (t < 0.0)) {
            double f = d / (d - t);
            dst[count]     = x + f * (u - x);
            dst[count + 1] = y + f * (v - y);
            count += 2;
        }
        if (t >= 0.0) {
            dst[count]     = u;
            dst[count + 1] = v;
            count += 2;
        }
        x = u; y = v; d = t;
    }
    return count;
}

static uint32_t roman_extent(const double *m, double u, double v, uint32_t repeat) {
    double p[16], q[16];
    p[0] = -0.5; p[1] = -0.5; p[2] = 0.5; p[3] = -0.5;
    p[4] =  0.5; p[5] =  0.5; p[6] = -0.5; p[7] = 0.5;
    int32_t n = 8;
    if ((repeat & 1u) == 0u) {
        n = roman_cut(p, n, q, m[0], m[2], u);
        n = roman_cut(q, n, p, -m[0], -m[2], 1.0 - u);
    }
    if ((repeat & 2u) == 0u) {
        n = roman_cut(p, n, q, m[1], m[3], v);
        n = roman_cut(q, n, p, -m[1], -m[3], 1.0 - v);
    }
    double sum = 0.0;
    for (int32_t i = 2; i + 2 < n; i += 2) {
        sum += (p[i] - p[0]) * (p[i + 3] - p[1]) - (p[i + 1] - p[1]) * (p[i + 2] - p[0]);
    }
    return sum <= 0.0 ? 0u : (uint32_t)(sum * 127.5 + 0.5);
}

static inline uint32_t roman_q8_pair(uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                                     uint32_t fx, uint32_t fy) {
    const uint32_t m = 0x00ff00ffu;
    uint32_t ifx = 256u - fx, ify = 256u - fy;
    uint32_t top = (a & m) * ifx + (b & m) * fx;
    uint32_t bot = (c & m) * ifx + (d & m) * fx;
    uint32_t lo = (top & 65535u) * ify + (bot & 65535u) * fy + 32768u;
    uint32_t hi = (top >> 16) * ify + (bot >> 16) * fy + 32768u;
    return (lo >> 16) | ((hi >> 16) << 16);
}

static inline uint32_t roman_sample4_q8(uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                                        uint32_t fx, uint32_t fy) {
    return roman_q8_pair(a, b, c, d, fx, fy) |
           (roman_q8_pair(a >> 8, b >> 8, c >> 8, d >> 8, fx, fy) << 8);
}

#if defined(ROMAN_NEON) && defined(__aarch64__)
uint32_t roman_scalar_sample4(uint32_t a, uint32_t b, uint32_t c, uint32_t d, float dx, float dy)
#else
uint32_t roman_sample4(uint32_t a, uint32_t b, uint32_t c, uint32_t d, float dx, float dy)
#endif
{
    uint32_t fx = (uint32_t)(dx * 256.0f + 0.5f);
    uint32_t fy = (uint32_t)(dy * 256.0f + 0.5f);
    return roman_sample4_q8(a, b, c, d, fx, fy);
}

static uint32_t roman_texel(const uint32_t *src, size_t w, size_t h, size_t pitch,
                            double u, double v, bool smooth) {
    double shift = smooth ? 0.5 : 0.0;
    double x = (u - __builtin_floor(u)) * (double)w - shift;
    double y = (v - __builtin_floor(v)) * (double)h - shift;
    if (x < 0.0) x += (double)w;
    if (y < 0.0) y += (double)h;
    size_t i = x >= (double)w ? 0u : (size_t)x;
    size_t j = y >= (double)h ? 0u : (size_t)y;
    if (!smooth) return src[j * pitch + i];
    size_t r = i + 1u == w ? 0u : i + 1u;
    size_t b = j + 1u == h ? 0u : j + 1u;
    uint32_t fx = (uint32_t)((x - (double)i) * 256.0 + 0.5);
    uint32_t fy = (uint32_t)((y - (double)j) * 256.0 + 0.5);
    return roman_sample4_q8(src[j * pitch + i], src[j * pitch + r],
                            src[b * pitch + i], src[b * pitch + r], fx, fy);
}

static inline int32_t roman_wrap_q16(int32_t t, int32_t limit) {
    if (t < 0) {
        t += limit;
        if (t < 0) { t %= limit; if (t < 0) t += limit; }
    } else if (t >= limit) {
        t -= limit;
        if (t >= limit) t %= limit;
    }
    return t;
}

void roman_pattern_row(uint32_t *dst, int32_t count, uint32_t *src, size_t w, size_t h,
                       size_t pitch, double *m, double x, double y,
                       uint32_t repeat, bool smooth, uint32_t opacity) {
    bool rx = (repeat & 1u) != 0u;
    bool ry = (repeat & 2u) != 0u;
    double du = (__builtin_fabs(m[0]) + __builtin_fabs(m[2])) * 0.5;
    double dv = (__builtin_fabs(m[1]) + __builtin_fabs(m[3])) * 0.5;
    double px0 = x + 0.5, py = y + 0.5;
    double u = px0 * m[0] + py * m[2] + m[4];
    double v = px0 * m[1] + py * m[3] + m[5];
    double step_u = m[0], step_v = m[1];
    double wf = (double)w, hf = (double)h;
    if (w <= 16384u && h <= 16384u &&
        __builtin_fabs(step_u) * wf < 16384.0 && __builtin_fabs(step_v) * hf < 16384.0) {
        int32_t w16 = (int32_t)w << 16;
        int32_t h16 = (int32_t)h << 16;
        double shift = smooth ? 0.5 : 0.0;
        double tx0 = (u - __builtin_floor(u)) * wf - shift;
        double ty0 = (v - __builtin_floor(v)) * hf - shift;
        int32_t tx = roman_wrap_q16((int32_t)(tx0 * 65536.0 + (tx0 >= 0.0 ? 0.5 : -0.5)), w16);
        int32_t ty = roman_wrap_q16((int32_t)(ty0 * 65536.0 + (ty0 >= 0.0 ? 0.5 : -0.5)), h16);
        double dtx_f = step_u * wf * 65536.0;
        double dty_f = step_v * hf * 65536.0;
        int32_t dtx = (int32_t)(dtx_f + (dtx_f >= 0.0 ? 0.5 : -0.5));
        int32_t dty = (int32_t)(dty_f + (dty_f >= 0.0 ? 0.5 : -0.5));
        if (rx && ry) {
            for (int32_t i = 0; i < count; i++) {
                uint32_t alpha = dst[i] >> 24;
                if (alpha != 0u) {
                    size_t ix = (size_t)(tx >> 16);
                    size_t iy = (size_t)(ty >> 16);
                    uint32_t color = src[iy * pitch + ix];
                    if (smooth) {
                        size_t r = ix + 1u == w ? 0u : ix + 1u;
                        size_t b = iy + 1u == h ? 0u : iy + 1u;
                        uint32_t fx = (uint32_t)(((tx & 65535) + 128) >> 8);
                        uint32_t fy = (uint32_t)(((ty & 65535) + 128) >> 8);
                        color = roman_sample4_q8(color, src[iy * pitch + r], src[b * pitch + ix], src[b * pitch + r], fx, fy);
                    }
                    uint32_t c = opacity == 255u ? color : roman_scale(color, opacity);
                    dst[i] = alpha == 255u ? c : roman_scale(c, alpha);
                }
                tx = roman_wrap_q16(tx + dtx, w16);
                ty = roman_wrap_q16(ty + dty, h16);
            }
            return;
        }
        double u_lo = -du, u_hi = 1.0 + du;
        double v_lo = -dv, v_hi = 1.0 + dv;
        for (int32_t i = 0; i < count; i++) {
            uint32_t alpha = dst[i] >> 24;
            if (alpha != 0u) {
                if ((!rx && (u <= u_lo || u >= u_hi)) || (!ry && (v <= v_lo || v >= v_hi))) {
                    dst[i] = 0u;
                } else {
                    uint32_t scale = opacity;
                    if ((!rx && (u - du < 0.0 || u + du > 1.0)) || (!ry && (v - dv < 0.0 || v + dv > 1.0))) {
                        scale = (opacity * roman_extent(m, u, v, repeat) + 127u) / 255u;
                    }
                    size_t ix = (size_t)(tx >> 16);
                    size_t iy = (size_t)(ty >> 16);
                    uint32_t color = src[iy * pitch + ix];
                    if (smooth) {
                        size_t r = ix + 1u == w ? 0u : ix + 1u;
                        size_t b = iy + 1u == h ? 0u : iy + 1u;
                        uint32_t fx = (uint32_t)(((tx & 65535) + 128) >> 8);
                        uint32_t fy = (uint32_t)(((ty & 65535) + 128) >> 8);
                        color = roman_sample4_q8(color, src[iy * pitch + r], src[b * pitch + ix], src[b * pitch + r], fx, fy);
                    }
                    uint32_t c = scale == 255u ? color : roman_scale(color, scale);
                    dst[i] = alpha == 255u ? c : roman_scale(c, alpha);
                }
            }
            u += step_u; v += step_v;
            tx = roman_wrap_q16(tx + dtx, w16);
            ty = roman_wrap_q16(ty + dty, h16);
        }
        return;
    }
    for (int32_t i = 0; i < count; i++) {
        uint32_t alpha = dst[i] >> 24;
        if (alpha == 0u) { u += step_u; v += step_v; continue; }
        if ((!rx && (u + du <= 0.0 || u - du >= 1.0)) || (!ry && (v + dv <= 0.0 || v - dv >= 1.0))) {
            dst[i] = 0u;
            u += step_u; v += step_v;
            continue;
        }
        uint32_t scale = opacity;
        if ((!rx && (u - du < 0.0 || u + du > 1.0)) || (!ry && (v - dv < 0.0 || v + dv > 1.0))) {
            scale = (opacity * roman_extent(m, u, v, repeat) + 127u) / 255u;
        }
        uint32_t color = roman_texel(src, w, h, pitch, u, v, smooth);
        dst[i] = roman_scale(roman_scale(color, scale), alpha);
        u += step_u; v += step_v;
    }
}

#endif /* !ROMAN_LITE */
