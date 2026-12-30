/*
 * Roman — Analytic Rounded Box, Border & Low-Stack Polyline Coverage
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

/* On ARMv7 Cortex-A7, Clang's auto-vectorizer widens 64-bit ellipse loops into
 * NEON-to-GPR vmov stalls and bloats roman_arcs_draw. Keep scalar code on VFPv4. */
#if defined(__clang__) && defined(__ARMEL__) && !defined(__aarch64__) && defined(__ARM_NEON)
#define ROMAN_COV_ARMV7_GUARD 1
#pragma clang attribute push(__attribute__((target("no-neon"))), apply_to = function)
#endif

static void roman_band_with(uint32_t *row, int32_t left, int32_t right, int32_t height,
                            uint32_t src, RomanSpanFn span_fn) {
    int32_t x = left >> 4;
    int32_t end = right >> 4;
    if (x == end) {
        roman_span(row, x, x + 1, src, (right - left) * height);
        return;
    }
    if ((left & 15) != 0) {
        roman_span(row, x, x + 1, src, (16 - (left & 15)) * height);
        x += 1;
    }
    if (span_fn != NULL && end - x >= 4) {
        span_fn(row, x, end, src, 16 * height);
    } else {
        roman_span(row, x, end, src, 16 * height);
    }
    if ((right & 15) != 0) {
        roman_span(row, end, end + 1, src, (right & 15) * height);
    }
}

ROMAN_INTERNAL void roman_rectangle(uint32_t *pixels, size_t stride, RomanBounds area, uint32_t src) {
    for (int32_t y = area.top >> 4; y * 16 < area.bottom; y++) {
        int32_t height = roman_min_i32(y * 16 + 16, area.bottom) - roman_max_i32(y * 16, area.top);
        roman_band_with(&pixels[(size_t)y * stride], area.left, area.right, height, src, NULL);
    }
}

static int32_t roman_radius_snap(float radius) {
    if (!(radius > 0.0f)) return 0;
    return radius >= 2048.0f ? 32768 : roman_snap(radius);
}

static inline bool roman_inside(int32_t n, uint32_t yy, uint64_t limit) {
    uint32_t dx = (uint32_t)(2 * n - 1);
    return (uint64_t)(dx * dx) * yy <= limit;
}

static void arc_set(RomanArc *a, RomanRadius r) {
    a->extent = -1;
    a->rx = roman_radius_snap(r.x);
    a->ry = roman_radius_snap(r.y);
    if (a->rx == 0 || a->ry == 0) {
        a->rx = 0;
        a->ry = 0;
    }
}

static void arc_fit(RomanArc *a, int32_t numerator, int32_t denominator) {
    a->rx = a->rx * numerator / denominator;
    a->ry = a->ry * numerator / denominator;
}

static int32_t arc_inset(RomanArc *a, int32_t depth) {
    if (depth >= a->ry) return 0;
    uint32_t ry = (uint32_t)a->ry;
    uint32_t rx = (uint32_t)a->rx;
    uint32_t dy = 2u * ry - (uint32_t)(2 * depth + 1);
    if (rx == ry && ry < 16384u) {
        uint32_t lim32 = (2u * ry - dy) * (2u * ry + dy);
        if (a->extent >= 0) {
            int32_t n = a->extent;
            while (n < a->rx) {
                uint32_t dx = (uint32_t)(2 * n + 1);
                if (dx * dx > lim32) break;
                n += 1;
            }
            while (n > 0) {
                uint32_t dx = (uint32_t)(2 * n - 1);
                if (dx * dx <= lim32) break;
                n -= 1;
            }
            a->extent = n;
            return a->rx - n;
        }
        int32_t lo = 0, hi = a->rx;
        while (lo < hi) {
            int32_t mid = (lo + hi + 1) >> 1;
            uint32_t dx = (uint32_t)(2 * mid - 1);
            if (dx * dx <= lim32) lo = mid;
            else hi = mid - 1;
        }
        a->extent = lo;
        return a->rx - lo;
    }
    uint64_t limit = (uint64_t)((2u * ry - dy) * (2u * ry + dy)) * (uint64_t)(rx * rx);
    uint32_t yy = ry * ry;
    if (a->extent >= 0 && a->rx <= 4 * a->ry) {
        int32_t n = a->extent;
        while (n < a->rx && roman_inside(n + 1, yy, limit)) n += 1;
        while (n > 0 && !roman_inside(n, yy, limit)) n -= 1;
        a->extent = n;
        return a->rx - n;
    }
    int32_t lo = 0, hi = a->rx;
    while (lo < hi) {
        int32_t mid = (lo + hi + 1) >> 1;
        if (roman_inside(mid, yy, limit)) lo = mid;
        else hi = mid - 1;
    }
    a->extent = lo;
    return a->rx - lo;
}

typedef struct {
    int32_t left[16];
    int32_t right[16];
} RomanBand;

static void band_blend_with(const RomanBand *band, uint32_t *row, int32_t count,
                            uint32_t src, RomanSpanFn span_fn) {
    int32_t l = band->left[0];
    int32_t r = band->right[0];
    int32_t inner_l = l;
    int32_t inner_r = r;
    for (int32_t i = 1; i < count; i++) {
        l = roman_min_i32(l, band->left[i]);
        r = roman_max_i32(r, band->right[i]);
        inner_l = roman_max_i32(inner_l, band->left[i]);
        inner_r = roman_min_i32(inner_r, band->right[i]);
    }
    if (l >= r) return;
    int32_t begin = (inner_l + 15) >> 4;
    int32_t end = inner_r >> 4;
    int32_t x = l >> 4;
    while (x * 16 < r) {
        if (x == begin && begin < end) {
            if (span_fn != NULL && end - x >= 4) {
                span_fn(row, x, end, src, count * 16);
            } else {
                roman_span(row, x, end, src, count * 16);
            }
            x = end;
            continue;
        }
        int32_t samples = 0;
        for (int32_t j = 0; j < count; j++) {
            int32_t a = roman_max_i32(x * 16, band->left[j]);
            int32_t b = roman_min_i32(x * 16 + 16, band->right[j]);
            if (a < b) samples += b - a;
        }
        if (samples > 0) {
            uint32_t s = samples >= 256 ? src : roman_scale(src, (uint32_t)((samples * 255 + 128) >> 8));
            if (s != 0u) {
                uint32_t inv = 255u - (s >> 24);
                row[x] = inv == 0u ? s : s + roman_scale(row[x], inv);
            }
        }
        x += 1;
    }
}

ROMAN_INTERNAL void roman_arcs_prepare(RomanArcs *arcs, const RomanBox *box, RomanBounds b) {
    arc_set(&arcs->tl, box->top_left);
    arc_set(&arcs->tr, box->top_right);
    arc_set(&arcs->br, box->bottom_right);
    arc_set(&arcs->bl, box->bottom_left);
    int32_t w = b.right - b.left;
    int32_t h = b.bottom - b.top;
    int32_t horizontal = roman_max_i32(arcs->tl.rx + arcs->tr.rx, arcs->bl.rx + arcs->br.rx);
    int32_t vertical = roman_max_i32(arcs->tl.ry + arcs->bl.ry, arcs->tr.ry + arcs->br.ry);
    if (horizontal > w || vertical > h) {
        bool by_width = (int64_t)w * vertical < (int64_t)h * horizontal;
        int32_t num = by_width ? w : h;
        int32_t den = by_width ? horizontal : vertical;
        arc_fit(&arcs->tl, num, den);
        arc_fit(&arcs->tr, num, den);
        arc_fit(&arcs->br, num, den);
        arc_fit(&arcs->bl, num, den);
    }
    arcs->top = roman_max_i32(arcs->tl.ry, arcs->tr.ry);
    arcs->bottom = roman_max_i32(arcs->bl.ry, arcs->br.ry);
}

static bool arcs_mirror_x(const RomanArcs *a) {
    return a->tl.rx == a->tr.rx && a->tl.ry == a->tr.ry &&
           a->bl.rx == a->br.rx && a->bl.ry == a->br.ry;
}

static bool arcs_mirror_y(const RomanArcs *a) {
    return a->tl.rx == a->bl.rx && a->tl.ry == a->bl.ry &&
           a->tr.rx == a->br.rx && a->tr.ry == a->br.ry;
}

ROMAN_INTERNAL void roman_arcs_draw_with(RomanArcs *arcs, uint32_t *pixels, size_t stride,
                                         RomanBounds area, RomanBounds b, uint32_t src,
                                         RomanSpanFn span_fn) {
    RomanBand band;
    bool mirror = arcs_mirror_x(arcs);
    for (int32_t y = area.top >> 4; y * 16 < area.bottom; y++) {
        uint32_t *row = &pixels[(size_t)y * stride];
        int32_t first = roman_max_i32(y * 16, area.top);
        int32_t last = roman_min_i32(y * 16 + 16, area.bottom);
        if (first >= b.top + arcs->top && last <= b.bottom - arcs->bottom) {
            roman_band_with(row, area.left, area.right, last - first, src, span_fn);
            continue;
        }
        for (int32_t sy = first; sy < last; sy++) {
            int32_t up = sy - b.top;
            int32_t down = b.bottom - 1 - sy;
            int32_t l = up < arcs->tl.ry ? arc_inset(&arcs->tl, up) : arc_inset(&arcs->bl, down);
            int32_t r = mirror ? l : (up < arcs->tr.ry ? arc_inset(&arcs->tr, up) : arc_inset(&arcs->br, down));
            band.left[sy - first] = roman_max_i32(area.left, b.left + l);
            band.right[sy - first] = roman_min_i32(area.right, b.right - r);
        }
        band_blend_with(&band, row, last - first, src, span_fn);
    }
}

ROMAN_INTERNAL void roman_arcs_draw(RomanArcs *arcs, uint32_t *pixels, size_t stride,
                                    RomanBounds area, RomanBounds b, uint32_t src) {
    roman_arcs_draw_with(arcs, pixels, stride, area, b, src, NULL);
}

ROMAN_INTERNAL void roman_border_with(uint32_t *pixels, size_t stride, RomanBounds clip,
                                      const RomanBox *outer, const RomanBox *inner,
                                      uint32_t argb, RomanSpanFn span_fn, bool subtract) {
    RomanBounds a, b, area;
    roman_bounds_set(&a, outer->x, outer->y, outer->width, outer->height);
    roman_bounds_set(&b, inner->x, inner->y, inner->width, inner->height);
    roman_bounds_crop(&area, clip, a);
    if (!roman_bounds_visible(area)) return;
    if (!subtract) {
        if (!roman_bounds_visible(b) || b.left < a.left || b.top < a.top ||
            b.right > a.right || b.bottom > a.bottom) return;
    } else if (!roman_bounds_visible(b) || b.right <= area.left || b.left >= area.right ||
               b.bottom <= area.top || b.top >= area.bottom) {
        uint32_t src0 = roman_premultiply(argb);
        if (src0 == 0u) return;
        RomanArcs only_arcs;
        roman_arcs_prepare(&only_arcs, outer, a);
        roman_arcs_draw_with(&only_arcs, pixels, stride, area, a, src0, span_fn);
        return;
    }
    RomanArcs out_arcs, in_arcs;
    roman_arcs_prepare(&out_arcs, outer, a);
    roman_arcs_prepare(&in_arcs, inner, b);
    RomanBand p, q;
    uint32_t src = roman_premultiply(argb);
    int32_t sx = a.left + a.right;
    int32_t sy = a.top + a.bottom;
    bool mirror = arcs_mirror_x(&out_arcs) && arcs_mirror_x(&in_arcs);
    bool fold_x = mirror && (sx & 31) == 0 && sx == b.left + b.right && sx == area.left + area.right;
    bool fold_y = (sy & 31) == 0 && sy == b.top + b.bottom && sy == area.top + area.bottom &&
                  arcs_mirror_y(&out_arcs) && arcs_mirror_y(&in_arcs);
    int32_t end_y = fold_y ? sy / 2 : area.bottom;
    int32_t end_x = fold_x ? sx / 2 : area.right;
    for (int32_t y = area.top >> 4; y * 16 < end_y; y++) {
        uint32_t *row = &pixels[(size_t)y * stride];
        int32_t other_y = fold_y ? (sy >> 4) - 1 - y : y;
        uint32_t *other = &pixels[(size_t)other_y * stride];
        int32_t first = roman_max_i32(area.top, y * 16);
        int32_t last = roman_min_i32(area.bottom, y * 16 + 16);
        int32_t count = last - first;
        if (first >= a.top + out_arcs.top && last <= a.bottom - out_arcs.bottom &&
            first >= b.top + in_arcs.top && last <= b.bottom - in_arcs.bottom &&
            (b.left >> 4) != (b.right >> 4)) {
            int32_t l = roman_min_i32(area.right, b.left);
            int32_t r = roman_max_i32(area.left, b.right);
            if (area.left < l) {
                roman_band_with(row, area.left, l, count, src, span_fn);
                if (fold_y) roman_band_with(other, area.left, l, count, src, span_fn);
            }
            if (r < area.right) {
                roman_band_with(row, r, area.right, count, src, span_fn);
                if (fold_y) roman_band_with(other, r, area.right, count, src, span_fn);
            }
            continue;
        }
        int32_t hole_l = area.left, hole_r = area.right;
        int32_t p_in_l = area.left, p_in_r = area.right;
        int32_t q_out_l = area.right, q_out_r = area.left;
        int32_t span_l = area.right, span_r = area.left;
        bool row_covered = subtract;
        for (int32_t i = 0; i < count; i++) {
            int32_t cur_sy = first + i;
            int32_t up = cur_sy - a.top;
            int32_t down = a.bottom - 1 - cur_sy;
            int32_t lo = up < out_arcs.tl.ry ? arc_inset(&out_arcs.tl, up) : arc_inset(&out_arcs.bl, down);
            int32_t hi = mirror ? lo : (up < out_arcs.tr.ry ? arc_inset(&out_arcs.tr, up) : arc_inset(&out_arcs.br, down));
            int32_t pl = roman_max_i32(area.left, a.left + lo);
            int32_t pr = roman_min_i32(area.right, a.right - hi);
            p.left[i] = pl;
            p.right[i] = pr;
            if (pl > p_in_l) p_in_l = pl;
            if (pr < p_in_r) p_in_r = pr;
            if (pl < pr) {
                if (pl < span_l) span_l = pl;
                if (pr > span_r) span_r = pr;
            }
            if (cur_sy >= b.top && cur_sy < b.bottom) {
                int32_t v = cur_sy - b.top;
                int32_t w = b.bottom - 1 - cur_sy;
                int32_t ql = b.left + (v < in_arcs.tl.ry ? arc_inset(&in_arcs.tl, v) : arc_inset(&in_arcs.bl, w));
                int32_t qr = mirror ? b.right - (ql - b.left) :
                             b.right - (v < in_arcs.tr.ry ? arc_inset(&in_arcs.tr, v) : arc_inset(&in_arcs.br, w));
                q.left[i] = ql;
                q.right[i] = qr;
                if (pl < pr && (ql > pl || qr < pr)) row_covered = false;
                int32_t cql = roman_max_i32(area.left, ql);
                int32_t cqr = roman_min_i32(area.right, qr);
                if (cql < cqr) {
                    if (!subtract) {
                        if (cql < span_l) span_l = cql;
                        if (cqr > span_r) span_r = cqr;
                    }
                    if (cql < q_out_l) q_out_l = cql;
                    if (cqr > q_out_r) q_out_r = cqr;
                }
            } else {
                q.left[i] = area.right;
                q.right[i] = area.left;
                if (pl < pr) row_covered = false;
            }
            hole_l = roman_max_i32(hole_l, roman_max_i32(q.left[i], pl));
            hole_r = roman_min_i32(hole_r, roman_min_i32(q.right[i], pr));
        }
        if (span_l >= span_r || row_covered) continue;
        if (last <= b.top || first >= b.bottom) {
            band_blend_with(&p, row, count, src, span_fn);
            if (fold_y) band_blend_with(&p, other, count, src, span_fn);
            continue;
        }
        int32_t x_lim = roman_min_i32(end_x, span_r);
        int32_t solid_l0 = (p_in_l + 15) >> 4;
        int32_t solid_l1 = roman_min_i32(x_lim, roman_min_i32(q_out_l, p_in_r)) >> 4;
        int32_t solid_r0 = (roman_max_i32(p_in_l, q_out_r) + 15) >> 4;
        int32_t solid_r1 = roman_min_i32(x_lim, p_in_r) >> 4;
        int32_t full_cov = count * 16;
        int32_t x = span_l >> 4;
        while (x * 16 < x_lim) {
            if (x * 16 >= hole_l && x < (hole_r >> 4)) {
                x = hole_r >> 4;
                continue;
            }
            if (x >= solid_l0 && x < solid_l1) {
                if (span_fn != NULL && solid_l1 - x >= 4) {
                    span_fn(row, x, solid_l1, src, full_cov);
                    if (fold_y) span_fn(other, x, solid_l1, src, full_cov);
                } else {
                    roman_span(row, x, solid_l1, src, full_cov);
                    if (fold_y) roman_span(other, x, solid_l1, src, full_cov);
                }
                if (fold_x) {
                    int32_t mx0 = (sx >> 4) - solid_l1;
                    int32_t mx1 = (sx >> 4) - x;
                    if (span_fn != NULL && mx1 - mx0 >= 4) {
                        span_fn(row, mx0, mx1, src, full_cov);
                        if (fold_y) span_fn(other, mx0, mx1, src, full_cov);
                    } else {
                        roman_span(row, mx0, mx1, src, full_cov);
                        if (fold_y) roman_span(other, mx0, mx1, src, full_cov);
                    }
                }
                x = solid_l1;
                continue;
            }
            if (x >= solid_r0 && x < solid_r1) {
                if (span_fn != NULL && solid_r1 - x >= 4) {
                    span_fn(row, x, solid_r1, src, full_cov);
                    if (fold_y) span_fn(other, x, solid_r1, src, full_cov);
                } else {
                    roman_span(row, x, solid_r1, src, full_cov);
                    if (fold_y) roman_span(other, x, solid_r1, src, full_cov);
                }
                if (fold_x) {
                    int32_t mx0 = (sx >> 4) - solid_r1;
                    int32_t mx1 = (sx >> 4) - x;
                    if (span_fn != NULL && mx1 - mx0 >= 4) {
                        span_fn(row, mx0, mx1, src, full_cov);
                        if (fold_y) span_fn(other, mx0, mx1, src, full_cov);
                    } else {
                        roman_span(row, mx0, mx1, src, full_cov);
                        if (fold_y) roman_span(other, mx0, mx1, src, full_cov);
                    }
                }
                x = solid_r1;
                continue;
            }
            int32_t left = roman_max_i32(x * 16, area.left);
            int32_t right = roman_min_i32(x * 16 + 16, area.right);
            int32_t samples = 0;
            if (subtract) {
                for (int32_t i = 0; i < count; i++) {
                    int32_t l = roman_max_i32(p.left[i], left);
                    int32_t r = roman_min_i32(p.right[i], right);
                    if (l < r) {
                        int32_t u = roman_max_i32(q.left[i], l);
                        int32_t v = roman_min_i32(q.right[i], r);
                        samples += (r - l) - roman_max_i32(0, v - u);
                    }
                }
            } else {
                for (int32_t i = 0; i < count; i++) {
                    int32_t l = roman_max_i32(p.left[i], left);
                    int32_t r = roman_min_i32(p.right[i], right);
                    int32_t u = roman_max_i32(q.left[i], left);
                    int32_t v = roman_min_i32(q.right[i], right);
                    samples += roman_max_i32(0, r - l) + roman_max_i32(0, v - u) -
                               2 * roman_max_i32(0, roman_min_i32(r, v) - roman_max_i32(l, u));
                }
            }
            if (samples > 0) {
                uint32_t s = samples >= 256 ? src : roman_scale(src, (uint32_t)((samples * 255 + 128) >> 8));
                if (s != 0u) {
                    uint32_t inv = 255u - (s >> 24);
                    row[x] = inv == 0u ? s : s + roman_scale(row[x], inv);
                    if (fold_y) other[x] = inv == 0u ? s : s + roman_scale(other[x], inv);
                    if (fold_x) {
                        int32_t ox = (sx >> 4) - 1 - x;
                        row[ox] = inv == 0u ? s : s + roman_scale(row[ox], inv);
                        if (fold_y) other[ox] = inv == 0u ? s : s + roman_scale(other[ox], inv);
                    }
                }
            }
            x++;
        }
    }
}

ROMAN_INTERNAL void roman_border(uint32_t *pixels, size_t stride, RomanBounds clip,
                                 const RomanBox *outer, const RomanBox *inner, uint32_t argb) {
    roman_border_with(pixels, stride, clip, outer, inner, argb, NULL, false);
}

/* Reject pixels outside the entire stroke and accept full interiors using
 * the half diagonal. Only a one-pixel edge band needs 4x4 subpixel tests. */
ROMAN_INTERNAL void roman_polyline(uint32_t *pixels, size_t stride, RomanBounds clip,
                                   const RomanVertex *points, size_t count, float width, uint32_t color) {
    if (count < 2 || !(width > 0.0f && width <= 4096.0f) || (color >> 24) == 0u) return;
    float x0 = points[0].x, x1 = x0;
    float y0 = points[0].y, y1 = y0;
    for (size_t i = 0; i < count; i++) {
        float x = points[i].x, y = points[i].y;
        if (!(x >= -1048576.0f && x <= 1048576.0f && y >= -1048576.0f && y <= 1048576.0f)) return;
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    float r = width * 0.5f;
    float delta = 0.708f;
    float outer = (r + delta) * (r + delta);
    float inner = (r - delta) * (r - delta);
    uint32_t src = roman_premultiply(color);
    int32_t left = roman_max_i32(clip.left >> 4, (int32_t)(x0 - r) - 1);
    int32_t right = roman_min_i32((clip.right + 15) >> 4, (int32_t)(x1 + r) + 1);
    int32_t top = roman_max_i32(clip.top >> 4, (int32_t)(y0 - r) - 1);
    int32_t bottom = roman_min_i32((clip.bottom + 15) >> 4, (int32_t)(y1 + r) + 1);
    for (int32_t y = top; y < bottom; y++) {
        uint32_t *row = &pixels[(size_t)y * stride];
        for (int32_t x = left; x < right; x++) {
            float d = roman_distance2(points, count, (float)x + 0.5f, (float)y + 0.5f);
            if (d > outer) continue;
            int32_t l = roman_max_i32(x * 16, clip.left);
            int32_t t = roman_max_i32(y * 16, clip.top);
            int32_t h = roman_min_i32(y * 16 + 16, clip.bottom);
            int32_t w = roman_min_i32(x * 16 + 16, clip.right);
            if (r >= delta && d <= inner) {
                roman_span(row, x, x + 1, src, (w - l) * (h - t));
                continue;
            }
            int32_t samples = 0;
            for (int32_t sy = y * 16; sy < h; sy += 4) {
                int32_t a = roman_max_i32(t, sy);
                int32_t b = roman_min_i32(h, sy + 4);
                if (a >= b) continue;
                for (int32_t sx = x * 16; sx < w; sx += 4) {
                    int32_t u = roman_max_i32(l, sx);
                    int32_t v = roman_min_i32(w, sx + 4);
                    if (u < v && roman_distance2(points, count, (float)(u + v) / 32.0f, (float)(a + b) / 32.0f) <= r * r) {
                        samples += (v - u) * (b - a);
                    }
                }
            }
            roman_span(row, x, x + 1, src, samples);
        }
    }
}

#ifdef ROMAN_COV_ARMV7_GUARD
#pragma clang attribute pop
#endif
