/*
 * Roman — Active-Edge Path Fill, Stroke, Multi-Operand & Nested Boolean Clip Rasterizer
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

static void fill_band(const RomanPathCore *path, int32_t left, int32_t right, int32_t top, int32_t bottom,
                      int32_t x, int32_t y, bool even_odd, int32_t *coverage) {
    int16_t delta[256];
    int32_t width = (right - x * 16) / 2;
    int32_t start = left > x * 16 ? (left - x * 16) / 2 : 0;
    for (int32_t sy = 1; sy < 16; sy += 2) {
        if (y * 16 + sy < top || y * 16 + sy >= bottom) continue;
        float row = (float)(y * 16 + sy) / 16.0f;
        uint32_t bits[8];
        for (int32_t k = 0; k < 8; k++) bits[k] = path->intersection ? 0xffffffffu : 0u;
        size_t i = 0u;
        while (i < path->count) {
            size_t begin = i;
            uint8_t rule = path->edges[i].rule;
            bool odd = rule == 0u ? even_odd : rule == 2u;
            for (int32_t k = 0; k < width; k++) delta[k] = 0;
            while (i < path->count) {
                RomanEdge e = path->edges[i];
                if (i != begin && e.rule != 0u) break;
                i++;
                if ((e.y <= row) == (e.v <= row)) continue;
                float at = e.x + (row - e.y) / (e.v - e.y) * (e.u - e.x);
                float col = (at - (float)x) * 8.0f;
                if (col > (float)width) continue;
                int32_t index = 0;
                if (col > 0.5f) {
                    index = (int32_t)col;
                    if (col - (float)index > 0.5f) index++;
                }
                if (index >= width) continue;
                if (e.y < e.v) delta[index]++; else delta[index]--;
            }
            int32_t winding = 0;
            for (int32_t k = 0; k < width; k++) {
                winding += delta[k];
                bool inside = odd ? (winding & 1) != 0 : winding != 0;
                uint32_t bit = 1u << (k & 31);
                if (path->intersection) {
                    if (!inside) bits[k >> 5] &= ~bit;
                } else if (inside) {
                    bits[k >> 5] |= bit;
                }
            }
        }
        for (int32_t k = start; k < width; k++) {
            if ((bits[k >> 5] & (1u << (k & 31))) != 0u) coverage[k >> 3] += 4;
        }
    }
}

static void stroke_band(const RomanPathCore *path, int32_t left, int32_t right, int32_t top, int32_t bottom,
                        int32_t x, int32_t y, float radius, bool flat, bool square, int32_t *coverage) {
    float r2 = radius * radius;
    float reach = square ? radius * 1.415f : radius;
    for (int32_t sy = 2; sy < 16; sy += 4) {
        if (y * 16 + sy < top || y * 16 + sy >= bottom) continue;
        float row = (float)(y * 16 + sy) / 16.0f;
        uint32_t hit[4] = {0u, 0u, 0u, 0u};
        for (size_t i = 0u; i < path->count; i++) {
            RomanEdge e = path->edges[i];
            if (e.implicit || (row + reach < e.y && row + reach < e.v) ||
                (row - reach > e.y && row - reach > e.v)) continue;
            float dx = e.u - e.x, dy = e.v - e.y;
            float d2 = dx * dx + dy * dy;
            float py = row - e.y;
            float l = (dx > 0.0f ? e.x : e.u) - reach;
            float r = (dx > 0.0f ? e.u : e.x) + reach;
            if (!(r >= (float)x && l <= (float)(x + 32))) continue;
            int32_t k = (int32_t)((l - (float)x) * 4.0f);
            if (k < 0) k = 0;
            for (; k < 128 && x * 16 + k * 4 + 2 < right; k++) {
                if (x * 16 + k * 4 + 2 < left) continue;
                float col = (float)(x * 16 + k * 4 + 2) / 16.0f;
                if (col > r) break;
                float px = col - e.x;
                float dot = px * dx + py * dy;
                if (d2 == 0.0f && (flat || square)) continue;
                if ((e.head == 1u && dot < 0.0f) || (e.tail && dot > d2)) {
                    if (square) {
                        float beyond = dot < 0.0f ? -dot : dot - d2;
                        float cross = px * dy - py * dx;
                        if (beyond * beyond <= r2 * d2 && cross * cross <= r2 * d2)
                            hit[k >> 5] |= 1u << (k & 31);
                        continue;
                    }
                    if (flat) continue;
                }
                float t = 0.0f;
                if (dot > 0.0f && d2 > 0.0f) t = dot >= d2 ? 1.0f : dot / d2;
                float u = px - t * dx, v = py - t * dy;
                if (u * u + v * v <= r2) hit[k >> 5] |= 1u << (k & 31);
            }
        }
        for (int32_t k = 0; k < 128; k++) {
            if ((hit[k >> 5] & (1u << (k & 31))) != 0u) coverage[k >> 2] += 16;
        }
    }
}

static inline void add_fill_delta(int16_t *delta, int32_t a, int32_t b) {
    if (a >= b) return;
    int32_t pa = a >> 3;
    int32_t pb = (b - 1) >> 3;
    if (pa == pb) {
        int16_t c = (int16_t)((b - a) * 4);
        delta[pa] = (int16_t)(delta[pa] + c);
        delta[pa + 1] = (int16_t)(delta[pa + 1] - c);
        return;
    }
    int16_t lc = (int16_t)((8 - (a & 7)) * 4);
    int16_t rc = (int16_t)((((b - 1) & 7) + 1) * 4);
    delta[pa]     = (int16_t)(delta[pa] + lc);
    delta[pa + 1] = (int16_t)(delta[pa + 1] + 32 - lc);
    delta[pb]     = (int16_t)(delta[pb] + rc - 32);
    delta[pb + 1] = (int16_t)(delta[pb + 1] - rc);
}

static bool ink_is_opaque(const RomanInk *ink) {
    if (roman_image_valid(&ink->texture) || ink->stop_count == 0u) return false;
    if (ink->radial && !(ink->fx == 0.0f && ink->fy == 0.0f && ink->fr >= 0.0f && ink->fr < 1.0f)) return false;
    for (size_t i = 0u; i < ink->stop_count; i++) {
        if ((ink->stops[i].color >> 24) != 255u) return false;
    }
    return true;
}

static void emit_cov_sampled(uint32_t *row, int32_t sx, int32_t y, int32_t ox, int32_t n,
                             const int16_t *cov, const RomanInk *ink, uint32_t *ramp) {
    uint32_t colors[256];
    int32_t i = 0;
    while (i < n) {
        while (i < n && cov[i] == 0) i++;
        if (i >= n) break;
        int32_t run_end = i + 1;
        while (run_end < n && cov[run_end] != 0) run_end++;
        if (ink->sample_fn != NULL) {
            ink->sample_fn((void *)ink, ramp, colors, sx + i, y, run_end - i);
        } else {
            roman_sample_strip_ramp(ink, ramp, colors, sx + i, y, run_end - i);
        }
        int32_t k = i;
        while (k < run_end) {
            int16_t c = cov[k];
            if (c == 256) {
                int32_t j = k + 1;
                while (j < run_end && cov[j] == 256) j++;
                if (ink->over_fn != NULL && j - k >= 4) {
                    ink->over_fn(&row[sx + k - ox], &colors[k - i], j - k, 255u);
                } else {
                    roman_over_row(&row[sx + k - ox], &colors[k - i], j - k, 255u);
                }
                k = j;
            } else {
                roman_span(row, sx + k - ox, sx + k - ox + 1, colors[k - i], (int32_t)c);
                k++;
            }
        }
        i = run_end;
    }
}

static void emit_cov_solid(uint32_t *row, int32_t sx, int32_t ox, int32_t n,
                           const int16_t *cov, uint32_t color, RomanSpanFn span_fn) {
    if (color == 0u) return;
    int32_t i = 0;
    while (i < n) {
        int16_t c = cov[i];
        if (c == 0) { i++; continue; }
        if (c == 256) {
            int32_t j = i + 1;
            while (j < n && cov[j] == 256) j++;
            if (span_fn != NULL && j - i >= 4) {
                span_fn(row, sx + i - ox, sx + j - ox, color, 256);
            } else {
                roman_span(row, sx + i - ox, sx + j - ox, color, 256);
            }
            i = j;
        } else {
            roman_span(row, sx + i - ox, sx + i - ox + 1, color, (int32_t)c);
            i++;
        }
    }
}

static void emit_cov_strip(uint32_t *row, int32_t sx, int32_t y, int32_t ox, int32_t n,
                           const int16_t *cov, const RomanInk *ink, uint32_t *ramp) {
    if (!roman_image_valid(&ink->texture) && ink->stop_count == 0u) {
        emit_cov_solid(row, sx, ox, n, cov, ink->color, ink->span_fn);
    } else {
        emit_cov_sampled(row, sx, y, ox, n, cov, ink, ramp);
    }
}

static void emit_delta_strip(uint32_t *row, int32_t sx, int32_t y, int32_t ox,
                             int32_t min_p, int32_t max_p, int16_t *delta,
                             const RomanInk *ink, uint32_t *ramp, bool opaque_ink) {
    if (!roman_image_valid(&ink->texture) && ink->stop_count == 0u) {
        uint32_t color = ink->color;
        if (color == 0u) {
            for (int32_t p = min_p; p <= max_p + 1; p++) delta[p] = 0;
            return;
        }
        int32_t s = 0, p = min_p;
        while (p <= max_p) {
            s += (int32_t)delta[p];
            delta[p] = 0;
            if (s <= 0) { p++; continue; }
            if (s == 256) {
                int32_t j = p + 1;
                while (j <= max_p && delta[j] == 0) j++;
                if (ink->span_fn != NULL && j - p >= 4) {
                    ink->span_fn(row, sx + p - ox, sx + j - ox, color, 256);
                } else {
                    roman_span(row, sx + p - ox, sx + j - ox, color, 256);
                }
                p = j;
            } else {
                roman_span(row, sx + p - ox, sx + p - ox + 1, color, s);
                p++;
            }
        }
        delta[max_p + 1] = 0;
        return;
    }
    if (opaque_ink) {
        int32_t s = 0, p = min_p;
        while (p <= max_p) {
            s += (int32_t)delta[p];
            delta[p] = 0;
            if (s <= 0) { p++; continue; }
            if (s == 256) {
                int32_t j = p + 1;
                while (j <= max_p && delta[j] == 0) j++;
                if (ink->sample_fn != NULL) {
                    ink->sample_fn((void *)ink, ramp, &row[sx + p - ox], sx + p, y, j - p);
                } else {
                    roman_sample_strip_ramp(ink, ramp, &row[sx + p - ox], sx + p, y, j - p);
                }
                p = j;
            } else {
                uint32_t c = 0u;
                roman_sample_strip_ramp(ink, ramp, &c, sx + p, y, 1);
                roman_span(row, sx + p - ox, sx + p - ox + 1, c, s);
                p++;
            }
        }
        delta[max_p + 1] = 0;
        return;
    }
    int16_t cov[256];
    int32_t s = 0;
    int32_t n = max_p - min_p + 1;
    for (int32_t i = 0; i < n; i++) {
        s += (int32_t)delta[min_p + i];
        delta[min_p + i] = 0;
        cov[i] = (int16_t)s;
    }
    delta[max_p + 1] = 0;
    emit_cov_sampled(row, sx + min_p, y, ox, n, cov, ink, ramp);
}

static void raster_row_fallback(uint32_t *row, const RomanPathCore *path, const RomanInk *ink, uint32_t *ramp,
                                int32_t left, int32_t right, int32_t top, int32_t bottom,
                                int32_t x_start, int32_t x_end, int32_t y, int32_t ox,
                                bool even_odd, float width, bool flat) {
    for (int32_t x = x_start; x < x_end; x += 32) {
        int32_t coverage[32];
        for (int32_t i = 0; i < 32; i++) coverage[i] = 0;
        int32_t end = (x + 32) * 16 < right ? (x + 32) * 16 : right;
        if (width > 0.0f) {
            stroke_band(path, left, end, top, bottom, x, y, width * 0.5f, flat, ink->square, coverage);
        } else {
            fill_band(path, left, end, top, bottom, x, y, even_odd, coverage);
        }
        int16_t cov16[32];
        int32_t n = 0;
        while (n < 32 && (x + n) * 16 < end) {
            cov16[n] = (int16_t)coverage[n];
            n++;
        }
        emit_cov_strip(row, x, y, ox, n, cov16, ink, ramp);
    }
}

ROMAN_NOINLINE static void raster_fill_fast(uint32_t *pixels, size_t stride, const RomanPathCore *path,
                                            const RomanInk *ink, uint32_t *ramp,
                                            int32_t left, int32_t right, int32_t top, int32_t bottom,
                                            int32_t x_start, int32_t x_end, int32_t y_start, int32_t y_end,
                                            int32_t ox, int32_t oy, bool odd) {
    const float inv16 = 0.0625f;
    uint16_t band_idx[256], sub_band[256], act_idx[256];
    float act_slope[256];
    int16_t edge_y0[256], edge_y1[256];
    int32_t xs[256];
    int16_t delta[257] = {0};
    bool opaque_ink = ink_is_opaque(ink);
    bool y_in_i16 = (y_start >= -30000 && y_end <= 30000);
    bool cached = (path->count <= 256u && y_in_i16);
    bool can_band = (path->count <= 65535u && y_in_i16);
    int32_t band_n = 0;
    bool band_ok = false;
    if (cached) {
        for (size_t i = 0u; i < path->count; i++) {
            RomanEdge e = path->edges[i];
            if (e.y == e.v) continue;
            band_idx[band_n] = (uint16_t)i;
            act_slope[band_n] = (e.u - e.x) / (e.v - e.y);
            float ey0 = e.y < e.v ? e.y : e.v;
            float ey1 = e.y < e.v ? e.v : e.y;
            int32_t r0 = (int32_t)ey0; if ((float)r0 > ey0) r0--;
            int32_t r1 = (int32_t)ey1; if ((float)r1 > ey1) r1--;
            if (r0 < -32000) r0 = -32000;
            if (r1 > 32000) r1 = 32000;
            edge_y0[band_n] = (int16_t)r0;
            edge_y1[band_n] = (int16_t)r1;
            band_n++;
        }
        band_ok = true;
    }
    int32_t band_end = y_start;
    bool use_sub = cached && band_n > 32 && (y_end - y_start) >= 64;
    int32_t sub_end = y_start, sub_n = 0;
    for (int32_t y = y_start; y < y_end; y++) {
        if (use_sub && y >= sub_end) {
            sub_end = y + 32 < y_end ? y + 32 : y_end;
            sub_n = 0;
            int16_t s_y0 = (int16_t)y, s_y1 = (int16_t)(sub_end - 1);
            for (int32_t k = 0; k < band_n; k++) {
                if (edge_y1[k] < s_y0 || edge_y0[k] > s_y1) continue;
                sub_band[sub_n++] = (uint16_t)k;
            }
            if (sub_n == 0) { y = sub_end - 1; continue; }
        }
        if (!cached && y >= band_end) {
            band_end = y + 32 < y_end ? y + 32 : y_end;
            band_n = 0;
            band_ok = false;
            if (can_band) {
                float byf0 = (float)(y * 16 + 1) * inv16;
                float byf1 = (float)((band_end - 1) * 16 + 15) * inv16;
                band_ok = true;
                for (size_t i = 0u; i < path->count; i++) {
                    RomanEdge e = path->edges[i];
                    if ((e.y > byf1 && e.v > byf1) || (e.y <= byf0 && e.v <= byf0) || e.y == e.v) continue;
                    if (band_n >= 256) { band_ok = false; break; }
                    band_idx[band_n] = (uint16_t)i;
                    act_slope[band_n] = (e.u - e.x) / (e.v - e.y);
                    float ey0 = e.y < e.v ? e.y : e.v;
                    float ey1 = e.y < e.v ? e.v : e.y;
                    int32_t r0 = (int32_t)ey0; if ((float)r0 > ey0) r0--;
                    int32_t r1 = (int32_t)ey1; if ((float)r1 > ey1) r1--;
                    if (r0 < -32000) r0 = -32000;
                    if (r1 > 32000) r1 = 32000;
                    edge_y0[band_n] = (int16_t)r0;
                    edge_y1[band_n] = (int16_t)r1;
                    band_n++;
                }
                if (band_ok && band_n == 0) { y = band_end - 1; continue; }
            }
        }
        int32_t sy0 = 1;
        while (sy0 < 16 && y * 16 + sy0 < top) sy0 += 2;
        int32_t sy1 = 15;
        while (sy1 >= sy0 && y * 16 + sy1 >= bottom) sy1 -= 2;
        if (sy0 > sy1) continue;
        float yf0 = (float)(y * 16 + sy0) * inv16;
        float yf1 = (float)(y * 16 + sy1) * inv16;
        int32_t act_n = 0;
        bool overflow = false;
        if (band_ok) {
            int16_t yi = (int16_t)y;
            if (use_sub) {
                for (int32_t j = 0; j < sub_n; j++) {
                    int32_t k = (int32_t)sub_band[j];
                    if (yi < edge_y0[k] || yi > edge_y1[k]) continue;
                    act_idx[act_n++] = (uint16_t)k;
                }
            } else {
                for (int32_t k = 0; k < band_n; k++) {
                    if (yi < edge_y0[k] || yi > edge_y1[k]) continue;
                    act_idx[act_n++] = (uint16_t)k;
                }
            }
        } else {
            for (size_t i = 0u; i < path->count; i++) {
                RomanEdge e = path->edges[i];
                if ((e.y > yf1 && e.v > yf1) || (e.y <= yf0 && e.v <= yf0) || e.y == e.v) continue;
                if (act_n >= 256 || i > 65535u) { overflow = true; break; }
                act_idx[act_n] = (uint16_t)i;
                act_slope[act_n] = (e.u - e.x) / (e.v - e.y);
                act_n++;
            }
        }
        if (act_n == 0) continue;
        uint32_t *row = &pixels[(size_t)(y - oy) * stride];
        if (overflow) {
            raster_row_fallback(row, path, ink, ramp, left, right, top, bottom,
                                x_start, x_end, y, ox, odd, 0.0f, false);
            continue;
        }
        for (int32_t sx = x_start; sx < x_end; sx += 256) {
            int32_t strip_end = sx + 256 < x_end ? sx + 256 : x_end;
            int32_t strip_right = strip_end * 16 < right ? strip_end * 16 : right;
            int32_t sub_end_x = (strip_right - sx * 16) / 2;
            int32_t sub_start_x = left > sx * 16 ? (left - sx * 16) / 2 : 0;
            if (sub_start_x >= sub_end_x) continue;
            int32_t n = strip_end - sx;
            int32_t min_p = n, max_p = -1;
            for (int32_t sy = sy0; sy <= sy1; sy += 2) {
                float ry = (float)(y * 16 + sy) * inv16;
                int32_t init_w = 0, m = 0;
                for (int32_t a = 0; a < act_n; a++) {
                    size_t slot = (size_t)act_idx[a];
                    size_t ei = band_ok ? (size_t)band_idx[slot] : slot;
                    RomanEdge e = path->edges[ei];
                    if ((e.y <= ry) == (e.v <= ry)) continue;
                    float slope = band_ok ? act_slope[slot] : act_slope[a];
                    float at = e.x + (ry - e.y) * slope;
                    float col = (at - (float)sx) * 8.0f;
                    if (col > (float)sub_end_x) continue;
                    int32_t idx = 0;
                    if (col > 0.5f) {
                        idx = (int32_t)col;
                        if (col - (float)idx > 0.5f) idx++;
                    }
                    if (idx >= sub_end_x) continue;
                    if (idx == 0) {
                        if (e.y < e.v) init_w++; else init_w--;
                    } else {
                        int32_t key = (idx << 1) | (e.y < e.v ? 1 : 0);
                        int32_t ins = m;
                        while (ins > 0 && xs[ins - 1] > key) { xs[ins] = xs[ins - 1]; ins--; }
                        xs[ins] = key;
                        m++;
                    }
                }
                int32_t w = init_w, prev = 0, j = 0;
                while (j < m) {
                    int32_t pos = xs[j] >> 1;
                    if (odd ? (w & 1) != 0 : w != 0) {
                        int32_t a0 = prev > sub_start_x ? prev : sub_start_x;
                        int32_t b0 = pos < sub_end_x ? pos : sub_end_x;
                        if (a0 < b0) {
                            add_fill_delta(delta, a0, b0);
                            int32_t pa = a0 >> 3, pb = (b0 - 1) >> 3;
                            if (pa < min_p) min_p = pa;
                            if (pb > max_p) max_p = pb;
                        }
                    }
                    while (j < m && (xs[j] >> 1) == pos) {
                        w += (xs[j] & 1) != 0 ? 1 : -1;
                        j++;
                    }
                    prev = pos;
                }
                if (prev < sub_end_x && (odd ? (w & 1) != 0 : w != 0)) {
                    int32_t a0 = prev > sub_start_x ? prev : sub_start_x;
                    if (a0 < sub_end_x) {
                        add_fill_delta(delta, a0, sub_end_x);
                        int32_t pa = a0 >> 3, pb = (sub_end_x - 1) >> 3;
                        if (pa < min_p) min_p = pa;
                        if (pb > max_p) max_p = pb;
                    }
                }
            }
            if (min_p <= max_p) {
                emit_delta_strip(row, sx, y, ox, min_p, max_p, delta, ink, ramp, opaque_ink);
            }
        }
    }
}

static inline int32_t popcount16(uint32_t m) {
    uint32_t x = m - ((m >> 1) & 0x5555u);
    uint32_t y = (x & 0x3333u) + ((x >> 2) & 0x3333u);
    uint32_t z = (y + (y >> 4)) & 0x0f0fu;
    return (int32_t)((z + (z >> 8)) & 0x1fu);
}

static inline void or_stroke_mask(uint16_t *mask, int32_t a, int32_t b, uint32_t shift) {
    int32_t pa = a >> 2;
    int32_t pb = (b - 1) >> 2;
    uint32_t lm = (0xfu << (uint32_t)(a & 3)) & 0xfu;
    uint32_t rm = 0xfu >> (uint32_t)(3 - ((b - 1) & 3));
    if (pa == pb) {
        mask[pa] |= (uint16_t)((lm & rm) << shift);
        return;
    }
    mask[pa] |= (uint16_t)(lm << shift);
    uint16_t full = (uint16_t)(0xfu << shift);
    for (int32_t p = pa + 1; p < pb; p++) mask[p] |= full;
    mask[pb] |= (uint16_t)(rm << shift);
}

static void emit_mask_strip(uint32_t *row, int32_t sx, int32_t y, int32_t ox,
                            int32_t min_p, int32_t max_p, uint16_t *mask,
                            const RomanInk *ink, uint32_t *ramp) {
    if (!roman_image_valid(&ink->texture) && ink->stop_count == 0u) {
        uint32_t color = ink->color;
        if (color == 0u) {
            for (int32_t p = min_p; p <= max_p; p++) mask[p] = 0u;
            return;
        }
        int32_t p = min_p;
        while (p <= max_p) {
            while (p + 4 <= max_p && (mask[p] | mask[p + 1] | mask[p + 2] | mask[p + 3]) == 0u) p += 4;
            uint16_t m = mask[p];
            if (m == 0u) { p++; continue; }
            if (m == 0xffffu) {
                int32_t j = p;
                while (j <= max_p && mask[j] == 0xffffu) { mask[j] = 0u; j++; }
                if (ink->span_fn != NULL && j - p >= 4) {
                    ink->span_fn(row, sx + p - ox, sx + j - ox, color, 256);
                } else {
                    roman_span(row, sx + p - ox, sx + j - ox, color, 256);
                }
                p = j;
            } else {
                mask[p] = 0u;
                int32_t samples = popcount16((uint32_t)m) * 16;
                uint32_t cov = (uint32_t)((samples * 255 + 128) >> 8);
                uint32_t s = roman_scale(color, cov);
                if (s != 0u) {
                    uint32_t inv = 255u - (s >> 24);
                    int32_t px = sx + p - ox;
                    row[px] = inv == 0u ? s : s + roman_scale(row[px], inv);
                }
                p++;
            }
        }
        return;
    }
    int16_t cov[256];
    int32_t n = max_p - min_p + 1;
    for (int32_t i = 0; i < n; i++) {
        uint16_t m = mask[min_p + i];
        mask[min_p + i] = 0u;
        cov[i] = m == 0u ? 0 : (m == 0xffffu ? 256 : (int16_t)(popcount16((uint32_t)m) * 16));
    }
    emit_cov_sampled(row, sx + min_p, y, ox, n, cov, ink, ramp);
}

ROMAN_NOINLINE static void raster_stroke_fast(uint32_t *pixels, size_t stride, const RomanPathCore *path,
                                              const RomanInk *ink, uint32_t *ramp,
                                              int32_t left, int32_t right, int32_t top, int32_t bottom,
                                              int32_t x_start, int32_t x_end, int32_t y_start, int32_t y_end,
                                              int32_t ox, int32_t oy, float width, bool flat) {
    const float inv16 = 0.0625f, eighth = 0.125f, qtr = 0.25f, sqrt2 = 1.415f, big = 1e20f;
    float radius = width * 0.5f;
    float r2 = radius * radius, r4 = radius * 4.0f;
    bool square = ink->square;
    bool cap_special = flat || square;
    float reach = square ? radius * sqrt2 : radius;
    uint16_t band_idx[256], sub_band[256], act_idx[256];
    float act_rL[256], act_inv_dx[256], act_inv_dy[256];
    int16_t edge_y0[256], edge_y1[256], edge_x0[256], edge_x1[256];
    uint16_t mask[256] = {0};
    bool y_in_i16 = (y_start >= -30000 && y_end <= 30000);
    bool cached = (path->count <= 256u && y_in_i16);
    bool can_band = (path->count <= 65535u && y_in_i16);
    int32_t band_n = 0;
    bool band_ok = false;
    if (cached) {
        for (size_t i = 0u; i < path->count; i++) {
            RomanEdge e = path->edges[i];
            if (e.implicit) continue;
            float dx = e.u - e.x, dy = e.v - e.y;
            float len = __builtin_sqrtf(dx * dx + dy * dy);
            band_idx[band_n] = (uint16_t)i;
            act_rL[band_n] = radius * len;
            act_inv_dx[band_n] = dx != 0.0f ? 1.0f / dx : 0.0f;
            act_inv_dy[band_n] = dy != 0.0f ? 1.0f / dy : 0.0f;
            float ey0 = (e.y < e.v ? e.y : e.v) - reach;
            float ey1 = (e.y < e.v ? e.v : e.y) + reach;
            float f_r0 = ey0 + eighth;
            int32_t r0 = (int32_t)f_r0; if ((float)r0 > f_r0) r0--;
            float f_r1 = ey1 - eighth;
            int32_t r1 = (int32_t)f_r1; if ((float)r1 > f_r1) r1--;
            if (r0 < -32000) r0 = -32000;
            if (r1 > 32000) r1 = 32000;
            edge_y0[band_n] = (int16_t)r0;
            edge_y1[band_n] = (int16_t)r1;
            float ex0 = (e.x < e.u ? e.x : e.u) - reach;
            float ex1 = (e.x < e.u ? e.u : e.x) + reach;
            int32_t c0 = (int32_t)ex0; if ((float)c0 > ex0) c0--;
            int32_t c1 = (int32_t)ex1; if ((float)c1 < ex1) c1++;
            if (c0 < -32000) c0 = -32000;
            if (c1 > 32000) c1 = 32000;
            edge_x0[band_n] = (int16_t)c0;
            edge_x1[band_n] = (int16_t)c1;
            band_n++;
        }
        band_ok = true;
    }
    int32_t band_end = y_start;
    bool use_sub = cached && band_n > 32 && (y_end - y_start) >= 64;
    int32_t sub_end = y_start, sub_n = 0;
    for (int32_t y = y_start; y < y_end; y++) {
        if (use_sub && y >= sub_end) {
            sub_end = y + 32 < y_end ? y + 32 : y_end;
            sub_n = 0;
            int16_t s_y0 = (int16_t)y, s_y1 = (int16_t)(sub_end - 1);
            for (int32_t k = 0; k < band_n; k++) {
                if (edge_y1[k] < s_y0 || edge_y0[k] > s_y1) continue;
                sub_band[sub_n++] = (uint16_t)k;
            }
            if (sub_n == 0) { y = sub_end - 1; continue; }
        }
        if (!cached && y >= band_end) {
            band_end = y + 32 < y_end ? y + 32 : y_end;
            band_n = 0;
            band_ok = false;
            if (can_band) {
                float byf0 = (float)(y * 16 + 2) * inv16 - reach;
                float byf1 = (float)((band_end - 1) * 16 + 14) * inv16 + reach;
                band_ok = true;
                for (size_t i = 0u; i < path->count; i++) {
                    RomanEdge e = path->edges[i];
                    if (e.implicit) continue;
                    float ey0_raw = e.y < e.v ? e.y : e.v;
                    float ey1_raw = e.y < e.v ? e.v : e.y;
                    if (ey0_raw > byf1 || ey1_raw < byf0) continue;
                    if (band_n >= 256) { band_ok = false; break; }
                    float dx = e.u - e.x, dy = e.v - e.y;
                    float len = __builtin_sqrtf(dx * dx + dy * dy);
                    band_idx[band_n] = (uint16_t)i;
                    act_rL[band_n] = radius * len;
                    act_inv_dx[band_n] = dx != 0.0f ? 1.0f / dx : 0.0f;
                    act_inv_dy[band_n] = dy != 0.0f ? 1.0f / dy : 0.0f;
                    float ey0 = ey0_raw - reach, ey1 = ey1_raw + reach;
                    float f_r0 = ey0 + eighth;
                    int32_t r0 = (int32_t)f_r0; if ((float)r0 > f_r0) r0--;
                    float f_r1 = ey1 - eighth;
                    int32_t r1 = (int32_t)f_r1; if ((float)r1 > f_r1) r1--;
                    if (r0 < -32000) r0 = -32000;
                    if (r1 > 32000) r1 = 32000;
                    edge_y0[band_n] = (int16_t)r0;
                    edge_y1[band_n] = (int16_t)r1;
                    float ex0 = (e.x < e.u ? e.x : e.u) - reach;
                    float ex1 = (e.x < e.u ? e.u : e.x) + reach;
                    int32_t c0 = (int32_t)ex0; if ((float)c0 > ex0) c0--;
                    int32_t c1 = (int32_t)ex1; if ((float)c1 < ex1) c1++;
                    if (c0 < -32000) c0 = -32000;
                    if (c1 > 32000) c1 = 32000;
                    edge_x0[band_n] = (int16_t)c0;
                    edge_x1[band_n] = (int16_t)c1;
                    band_n++;
                }
                if (band_ok && band_n == 0) { y = band_end - 1; continue; }
            }
        }
        int32_t sy0 = 2;
        while (sy0 < 16 && y * 16 + sy0 < top) sy0 += 4;
        int32_t sy1 = 14;
        while (sy1 >= sy0 && y * 16 + sy1 >= bottom) sy1 -= 4;
        if (sy0 > sy1) continue;
        float ry0 = (float)(y * 16 + sy0) * inv16;
        float yf0 = ry0 - reach;
        float yf1 = (float)(y * 16 + sy1) * inv16 + reach;
        int32_t n_sub = ((sy1 - sy0) >> 2) + 1;
        int32_t act_n = 0;
        int32_t row_x0 = x_end, row_x1 = x_start;
        bool overflow = false;
        if (band_ok) {
            int16_t yi = (int16_t)y;
            if (use_sub) {
                for (int32_t j = 0; j < sub_n; j++) {
                    int32_t k = (int32_t)sub_band[j];
                    if (yi < edge_y0[k] || yi > edge_y1[k]) continue;
                    act_idx[act_n++] = (uint16_t)k;
                    int32_t ex0i = (int32_t)edge_x0[k], ex1i = (int32_t)edge_x1[k];
                    if (ex0i < row_x0) row_x0 = ex0i;
                    if (ex1i > row_x1) row_x1 = ex1i;
                }
            } else {
                for (int32_t k = 0; k < band_n; k++) {
                    if (yi < edge_y0[k] || yi > edge_y1[k]) continue;
                    act_idx[act_n++] = (uint16_t)k;
                    int32_t ex0i = (int32_t)edge_x0[k], ex1i = (int32_t)edge_x1[k];
                    if (ex0i < row_x0) row_x0 = ex0i;
                    if (ex1i > row_x1) row_x1 = ex1i;
                }
            }
        } else {
            row_x0 = x_start;
            row_x1 = x_end;
            for (size_t i = 0u; i < path->count; i++) {
                RomanEdge e = path->edges[i];
                if (e.implicit) continue;
                float ey0 = e.y < e.v ? e.y : e.v;
                float ey1 = e.y < e.v ? e.v : e.y;
                if (ey0 > yf1 || ey1 < yf0) continue;
                if (act_n >= 256 || i > 65535u) { overflow = true; break; }
                float dx = e.u - e.x, dy = e.v - e.y;
                float len = __builtin_sqrtf(dx * dx + dy * dy);
                act_idx[act_n] = (uint16_t)i;
                act_rL[act_n] = radius * len;
                act_inv_dx[act_n] = dx != 0.0f ? 1.0f / dx : 0.0f;
                act_inv_dy[act_n] = dy != 0.0f ? 1.0f / dy : 0.0f;
                act_n++;
            }
        }
        if (act_n == 0) continue;
        uint32_t *row = &pixels[(size_t)(y - oy) * stride];
        if (overflow) {
            raster_row_fallback(row, path, ink, ramp, left, right, top, bottom,
                                x_start, x_end, y, ox, false, width, flat);
            continue;
        }
        if (row_x0 < x_start) row_x0 = x_start;
        if (row_x1 > x_end) row_x1 = x_end;
        for (int32_t sx = x_start; sx < x_end; sx += 256) {
            int32_t strip_end = sx + 256 < x_end ? sx + 256 : x_end;
            if (strip_end <= row_x0 || sx > row_x1) continue;
            int32_t strip_right = strip_end * 16 < right ? strip_end * 16 : right;
            int32_t k_min = left > sx * 16 + 2 ? ((left - sx * 16 + 1) >> 2) : 0;
            int32_t k_max = strip_right > sx * 16 + 2 ? ((strip_right - sx * 16 - 3) >> 2) : -1;
            if (k_min > k_max) continue;
            int32_t n = strip_end - sx;
            int32_t min_p = n, max_p = -1;
            float fk_min = (float)k_min, fk_max = (float)k_max;
            float sx_base = (float)sx + eighth;
            float sx_lo = (float)sx - reach, sx_hi = (float)strip_end + reach;
            for (int32_t a = 0; a < act_n; a++) {
                size_t slot = (size_t)act_idx[a];
                if (band_ok && ((int32_t)edge_x1[slot] < sx || (int32_t)edge_x0[slot] > strip_end)) continue;
                size_t ei = band_ok ? (size_t)band_idx[slot] : slot;
                RomanEdge e = path->edges[ei];
                float ex0 = e.x < e.u ? e.x : e.u;
                float ex1 = e.x < e.u ? e.u : e.x;
                if (ex1 < sx_lo || ex0 > sx_hi) continue;
                size_t ci = band_ok ? slot : (size_t)a;
                float dx = e.u - e.x, dy = e.v - e.y;
                float d2 = dx * dx + dy * dy;
                float ey_lo = (e.y < e.v ? e.y : e.v) - reach;
                float ey_hi = (e.y < e.v ? e.v : e.y) + reach;
                if (d2 == 0.0f) {
                    if (cap_special) continue;
                    float py = ry0 - e.y;
                    for (int32_t sr = 0; sr < n_sub; sr++) {
                        float rem = r2 - py * py;
                        if (rem >= 0.0f) {
                            float h = __builtin_sqrtf(rem);
                            float f0 = (e.x - h - sx_base) * 4.0f;
                            float f1 = (e.x + h - sx_base) * 4.0f;
                            if (f1 >= fk_min && f0 <= fk_max) {
                                int32_t k0 = k_min;
                                if (f0 > fk_min) { k0 = (int32_t)f0; if ((float)k0 < f0) k0++; }
                                int32_t k1 = k_max;
                                if (f1 < fk_max) { k1 = (int32_t)f1; if ((float)k1 > f1) k1--; }
                                if (k0 <= k1) {
                                    or_stroke_mask(mask, k0, k1 + 1, (uint32_t)sr * 4u);
                                    int32_t pa = k0 >> 2, pb = k1 >> 2;
                                    if (pa < min_p) min_p = pa;
                                    if (pb > max_p) max_p = pb;
                                }
                            }
                        }
                        py += qtr;
                    }
                    continue;
                }
                float rL = act_rL[ci], inv_dx = act_inv_dx[ci], inv_dy = act_inv_dy[ci];
                float py = ry0 - e.y, ry = ry0;
                if (flat && !square && e.head == 1u && dx != 0.0f && dy != 0.0f) {
                    float ex4 = (e.x - sx_base) * 4.0f;
                    float s4_dy = 4.0f * inv_dy, s4_dx = 4.0f * inv_dx;
                    float sc0 = ex4 + (dy > 0.0f ? py * dx - rL : py * dx + rL) * s4_dy;
                    float sc1 = ex4 + (dy > 0.0f ? py * dx + rL : py * dx - rL) * s4_dy;
                    float sdc = dx * inv_dy;
                    float sd0 = ex4 + (dx > 0.0f ? -py * dy : d2 - py * dy) * s4_dx;
                    float sd1 = ex4 + (dx > 0.0f ? d2 - py * dy : -py * dy) * s4_dx;
                    float sdd = -dy * inv_dx;
                    for (int32_t sr = 0; sr < n_sub; sr++) {
                        if (ry >= ey_lo && ry <= ey_hi) {
                            float f0 = sc0 > sd0 ? sc0 : sd0;
                            float f1 = sc1 < sd1 ? sc1 : sd1;
                            if (f0 <= f1 && f1 >= fk_min && f0 <= fk_max) {
                                int32_t k0 = k_min;
                                if (f0 > fk_min) { k0 = (int32_t)f0; if ((float)k0 < f0) k0++; }
                                int32_t k1 = f1 < fk_max ? (int32_t)f1 : k_max;
                                if (k0 <= k1) {
                                    or_stroke_mask(mask, k0, k1 + 1, (uint32_t)sr * 4u);
                                    int32_t pa = k0 >> 2, pb = k1 >> 2;
                                    if (pa < min_p) min_p = pa;
                                    if (pb > max_p) max_p = pb;
                                }
                            }
                        }
                        py += qtr; ry += qtr; sc0 += sdc; sc1 += sdc; sd0 += sdd; sd1 += sdd;
                    }
                    continue;
                }
                if (!square && (!cap_special || e.head != 1u) && (!e.tail || flat) && dx != 0.0f && dy != 0.0f) {
                    float ex4 = (e.x - sx_base) * 4.0f;
                    float s4_dy = 4.0f * inv_dy, s4_dx = 4.0f * inv_dx;
                    float sc0 = ex4 + (dy > 0.0f ? py * dx - rL : py * dx + rL) * s4_dy;
                    float sc1 = ex4 + (dy > 0.0f ? py * dx + rL : py * dx - rL) * s4_dy;
                    float sdc = dx * inv_dy;
                    float sd0 = ex4 + (dx > 0.0f ? -py * dy : d2 - py * dy) * s4_dx;
                    float sd1 = ex4 + (dx > 0.0f ? d2 - py * dy : -py * dy) * s4_dx;
                    float sdd = -dy * inv_dx;
                    bool clip_s = e.tail && flat;
                    for (int32_t sr = 0; sr < n_sub; sr++) {
                        if (ry >= ey_lo && ry <= ey_hi) {
                            float f0 = sc0 > sd0 ? sc0 : sd0;
                            float f1 = sc1 < sd1 ? sc1 : sd1;
                            bool has = (f0 <= f1);
                            float rem = r2 - py * py;
                            if (rem >= 0.0f && (!has || ex4 - r4 < f0 || ex4 + r4 > f1)) {
                                float h4 = __builtin_sqrtf(rem) * 4.0f;
                                float w0 = ex4 - h4, w1 = ex4 + h4;
                                if (clip_s) {
                                    if (dx > 0.0f) { if (sd1 < w1) w1 = sd1; }
                                    else { if (sd0 > w0) w0 = sd0; }
                                }
                                if (w0 <= w1) {
                                    if (!has) { f0 = w0; f1 = w1; has = true; }
                                    else {
                                        if (w0 < f0) f0 = w0;
                                        if (w1 > f1) f1 = w1;
                                    }
                                }
                            }
                            if (has && f1 >= fk_min && f0 <= fk_max) {
                                int32_t k0 = k_min;
                                if (f0 > fk_min) { k0 = (int32_t)f0; if ((float)k0 < f0) k0++; }
                                int32_t k1 = f1 < fk_max ? (int32_t)f1 : k_max;
                                if (k0 <= k1) {
                                    or_stroke_mask(mask, k0, k1 + 1, (uint32_t)sr * 4u);
                                    int32_t pa = k0 >> 2, pb = k1 >> 2;
                                    if (pa < min_p) min_p = pa;
                                    if (pb > max_p) max_p = pb;
                                }
                            }
                        }
                        py += qtr; ry += qtr; sc0 += sdc; sc1 += sdc; sd0 += sdd; sd1 += sdd;
                    }
                    continue;
                }
                float b_min = (e.head == 1u && square) ? -rL : 0.0f;
                float b_max = (e.tail && square) ? d2 + rL : d2;
                bool do_start_cap = !(e.head == 1u && cap_special);
                bool do_end_cap = e.tail && !cap_special;
                bool clip_start_cap = e.tail && cap_special;
                bool clip_end_cap = (e.head == 1u) && cap_special;
                float c0 = -big, c1 = big, dc = 0.0f;
                if (dy > 0.0f) {
                    c0 = (py * dx - rL) * inv_dy;
                    c1 = (py * dx + rL) * inv_dy;
                    dc = qtr * dx * inv_dy;
                } else if (dy < 0.0f) {
                    c0 = (py * dx + rL) * inv_dy;
                    c1 = (py * dx - rL) * inv_dy;
                    dc = qtr * dx * inv_dy;
                }
                float d0 = -big, d1 = big, dd = 0.0f;
                if (dx > 0.0f) {
                    d0 = (b_min - py * dy) * inv_dx;
                    d1 = (b_max - py * dy) * inv_dx;
                    dd = -qtr * dy * inv_dx;
                } else if (dx < 0.0f) {
                    d0 = (b_max - py * dy) * inv_dx;
                    d1 = (b_min - py * dy) * inv_dx;
                    dd = -qtr * dy * inv_dx;
                }
                for (int32_t sr = 0; sr < n_sub; sr++) {
                    if (ry >= ey_lo && ry <= ey_hi) {
                        bool has = false;
                        float hx0 = 0.0f, hx1 = 0.0f;
                        bool ok = true;
                        if (dy == 0.0f && (py < -radius || py > radius)) ok = false;
                        if (ok && dx == 0.0f) {
                            float pd = py * dy;
                            if (pd < b_min || pd > b_max) ok = false;
                        }
                        if (ok) {
                            float px0 = c0 > d0 ? c0 : d0;
                            float px1 = c1 < d1 ? c1 : d1;
                            if (px0 <= px1) { hx0 = e.x + px0; hx1 = e.x + px1; has = true; }
                        }
                        if (do_start_cap) {
                            float rem = r2 - py * py;
                            if (rem >= 0.0f) {
                                float h = __builtin_sqrtf(rem);
                                float s0 = -h, s1 = h;
                                if (clip_start_cap) {
                                    if (dx > 0.0f) { float lim = (d2 - py * dy) * inv_dx; if (lim < s1) s1 = lim; }
                                    else if (dx < 0.0f) { float lim = (d2 - py * dy) * inv_dx; if (lim > s0) s0 = lim; }
                                    else if (py * dy > d2) { s1 = s0 - 1.0f; }
                                }
                                if (s0 <= s1) {
                                    float wx0 = e.x + s0, wx1 = e.x + s1;
                                    if (!has) { hx0 = wx0; hx1 = wx1; has = true; }
                                    else { if (wx0 < hx0) hx0 = wx0; if (wx1 > hx1) hx1 = wx1; }
                                }
                            }
                        }
                        if (do_end_cap) {
                            float py1 = ry - e.v;
                            float rem = r2 - py1 * py1;
                            if (rem >= 0.0f) {
                                float h = __builtin_sqrtf(rem);
                                float s0 = dx - h, s1 = dx + h;
                                if (clip_end_cap) {
                                    if (dx > 0.0f) { float lim = (-py * dy) * inv_dx; if (lim > s0) s0 = lim; }
                                    else if (dx < 0.0f) { float lim = (-py * dy) * inv_dx; if (lim < s1) s1 = lim; }
                                    else if (py * dy < 0.0f) { s1 = s0 - 1.0f; }
                                }
                                if (s0 <= s1) {
                                    float wx0 = e.x + s0, wx1 = e.x + s1;
                                    if (!has) { hx0 = wx0; hx1 = wx1; has = true; }
                                    else { if (wx0 < hx0) hx0 = wx0; if (wx1 > hx1) hx1 = wx1; }
                                }
                            }
                        }
                        if (has) {
                            float f0 = (hx0 - sx_base) * 4.0f;
                            float f1 = (hx1 - sx_base) * 4.0f;
                            if (f1 >= fk_min && f0 <= fk_max) {
                                int32_t k0 = k_min;
                                if (f0 > fk_min) { k0 = (int32_t)f0; if ((float)k0 < f0) k0++; }
                                int32_t k1 = k_max;
                                if (f1 < fk_max) { k1 = (int32_t)f1; if ((float)k1 > f1) k1--; }
                                if (k0 <= k1) {
                                    or_stroke_mask(mask, k0, k1 + 1, (uint32_t)sr * 4u);
                                    int32_t pa = k0 >> 2, pb = k1 >> 2;
                                    if (pa < min_p) min_p = pa;
                                    if (pb > max_p) max_p = pb;
                                }
                            }
                        }
                    }
                    py += qtr; ry += qtr; c0 += dc; c1 += dc; d0 += dd; d1 += dd;
                }
            }
            if (min_p <= max_p) {
                emit_mask_strip(row, sx, y, ox, min_p, max_p, mask, ink, ramp);
            }
        }
    }
}

static inline void bit_set_range(uint32_t *bits, int32_t a, int32_t b) {
    if (a >= b) return;
    int32_t wa = a >> 5, wb = (b - 1) >> 5;
    uint32_t ma = 0xffffffffu << (uint32_t)(a & 31);
    uint32_t mb = 0xffffffffu >> (uint32_t)(31 - ((b - 1) & 31));
    if (wa == wb) { bits[wa] |= ma & mb; return; }
    bits[wa] |= ma;
    for (int32_t w = wa + 1; w < wb; w++) bits[w] = 0xffffffffu;
    bits[wb] |= mb;
}

static inline void bit_clear_range(uint32_t *bits, int32_t a, int32_t b) {
    if (a >= b) return;
    int32_t wa = a >> 5, wb = (b - 1) >> 5;
    uint32_t ma = 0xffffffffu << (uint32_t)(a & 31);
    uint32_t mb = 0xffffffffu >> (uint32_t)(31 - ((b - 1) & 31));
    if (wa == wb) { bits[wa] &= ~(ma & mb); return; }
    bits[wa] &= ~ma;
    for (int32_t w = wa + 1; w < wb; w++) bits[w] = 0u;
    bits[wb] &= ~mb;
}

ROMAN_NOINLINE static void raster_multi_op_fast(uint32_t *pixels, size_t stride, const RomanPathCore *path,
                                                const RomanInk *ink, uint32_t *ramp,
                                                int32_t left, int32_t right, int32_t top, int32_t bottom,
                                                int32_t x_start, int32_t x_end, int32_t y_start, int32_t y_end,
                                                int32_t ox, int32_t oy, bool even_odd) {
    const float inv16 = 0.0625f;
    uint16_t act_idx[128], op_begin[65];
    float act_slope[128];
    uint8_t op_odd[64];
    int32_t xs[128];
    uint32_t bits[64];
    int16_t cov[256];
    for (int32_t y = y_start; y < y_end; y++) {
        int32_t sy0 = 1;
        while (sy0 < 16 && y * 16 + sy0 < top) sy0 += 2;
        int32_t sy1 = 15;
        while (sy1 >= sy0 && y * 16 + sy1 >= bottom) sy1 -= 2;
        if (sy0 > sy1) continue;
        float yf0 = (float)(y * 16 + sy0) * inv16;
        float yf1 = (float)(y * 16 + sy1) * inv16;
        int32_t act_n = 0, op_n = 0;
        bool overflow = false, empty_inter = false;
        size_t ei = 0u;
        while (ei < path->count) {
            if (op_n >= 64) { overflow = true; break; }
            size_t begin = ei;
            uint8_t rule = path->edges[ei].rule;
            op_odd[op_n] = (rule == 0u ? even_odd : rule == 2u) ? 1u : 0u;
            op_begin[op_n] = (uint16_t)act_n;
            while (ei < path->count) {
                RomanEdge e = path->edges[ei];
                if (ei != begin && e.rule != 0u) break;
                ei++;
                if (e.y == e.v) continue;
                float ey0 = e.y < e.v ? e.y : e.v;
                float ey1 = e.y < e.v ? e.v : e.y;
                if (ey0 > yf1 || ey1 <= yf0) continue;
                if (act_n >= 128) { overflow = true; break; }
                act_idx[act_n] = (uint16_t)(ei - 1u);
                act_slope[act_n] = (e.u - e.x) / (e.v - e.y);
                act_n++;
            }
            if (overflow) break;
            if (path->intersection && (uint16_t)act_n == op_begin[op_n]) { empty_inter = true; break; }
            op_n++;
        }
        op_begin[op_n] = (uint16_t)act_n;
        if (empty_inter || (!overflow && act_n == 0)) continue;
        uint32_t *row = &pixels[(size_t)(y - oy) * stride];
        if (overflow) {
            raster_row_fallback(row, path, ink, ramp, left, right, top, bottom,
                                x_start, x_end, y, ox, even_odd, 0.0f, false);
            continue;
        }
        for (int32_t sx = x_start; sx < x_end; sx += 256) {
            int32_t strip_end = sx + 256 < x_end ? sx + 256 : x_end;
            int32_t strip_right = strip_end * 16 < right ? strip_end * 16 : right;
            int32_t sub_end = (strip_right - sx * 16) / 2;
            int32_t sub_start = left > sx * 16 ? (left - sx * 16) / 2 : 0;
            if (sub_start >= sub_end) continue;
            int32_t n = strip_end - sx;
            int32_t words = (sub_end + 31) >> 5;
            for (int32_t p = 0; p < n; p++) cov[p] = 0;
            bool any_cov = false;
            for (int32_t sy = sy0; sy <= sy1; sy += 2) {
                float ry = (float)(y * 16 + sy) * inv16;
                uint32_t init_bits = path->intersection ? 0xffffffffu : 0u;
                for (int32_t w = 0; w < words; w++) bits[w] = init_bits;
                for (int32_t op = 0; op < op_n; op++) {
                    int32_t a0 = (int32_t)op_begin[op], a1 = (int32_t)op_begin[op + 1];
                    if (a0 == a1) {
                        if (path->intersection) {
                            for (int32_t w = 0; w < words; w++) bits[w] = 0u;
                            break;
                        }
                        continue;
                    }
                    bool odd = op_odd[op] != 0u;
                    int32_t init_w = 0, m = 0;
                    for (int32_t a = a0; a < a1; a++) {
                        RomanEdge e = path->edges[act_idx[a]];
                        if ((e.y <= ry) == (e.v <= ry)) continue;
                        float at = e.x + (ry - e.y) * act_slope[a];
                        float col = (at - (float)sx) * 8.0f;
                        if (col > (float)sub_end) continue;
                        int32_t idx = 0;
                        if (col > 0.5f) {
                            idx = (int32_t)col;
                            if (col - (float)idx > 0.5f) idx++;
                        }
                        if (idx >= sub_end) continue;
                        if (idx == 0) {
                            if (e.y < e.v) init_w++; else init_w--;
                        } else {
                            int32_t key = (idx << 1) | (e.y < e.v ? 1 : 0);
                            int32_t ins = m;
                            while (ins > 0 && xs[ins - 1] > key) { xs[ins] = xs[ins - 1]; ins--; }
                            xs[ins] = key;
                            m++;
                        }
                    }
                    int32_t w = init_w, prev = 0, j = 0;
                    while (j < m) {
                        int32_t cur = xs[j] >> 1;
                        bool inside = odd ? (w & 1) != 0 : w != 0;
                        if (path->intersection) {
                            if (!inside) bit_clear_range(bits, prev, cur);
                        } else if (inside) {
                            bit_set_range(bits, prev, cur);
                        }
                        while (j < m && (xs[j] >> 1) == cur) {
                            if ((xs[j] & 1) != 0) w++; else w--;
                            j++;
                        }
                        prev = cur;
                    }
                    bool tail_in = odd ? (w & 1) != 0 : w != 0;
                    if (path->intersection) {
                        if (!tail_in) bit_clear_range(bits, prev, sub_end);
                    } else if (tail_in) {
                        bit_set_range(bits, prev, sub_end);
                    }
                }
                if (sub_start > 0) bit_clear_range(bits, 0, sub_start);
                if (sub_end < words * 32) bit_clear_range(bits, sub_end, words * 32);
                int32_t p0 = sub_start >> 3;
                int32_t p1 = (sub_end + 7) >> 3;
                if (p1 > n) p1 = n;
                for (int32_t p = p0; p < p1; p++) {
                    uint32_t byte = (bits[p >> 2] >> ((p & 3) * 8)) & 0xffu;
                    if (byte == 0u) continue;
                    any_cov = true;
                    if (byte == 0xffu) {
                        cov[p] = (int16_t)(cov[p] + 32);
                    } else {
                        uint32_t b = byte - ((byte >> 1) & 0x55u);
                        b = (b & 0x33u) + ((b >> 2) & 0x33u);
                        b = (b + (b >> 4)) & 0x0fu;
                        cov[p] = (int16_t)(cov[p] + (int16_t)(b << 2));
                    }
                }
            }
            if (any_cov) emit_cov_strip(row, sx, y, ox, n, cov, ink, ramp);
        }
    }
}

ROMAN_NOINLINE static void eval_nested_operand_overflow(const RomanPathCore *path, size_t begin, size_t end_ei,
                                                        float ry, int32_t sx, int32_t sub_end, bool odd,
                                                        uint32_t *opbits) {
    int16_t delta[512];
    for (int32_t k = 0; k < sub_end; k++) delta[k] = 0;
    for (size_t ei = begin; ei < end_ei; ei++) {
        RomanEdge e = path->edges[ei];
        if (e.y == e.v || (e.y <= ry) == (e.v <= ry)) continue;
        float at = e.x + (ry - e.y) / (e.v - e.y) * (e.u - e.x);
        float col = (at - (float)sx) * 8.0f;
        if (col > (float)sub_end) continue;
        int32_t idx = 0;
        if (col > 0.5f) {
            idx = (int32_t)col;
            if (col - (float)idx > 0.5f) idx++;
        }
        if (idx >= sub_end) continue;
        if (e.y < e.v) delta[idx]++; else delta[idx]--;
    }
    int32_t words = (sub_end + 31) >> 5;
    for (int32_t w = 0; w < words; w++) opbits[w] = 0u;
    int32_t winding = 0;
    for (int32_t k = 0; k < sub_end; k++) {
        winding += (int32_t)delta[k];
        bool inside = odd ? (winding & 1) != 0 : winding != 0;
        if (inside) opbits[k >> 5] |= 1u << (k & 31);
    }
}

ROMAN_NOINLINE static void raster_nested_clip_fast(uint32_t *pixels, size_t stride, const RomanPathCore *path,
                                                   const RomanInk *ink, uint32_t *ramp,
                                                   int32_t left, int32_t right, int32_t top, int32_t bottom,
                                                   int32_t x_start, int32_t x_end, int32_t y_start, int32_t y_end,
                                                   int32_t ox, int32_t oy, bool even_odd) {
    const float inv16 = 0.0625f;
    int32_t xs[128];
    uint32_t stk[512];
    uint8_t smode[32];
    uint32_t opbits[16];
    int16_t cov[64];
    for (int32_t y = y_start; y < y_end; y++) {
        int32_t sy0 = 1;
        while (sy0 < 16 && y * 16 + sy0 < top) sy0 += 2;
        int32_t sy1 = 15;
        while (sy1 >= sy0 && y * 16 + sy1 >= bottom) sy1 -= 2;
        if (sy0 > sy1) continue;
        uint32_t *row = &pixels[(size_t)(y - oy) * stride];
        for (int32_t sx = x_start; sx < x_end; sx += 64) {
            int32_t strip_end = sx + 64 < x_end ? sx + 64 : x_end;
            int32_t strip_right = strip_end * 16 < right ? strip_end * 16 : right;
            int32_t sub_end = (strip_right - sx * 16) / 2;
            int32_t sub_start = left > sx * 16 ? (left - sx * 16) / 2 : 0;
            if (sub_start >= sub_end) continue;
            int32_t n = strip_end - sx;
            int32_t words = (sub_end + 31) >> 5;
            for (int32_t p = 0; p < n; p++) cov[p] = 0;
            bool any_cov = false;
            for (int32_t sy = sy0; sy <= sy1; sy += 2) {
                float ry = (float)(y * 16 + sy) * inv16;
                int32_t sp = 0;
                smode[0] = path->intersection ? 1u : 0u;
                uint32_t root_init = path->intersection ? 0xffffffffu : 0u;
                for (int32_t w = 0; w < words; w++) stk[w] = root_init;
                size_t ei = 0u;
                while (ei < path->count) {
                    RomanEdge head_e = path->edges[ei];
                    if (head_e.rule == 3u) {
                        ei++;
                        if (head_e.head == 1u || head_e.head == 2u) {
                            if (sp + 1 < 32) {
                                sp++;
                                bool is_inter = (head_e.head == 2u);
                                smode[sp] = is_inter ? 1u : 0u;
                                uint32_t init_v = is_inter ? 0xffffffffu : 0u;
                                size_t off = (size_t)sp * 16u;
                                for (int32_t w = 0; w < words; w++) stk[off + (size_t)w] = init_v;
                            }
                        } else if (head_e.head == 3u && sp > 0) {
                            size_t c_off = (size_t)sp * 16u;
                            sp--;
                            size_t p_off = (size_t)sp * 16u;
                            if (smode[sp] != 0u) {
                                for (int32_t w = 0; w < words; w++) stk[p_off + (size_t)w] &= stk[c_off + (size_t)w];
                            } else {
                                for (int32_t w = 0; w < words; w++) stk[p_off + (size_t)w] |= stk[c_off + (size_t)w];
                            }
                        }
                        continue;
                    }
                    size_t begin = ei;
                    bool odd = (head_e.rule == 0u ? even_odd : head_e.rule == 2u);
                    int32_t init_w = 0, m = 0;
                    bool op_overflow = false;
                    while (ei < path->count) {
                        RomanEdge e = path->edges[ei];
                        if (ei != begin && e.rule != 0u) break;
                        ei++;
                        if (op_overflow || e.y == e.v || (e.y <= ry) == (e.v <= ry)) continue;
                        float at = e.x + (ry - e.y) / (e.v - e.y) * (e.u - e.x);
                        float col = (at - (float)sx) * 8.0f;
                        if (col > (float)sub_end) continue;
                        int32_t idx = 0;
                        if (col > 0.5f) {
                            idx = (int32_t)col;
                            if (col - (float)idx > 0.5f) idx++;
                        }
                        if (idx >= sub_end) continue;
                        if (idx == 0) {
                            if (e.y < e.v) init_w++; else init_w--;
                        } else if (m < 128) {
                            int32_t key = (idx << 1) | (e.y < e.v ? 1 : 0);
                            int32_t ins = m;
                            while (ins > 0 && xs[ins - 1] > key) { xs[ins] = xs[ins - 1]; ins--; }
                            xs[ins] = key;
                            m++;
                        } else {
                            op_overflow = true;
                        }
                    }
                    if (op_overflow) {
                        eval_nested_operand_overflow(path, begin, ei, ry, sx, sub_end, odd, opbits);
                    } else {
                        for (int32_t w = 0; w < words; w++) opbits[w] = 0u;
                        int32_t wv = init_w, prev = 0, j = 0;
                        while (j < m) {
                            int32_t cur = xs[j] >> 1;
                            bool inside = odd ? (wv & 1) != 0 : wv != 0;
                            if (inside) bit_set_range(opbits, prev, cur);
                            while (j < m && (xs[j] >> 1) == cur) {
                                if ((xs[j] & 1) != 0) wv++; else wv--;
                                j++;
                            }
                            prev = cur;
                        }
                        bool tail_in = odd ? (wv & 1) != 0 : wv != 0;
                        if (tail_in) bit_set_range(opbits, prev, sub_end);
                    }
                    size_t p_off = (size_t)sp * 16u;
                    if (smode[sp] != 0u) {
                        for (int32_t w = 0; w < words; w++) stk[p_off + (size_t)w] &= opbits[w];
                    } else {
                        for (int32_t w = 0; w < words; w++) stk[p_off + (size_t)w] |= opbits[w];
                    }
                }
                if (sub_start > 0) bit_clear_range(stk, 0, sub_start);
                if (sub_end < words * 32) bit_clear_range(stk, sub_end, words * 32);
                int32_t p0 = sub_start >> 3;
                int32_t p1 = (sub_end + 7) >> 3;
                if (p1 > n) p1 = n;
                for (int32_t p = p0; p < p1; p++) {
                    uint32_t byte = (stk[p >> 2] >> ((p & 3) * 8)) & 0xffu;
                    if (byte == 0u) continue;
                    any_cov = true;
                    if (byte == 0xffu) {
                        cov[p] = (int16_t)(cov[p] + 32);
                    } else {
                        uint32_t b = byte - ((byte >> 1) & 0x55u);
                        b = (b & 0x33u) + ((b >> 2) & 0x33u);
                        b = (b + (b >> 4)) & 0x0fu;
                        cov[p] = (int16_t)(cov[p] + (int16_t)(b << 2));
                    }
                }
            }
            if (any_cov) emit_cov_strip(row, sx, y, ox, n, cov, ink, ramp);
        }
    }
}

static void raster_dispatch(uint32_t *pixels, size_t stride, const RomanPathCore *path,
                            const RomanInk *ink, uint32_t *ramp,
                            int32_t left, int32_t right, int32_t top, int32_t bottom,
                            int32_t x_start, int32_t x_end, int32_t y_start, int32_t y_end,
                            int32_t ox, int32_t oy, bool even_odd, bool multi_op, bool nested_clip,
                            float width, bool flat) {
    if (width > 0.0f) {
        raster_stroke_fast(pixels, stride, path, ink, ramp, left, right, top, bottom,
                           x_start, x_end, y_start, y_end, ox, oy, width, flat);
    } else if (nested_clip) {
        raster_nested_clip_fast(pixels, stride, path, ink, ramp, left, right, top, bottom,
                                x_start, x_end, y_start, y_end, ox, oy, even_odd);
    } else if (!multi_op) {
        uint8_t rule = path->edges[0].rule;
        bool odd = rule == 0u ? even_odd : rule == 2u;
        raster_fill_fast(pixels, stride, path, ink, ramp, left, right, top, bottom,
                         x_start, x_end, y_start, y_end, ox, oy, odd);
    } else {
        raster_multi_op_fast(pixels, stride, path, ink, ramp, left, right, top, bottom,
                             x_start, x_end, y_start, y_end, ox, oy, even_odd);
    }
}

ROMAN_NOINLINE static void raster_with_ramp(uint32_t *pixels, size_t stride, const RomanPathCore *path,
                                            const RomanInk *ink,
                                            int32_t left, int32_t right, int32_t top, int32_t bottom,
                                            int32_t x_start, int32_t x_end, int32_t y_start, int32_t y_end,
                                            int32_t ox, int32_t oy, bool even_odd, bool multi_op,
                                            bool nested_clip, float width, bool flat) {
    uint32_t ramp_buf[513];
    uint32_t *ramp = roman_gradient_ramp(ink, ramp_buf) ? ramp_buf : NULL;
    raster_dispatch(pixels, stride, path, ink, ramp, left, right, top, bottom,
                    x_start, x_end, y_start, y_end, ox, oy, even_odd, multi_op, nested_clip, width, flat);
}

ROMAN_INTERNAL void roman_raster_ramp(uint32_t *pixels, size_t stride, RomanBounds clip,
                                      const RomanPathCore *path, const RomanInk *ink,
                                      uint32_t *precomputed_ramp, int32_t ox, int32_t oy,
                                      bool even_odd, float width, bool flat) {
    if (path->count == 0u || !roman_path_core_ready(path) || !roman_bounds_visible(clip)) return;
    int32_t left = clip.left + ox * 16;
    int32_t right = clip.right + ox * 16;
    int32_t top = clip.top + oy * 16;
    int32_t bottom = clip.bottom + oy * 16;
    bool has_edge = false;
    bool multi_op = path->intersection;
    bool nested_clip = false;
    float pmin_x = 0.0f, pmax_x = 0.0f, pmin_y = 0.0f, pmax_y = 0.0f;
    for (size_t i = 0u; i < path->count; i++) {
        RomanEdge e = path->edges[i];
        if (e.rule == 3u) { nested_clip = true; continue; }
        if (i > 0u && e.rule != 0u) multi_op = true;
        if (width > 0.0f && e.implicit) continue;
        float ex0 = e.x < e.u ? e.x : e.u;
        float ex1 = e.x < e.u ? e.u : e.x;
        float ey0 = e.y < e.v ? e.y : e.v;
        float ey1 = e.y < e.v ? e.v : e.y;
        if (!has_edge) {
            pmin_x = ex0; pmax_x = ex1; pmin_y = ey0; pmax_y = ey1;
            has_edge = true;
        } else {
            if (ex0 < pmin_x) pmin_x = ex0;
            if (ex1 > pmax_x) pmax_x = ex1;
            if (ey0 < pmin_y) pmin_y = ey0;
            if (ey1 > pmax_y) pmax_y = ey1;
        }
    }
    if (!has_edge) return;
    if (width > 0.0f) {
        float pad = (ink->square ? width * 0.708f : width * 0.5f) + 0.25f;
        pmin_x -= pad; pmax_x += pad;
        pmin_y -= pad; pmax_y += pad;
    }
    int32_t y_start = top >> 4;
    int32_t y_end = (bottom + 15) >> 4;
    int32_t x_start = left >> 4;
    int32_t x_end = (right + 15) >> 4;
    int32_t py0 = (int32_t)pmin_y - 1;
    int32_t py1 = (int32_t)pmax_y + 2;
    int32_t px0 = (int32_t)pmin_x - 1;
    int32_t px1 = (int32_t)pmax_x + 2;
    if (py0 > y_start) y_start = py0;
    if (py1 < y_end) y_end = py1;
    if (px0 > x_start) x_start = px0;
    if (px1 < x_end) x_end = px1;
    if (y_start >= y_end || x_start >= x_end) return;
    if (precomputed_ramp != NULL) {
        raster_dispatch(pixels, stride, path, ink, precomputed_ramp, left, right, top, bottom,
                        x_start, x_end, y_start, y_end, ox, oy, even_odd, multi_op, nested_clip, width, flat);
    } else if (!roman_image_valid(&ink->texture) && ink->stop_count >= 2u &&
               (ink->radial || ink->conic || ink->spread != 0u || ink->stop_count > 2u ||
                ink->stops[0].offset != 0.0f || ink->stops[1].offset != 1.0f ||
                (!ink->dither && ink->a != 0.0f && ink->c != 0.0f && (int64_t)(x_end - x_start) * (y_end - y_start) >= 512))) {
        raster_with_ramp(pixels, stride, path, ink, left, right, top, bottom,
                         x_start, x_end, y_start, y_end, ox, oy, even_odd, multi_op, nested_clip, width, flat);
    } else {
        raster_dispatch(pixels, stride, path, ink, NULL, left, right, top, bottom,
                        x_start, x_end, y_start, y_end, ox, oy, even_odd, multi_op, nested_clip, width, flat);
    }
}

ROMAN_INTERNAL void roman_raster(uint32_t *pixels, size_t stride, RomanBounds clip,
                                 const RomanPathCore *path, const RomanInk *ink,
                                 int32_t ox, int32_t oy, bool even_odd, float width, bool flat) {
    roman_raster_ramp(pixels, stride, clip, path, ink, NULL, ox, oy, even_odd, width, flat);
}

#endif /* !ROMAN_LITE */
