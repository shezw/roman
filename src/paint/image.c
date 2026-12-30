/*
 * Roman — Image Sampling (Nearest, Bilinear Q24, Box-Area, Mitchell-Netravali Bicubic)
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

static float mitchell_eval(float x) {
    float ax = x < 0.0f ? -x : x;
    float x2 = ax * ax;
    float x3 = x2 * ax;
    if (ax < 1.0f) return (7.0f * x3 - 12.0f * x2 + 16.0f / 3.0f) * (1.0f / 6.0f);
    if (ax < 2.0f) return (-(7.0f / 3.0f) * x3 + 12.0f * x2 - 20.0f * ax + 32.0f / 3.0f) * (1.0f / 6.0f);
    return 0.0f;
}

static void mitchell_weights(float t, int32_t w[4]) {
    float f0 = mitchell_eval(t + 1.0f) * 4096.0f;
    float f1 = mitchell_eval(t) * 4096.0f;
    float f2 = mitchell_eval(1.0f - t) * 4096.0f;
    float f3 = mitchell_eval(2.0f - t) * 4096.0f;
    w[0] = (int32_t)(f0 + (f0 >= 0.0f ? 0.5f : -0.5f));
    w[1] = (int32_t)(f1 + (f1 >= 0.0f ? 0.5f : -0.5f));
    w[2] = (int32_t)(f2 + (f2 >= 0.0f ? 0.5f : -0.5f));
    w[3] = (int32_t)(f3 + (f3 >= 0.0f ? 0.5f : -0.5f));
    w[1] += 4096 - (w[0] + w[1] + w[2] + w[3]);
}

typedef struct {
    int32_t a, b;
    uint32_t weight;
} RomanPhase;

static void phase_set(RomanPhase *p, float at, int32_t limit, bool nearest) {
    float t = nearest ? at : at - 0.5f;
    if (t <= 0.0f) t = 0.0f;
    if (t >= (float)(limit - 1)) t = (float)(limit - 1);
    p->a = (int32_t)t;
    p->weight = nearest ? 0u : (uint32_t)((t - (float)p->a) * 128.0f);
    p->b = p->weight == 0u ? p->a : p->a + 1;
}

ROMAN_INTERNAL bool roman_image_attach(RomanImage *img, uint32_t *pixels, size_t len,
                                       int32_t width, int32_t height, int32_t stride_pixels) {
    img->width = 0;
    img->height = 0;
    img->pixels = NULL;
    img->pixel_len = 0u;
    img->stride = 0u;
    if (pixels == NULL || width <= 0 || height <= 0 || stride_pixels < width ||
        width > 1048576 || height > 1048576) return false;
    uint64_t needed = (uint64_t)(height - 1) * (uint64_t)stride_pixels + (uint64_t)width;
    if (needed > (uint64_t)len) return false;
    img->pixels = pixels;
    img->pixel_len = len;
    img->stride = (size_t)stride_pixels;
    img->width = width;
    img->height = height;
    return true;
}

ROMAN_INTERNAL uint32_t roman_image_sample(const RomanImage *img, float x, float y, bool nearest) {
    if (!roman_image_valid(img)) return 0u;
    RomanPhase u, v;
    phase_set(&u, x, img->width, nearest);
    phase_set(&v, y, img->height, nearest);
    size_t a = (size_t)v.a * img->stride;
    size_t b = (size_t)v.b * img->stride;
    size_t l = (size_t)u.a;
    size_t r = (size_t)u.b;
    return roman_bilinear(img->pixels[a + l], img->pixels[a + r],
                          img->pixels[b + l], img->pixels[b + r], u.weight, v.weight);
}

static void image_sample_q24(const RomanImage *img, uint32_t *out, int32_t count,
                             int64_t uq_in, int64_t vq_in, int64_t duq, int64_t dvq,
                             bool nearest, uint32_t opacity) {
    if (!roman_image_valid(img) || count <= 0) return;
    if (opacity == 0u) {
        for (int32_t i = 0; i < count; i++) out[i] = 0u;
        return;
    }
    int64_t max_u = (int64_t)(img->width - 1) << 24;
    int64_t max_v = (int64_t)(img->height - 1) << 24;
    int64_t uq = uq_in, vq = vq_in;
    if (nearest) {
        for (int32_t i = 0; i < count; i++) {
            int64_t cu = uq < 0 ? 0 : (uq > max_u ? max_u : uq);
            int64_t cv = vq < 0 ? 0 : (vq > max_v ? max_v : vq);
            uint32_t p = img->pixels[(size_t)(cv >> 24) * img->stride + (size_t)(cu >> 24)];
            out[i] = opacity == 255u ? p : roman_scale(p, opacity);
            uq += duq; vq += dvq;
        }
        return;
    }
    if (dvq == 0) {
        int64_t cv = vq < 0 ? 0 : (vq > max_v ? max_v : vq);
        size_t iy = (size_t)(cv >> 24);
        uint32_t fy = (uint32_t)((cv >> 17) & 127);
        const uint32_t *row0 = &img->pixels[iy * img->stride];
        const uint32_t *row1 = &img->pixels[(fy == 0u ? iy : iy + 1u) * img->stride];
        if (fy == 0u) {
            const uint32_t m = 0x00ff00ffu;
            for (int32_t i = 0; i < count; i++) {
                int64_t cu = uq < 0 ? 0 : (uq > max_u ? max_u : uq);
                size_t ix = (size_t)(cu >> 24);
                uint32_t fx = (uint32_t)((cu >> 17) & 127);
                uint32_t p = row0[ix];
                if (fx != 0u) {
                    uint32_t ifx = 128u - fx;
                    uint32_t q = row0[ix + 1u];
                    uint32_t lo = (((p & m) * ifx + (q & m) * fx) >> 7) & m;
                    uint32_t hi = ((((p >> 8) & m) * ifx + ((q >> 8) & m) * fx) >> 7) & m;
                    p = lo | (hi << 8);
                }
                out[i] = opacity == 255u ? p : roman_scale(p, opacity);
                uq += duq;
            }
            return;
        }
        for (int32_t i = 0; i < count; i++) {
            int64_t cu = uq < 0 ? 0 : (uq > max_u ? max_u : uq);
            size_t ix = (size_t)(cu >> 24);
            uint32_t fx = (uint32_t)((cu >> 17) & 127);
            size_t ix1 = fx == 0u ? ix : ix + 1u;
            uint32_t p = roman_bilinear(row0[ix], row0[ix1], row1[ix], row1[ix1], fx, fy);
            out[i] = opacity == 255u ? p : roman_scale(p, opacity);
            uq += duq;
        }
        return;
    }
    for (int32_t i = 0; i < count; i++) {
        int64_t cu = uq < 0 ? 0 : (uq > max_u ? max_u : uq);
        int64_t cv = vq < 0 ? 0 : (vq > max_v ? max_v : vq);
        size_t ix = (size_t)(cu >> 24);
        size_t iy = (size_t)(cv >> 24);
        uint32_t fx = (uint32_t)((cu >> 17) & 127);
        uint32_t fy = (uint32_t)((cv >> 17) & 127);
        size_t ix1 = fx == 0u ? ix : ix + 1u;
        size_t r0 = iy * img->stride;
        size_t r1 = (fy == 0u ? iy : iy + 1u) * img->stride;
        uint32_t p = roman_bilinear(img->pixels[r0 + ix], img->pixels[r0 + ix1],
                                    img->pixels[r1 + ix], img->pixels[r1 + ix1], fx, fy);
        out[i] = opacity == 255u ? p : roman_scale(p, opacity);
        uq += duq; vq += dvq;
    }
}

ROMAN_INTERNAL void roman_image_sample_affine_at(const RomanImage *img, uint32_t *out, int32_t x,
                                                 int32_t count, float u_base, float v_base,
                                                 float du, float dv, bool nearest, uint32_t opacity) {
    if (!roman_image_valid(img) || count <= 0) return;
    double su_f = (double)u_base - (nearest ? 0.0 : 0.5);
    double sv_f = (double)v_base - (nearest ? 0.0 : 0.5);
    double du_f = (double)du;
    double dv_f = (double)dv;
    if (su_f >= -1048576.0 && su_f <= 1048576.0 && sv_f >= -1048576.0 && sv_f <= 1048576.0 &&
        du_f >= -16384.0 && du_f <= 16384.0 && dv_f >= -16384.0 && dv_f <= 16384.0) {
        double u0s = su_f * 16777216.0;
        double v0s = sv_f * 16777216.0;
        double dus = du_f * 16777216.0;
        double dvs = dv_f * 16777216.0;
        int64_t uq0 = (int64_t)(u0s + (u0s >= 0.0 ? 0.5 : -0.5));
        int64_t vq0 = (int64_t)(v0s + (v0s >= 0.0 ? 0.5 : -0.5));
        int64_t duq = (int64_t)(dus + (dus >= 0.0 ? 0.5 : -0.5));
        int64_t dvq = (int64_t)(dvs + (dvs >= 0.0 ? 0.5 : -0.5));
        image_sample_q24(img, out, count, uq0 + (int64_t)x * duq, vq0 + (int64_t)x * dvq,
                         duq, dvq, nearest, opacity);
        return;
    }
    float u0 = u_base + du * (float)x;
    float v0 = v_base + dv * (float)x;
    for (int32_t i = 0; i < count; i++) {
        uint32_t p = roman_image_sample(img, u0 + du * (float)i, v0 + dv * (float)i, nearest);
        out[i] = opacity == 255u ? p : roman_scale(p, opacity);
    }
}

ROMAN_INTERNAL void roman_image_sample_scaled(const RomanImage *img, uint32_t *out, int32_t x, int32_t y,
                                              int32_t count, float r_left, float r_top, float w, float h,
                                              bool nearest, uint32_t opacity) {
    if (!roman_image_valid(img) || count <= 0) return;
    float sx = (float)img->width / w;
    float sy = (float)img->height / h;
    double sx_d = (double)sx;
    double sy_d = (double)sy;
    int32_t x0 = (int32_t)r_left;
    if ((float)x0 > r_left) x0--;
    double frac_x = (double)x0 + 0.5 - (double)r_left;
    double u_base = frac_x * sx_d - (nearest ? 0.0 : 0.5);
    double v_at = ((double)y + 0.5 - (double)r_top) * sy_d - (nearest ? 0.0 : 0.5);
    if (u_base >= -1048576.0 && u_base <= 1048576.0 && v_at >= -1048576.0 && v_at <= 1048576.0 &&
        sx_d >= -16384.0 && sx_d <= 16384.0) {
        double u0s = u_base * 16777216.0;
        double v0s = v_at * 16777216.0;
        double dus = sx_d * 16777216.0;
        int64_t uq0 = (int64_t)(u0s + (u0s >= 0.0 ? 0.5 : -0.5));
        int64_t vq0 = (int64_t)(v0s + (v0s >= 0.0 ? 0.5 : -0.5));
        int64_t duq = (int64_t)(dus + (dus >= 0.0 ? 0.5 : -0.5));
        image_sample_q24(img, out, count, uq0 + (int64_t)(x - x0) * duq, vq0,
                         duq, 0, nearest, opacity);
        return;
    }
    float v0 = ((float)y + 0.5f - r_top) * sy;
    for (int32_t i = 0; i < count; i++) {
        uint32_t p = roman_image_sample(img, ((float)(x + i) + 0.5f - r_left) * sx, v0, nearest);
        out[i] = opacity == 255u ? p : roman_scale(p, opacity);
    }
}

ROMAN_INTERNAL void roman_image_sample_area_row(const RomanImage *img, uint32_t *out, int32_t x, int32_t y,
                                                int32_t count, float r_left, float r_top, float w, float h,
                                                uint32_t opacity) {
    if (!roman_image_valid(img) || count <= 0 || !(w > 0.0f && h > 0.0f)) return;
    if (opacity == 0u) {
        for (int32_t i = 0; i < count; i++) out[i] = 0u;
        return;
    }
    float sx = (float)img->width / w;
    float sy = (float)img->height / h;
    const float tiny = 0.001f;
    float fy0 = ((float)y - r_top) * sy;
    float fy1 = ((float)(y + 1) - r_top) * sy;
    if (fy0 < 0.0f) fy0 = 0.0f;
    if (fy1 > (float)img->height) fy1 = (float)img->height;
    if (fy1 <= fy0) {
        fy1 = fy0 + tiny;
        if (fy1 > (float)img->height) { fy0 = (float)img->height - tiny; fy1 = (float)img->height; }
    }
    int32_t iy0 = (int32_t)fy0;
    if (iy0 < 0) iy0 = 0;
    int32_t iy1 = (int32_t)fy1;
    if ((float)iy1 < fy1) iy1++;
    if (iy1 > img->height) iy1 = img->height;
    if (iy1 <= iy0) {
        iy1 = iy0 < img->height ? iy0 + 1 : img->height;
        if (iy0 >= iy1 && iy0 > 0) iy0 = iy1 - 1;
    }
    float y_hi0 = (float)(iy0 + 1);
    float y_b0 = fy1 < y_hi0 ? fy1 : y_hi0;
    float y_cov0 = y_b0 - (fy0 > (float)iy0 ? fy0 : (float)iy0);
    uint32_t wy_first = y_cov0 <= 0.0f ? 0u : (y_cov0 >= 1.0f ? 256u : (uint32_t)(y_cov0 * 256.0f + 0.5f));
    uint32_t wy_last = 256u;
    if (iy1 - 1 > iy0) {
        float y_lo1 = (float)(iy1 - 1);
        float y_cov1 = (fy1 < (float)iy1 ? fy1 : (float)iy1) - (fy0 > y_lo1 ? fy0 : y_lo1);
        wy_last = y_cov1 <= 0.0f ? 0u : (y_cov1 >= 1.0f ? 256u : (uint32_t)(y_cov1 * 256.0f + 0.5f));
    }
    if (iy0 + 1 == iy1 && wy_first == 0u) wy_first = 256u;

    for (int32_t i = 0; i < count; i++) {
        float fx0 = ((float)(x + i) - r_left) * sx;
        float fx1 = ((float)(x + i + 1) - r_left) * sx;
        if (fx0 < 0.0f) fx0 = 0.0f;
        if (fx1 > (float)img->width) fx1 = (float)img->width;
        if (fx1 <= fx0) {
            fx1 = fx0 + tiny;
            if (fx1 > (float)img->width) { fx0 = (float)img->width - tiny; fx1 = (float)img->width; }
        }
        int32_t ix0 = (int32_t)fx0;
        if (ix0 < 0) ix0 = 0;
        int32_t ix1 = (int32_t)fx1;
        if ((float)ix1 < fx1) ix1++;
        if (ix1 > img->width) ix1 = img->width;
        if (ix1 <= ix0) {
            ix1 = ix0 < img->width ? ix0 + 1 : img->width;
            if (ix0 >= ix1 && ix0 > 0) ix0 = ix1 - 1;
        }
        float x_hi0 = (float)(ix0 + 1);
        float x_b0 = fx1 < x_hi0 ? fx1 : x_hi0;
        float x_cov0 = x_b0 - (fx0 > (float)ix0 ? fx0 : (float)ix0);
        uint32_t wx_first = x_cov0 <= 0.0f ? 0u : (x_cov0 >= 1.0f ? 256u : (uint32_t)(x_cov0 * 256.0f + 0.5f));
        uint32_t wx_last = 256u;
        if (ix1 - 1 > ix0) {
            float x_lo1 = (float)(ix1 - 1);
            float x_cov1 = (fx1 < (float)ix1 ? fx1 : (float)ix1) - (fx0 > x_lo1 ? fx0 : x_lo1);
            wx_last = x_cov1 <= 0.0f ? 0u : (x_cov1 >= 1.0f ? 256u : (uint32_t)(x_cov1 * 256.0f + 0.5f));
        }
        if (ix0 + 1 == ix1 && wx_first == 0u) wx_first = 256u;

        uint64_t sa = 0u, sr = 0u, sg = 0u, sb = 0u, wsum = 0u;
        for (int32_t py = iy0; py < iy1; py++) {
            uint32_t wy = (py == iy0) ? wy_first : ((py + 1 == iy1) ? wy_last : 256u);
            if (wy == 0u) continue;
            size_t row_off = (size_t)py * img->stride;
            uint64_t ra = 0u, rr = 0u, rg = 0u, rb = 0u, rw = 0u;
            if (wx_first > 0u) {
                uint32_t p = img->pixels[row_off + (size_t)ix0];
                ra += (uint64_t)((p >> 24) * wx_first);
                rr += (uint64_t)(((p >> 16) & 255u) * wx_first);
                rg += (uint64_t)(((p >> 8) & 255u) * wx_first);
                rb += (uint64_t)((p & 255u) * wx_first);
                rw += (uint64_t)wx_first;
            }
            if (ix0 + 2 < ix1) {
                uint32_t ma = 0u, mr = 0u, mg = 0u, mb = 0u;
                for (int32_t px = ix0 + 1; px < ix1 - 1; px++) {
                    uint32_t p = img->pixels[row_off + (size_t)px];
                    ma += p >> 24;
                    mr += (p >> 16) & 255u;
                    mg += (p >> 8) & 255u;
                    mb += p & 255u;
                }
                ra += (uint64_t)ma << 8;
                rr += (uint64_t)mr << 8;
                rg += (uint64_t)mg << 8;
                rb += (uint64_t)mb << 8;
                rw += (uint64_t)(ix1 - 2 - ix0) << 8;
            }
            if (ix1 - 1 > ix0 && wx_last > 0u) {
                uint32_t p = img->pixels[row_off + (size_t)(ix1 - 1)];
                ra += (uint64_t)((p >> 24) * wx_last);
                rr += (uint64_t)(((p >> 16) & 255u) * wx_last);
                rg += (uint64_t)(((p >> 8) & 255u) * wx_last);
                rb += (uint64_t)((p & 255u) * wx_last);
                rw += (uint64_t)wx_last;
            }
            sa += ra * (uint64_t)wy;
            sr += rr * (uint64_t)wy;
            sg += rg * (uint64_t)wy;
            sb += rb * (uint64_t)wy;
            wsum += rw * (uint64_t)wy;
        }
        if (wsum == 0u) { out[i] = 0u; continue; }
        uint64_t hsum = wsum >> 1;
        uint32_t aa = (uint32_t)((sa + hsum) / wsum);
        uint32_t ar = (uint32_t)((sr + hsum) / wsum);
        uint32_t ag = (uint32_t)((sg + hsum) / wsum);
        uint32_t ab = (uint32_t)((sb + hsum) / wsum);
        uint32_t avg = (aa << 24) | ((ar > aa ? aa : ar) << 16) |
                       ((ag > aa ? aa : ag) << 8) | (ab > aa ? aa : ab);
        out[i] = opacity == 255u ? avg : roman_scale(avg, opacity);
    }
}

ROMAN_INTERNAL void roman_image_sample_cubic_row(const RomanImage *img, uint32_t *out, int32_t x, int32_t y,
                                                 int32_t count, float r_left, float r_top, float w, float h,
                                                 uint32_t opacity) {
    if (!roman_image_valid(img) || count <= 0 || !(w > 0.0f && h > 0.0f)) return;
    if (opacity == 0u) {
        for (int32_t i = 0; i < count; i++) out[i] = 0u;
        return;
    }
    float sx = (float)img->width / w;
    float sy = (float)img->height / h;
    float vf = (((float)y + 0.5f - r_top) * sy) - 0.5f;
    int32_t iy = (int32_t)vf;
    if ((float)iy > vf) iy--;
    float fy = vf - (float)iy;
    int32_t wy[4];
    mitchell_weights(fy, wy);
    int32_t max_y = img->height - 1;
    int32_t max_x = img->width - 1;
    size_t rows[4];
    for (int32_t k = 0; k < 4; k++) {
        int32_t cy = iy + k - 1;
        if (cy < 0) cy = 0;
        if (cy > max_y) cy = max_y;
        rows[k] = (size_t)cy * img->stride;
    }
    for (int32_t i = 0; i < count; i++) {
        float uf = (((float)(x + i) + 0.5f - r_left) * sx) - 0.5f;
        int32_t ix = (int32_t)uf;
        if ((float)ix > uf) ix--;
        float fx = uf - (float)ix;
        int32_t wx[4];
        mitchell_weights(fx, wx);
        size_t cols[4];
        for (int32_t k = 0; k < 4; k++) {
            int32_t cx = ix + k - 1;
            if (cx < 0) cx = 0;
            if (cx > max_x) cx = max_x;
            cols[k] = (size_t)cx;
        }
        int32_t sa = 0, sr = 0, sg = 0, sb = 0;
        for (int32_t ky = 0; ky < 4; ky++) {
            size_t ro = rows[ky];
            int32_t ra = 0, rr = 0, rg = 0, rb = 0;
            for (int32_t kx = 0; kx < 4; kx++) {
                uint32_t p = img->pixels[ro + cols[kx]];
                int32_t wkx = wx[kx];
                ra += (int32_t)(p >> 24) * wkx;
                rr += (int32_t)((p >> 16) & 255u) * wkx;
                rg += (int32_t)((p >> 8) & 255u) * wkx;
                rb += (int32_t)(p & 255u) * wkx;
            }
            int32_t wky = wy[ky];
            sa += ((ra + 2048) >> 12) * wky;
            sr += ((rr + 2048) >> 12) * wky;
            sg += ((rg + 2048) >> 12) * wky;
            sb += ((rb + 2048) >> 12) * wky;
        }
        int32_t aa = (sa + 2048) >> 12;
        int32_t ar = (sr + 2048) >> 12;
        int32_t ag = (sg + 2048) >> 12;
        int32_t ab = (sb + 2048) >> 12;
        if (aa < 0) aa = 0;
        if (aa > 255) aa = 255;
        if (ar < 0) ar = 0;
        if (ar > aa) ar = aa;
        if (ag < 0) ag = 0;
        if (ag > aa) ag = aa;
        if (ab < 0) ab = 0;
        if (ab > aa) ab = aa;
        uint32_t col = ((uint32_t)aa << 24) | ((uint32_t)ar << 16) | ((uint32_t)ag << 8) | (uint32_t)ab;
        out[i] = opacity == 255u ? col : roman_scale(col, opacity);
    }
}

ROMAN_INTERNAL void roman_image_row(const RomanImage *img, uint32_t *dst, int32_t y,
                                    int32_t left, int32_t right, int32_t coverage_y,
                                    float x, float top, float w, float h, bool nearest, uint32_t opacity) {
    float sx = (float)img->width / w;
    float sy = (float)img->height / h;
    RomanPhase v;
    phase_set(&v, ((float)y + 0.5f - top) * sy, img->height, nearest);
    const uint32_t *a = &img->pixels[(size_t)v.a * img->stride];
    const uint32_t *b = &img->pixels[(size_t)v.b * img->stride];
    int32_t start = left >> 4;
    int32_t end = (right + 15) >> 4;
    if (sx == 1.0f && sy == 1.0f && coverage_y == 16 && (left & 15) == 0 && (right & 15) == 0 &&
        (float)(int32_t)x == x && (float)(int32_t)top == top) {
        roman_over_row(&dst[start], &a[start - (int32_t)x], end - start, opacity);
        return;
    }
    if (sx == 1.0f && coverage_y == 16 && (left & 15) == 0 && (right & 15) == 0 &&
        (float)(int32_t)x == x && opacity == 255u) {
        int32_t ox = (int32_t)x;
        for (int32_t i = start; i < end; i++) {
            uint32_t p = a[i - ox];
            uint32_t q = b[i - ox];
            if ((p | q) != 0u) {
                uint32_t color = roman_bilinear(p, p, q, q, 0u, v.weight);
                if (color != 0u) {
                    uint32_t inv = 255u - (color >> 24);
                    dst[i] = inv == 0u ? color : color + roman_scale(dst[i], inv);
                }
            }
        }
        return;
    }
    uint32_t buf[256];
    for (int32_t pos = start; pos < end; pos += 256) {
        int32_t n = end - pos < 256 ? end - pos : 256;
        roman_image_sample_scaled(img, buf, pos, y, n, x, top, w, h, nearest, opacity);
        for (int32_t k = 0; k < n; k++) {
            int32_t i = pos + k;
            int32_t l = i * 16 > left ? i * 16 : left;
            int32_t r = i * 16 + 16 < right ? i * 16 + 16 : right;
            roman_span(dst, i, i + 1, buf[k], (r - l) * coverage_y);
        }
    }
}

#endif /* !ROMAN_LITE */
