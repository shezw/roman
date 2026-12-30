/*
 * Roman — Public C11 API & Platform SIMD Dispatch
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifdef ROMAN_SIMD
#include "platform/simd.h"

void roman_composite_row(uint32_t *dst, uint32_t *src, uint32_t *mask, int32_t count, uint32_t op,
                         float left, float right, float top, float bottom, bool opaque)
{
    if (!opaque && count >= 8) {
        if (!mask && top <= 0.0f && bottom >= 1.0f) {
            if (left <= 0.0f && right >= (float)count) {
                if (op == ROMAN_DST) return;
                if (op == ROMAN_SRC) { __builtin_memmove(dst, src, (size_t)count * 4u); return; }
                if (op == ROMAN_CLEAR) { __builtin_memset(dst, 0, (size_t)count * 4u); return; }
                int x = blend8(dst, src, NULL, count, op, 255);
                dst += x; src += x; count -= x; left -= (float)x; right -= (float)x;
                if (!count) return;
            } else if (left < right && right > 0.0f && left < (float)count) {
                int start = left <= 0.0f ? 0 : (int)left;
                int mid_l = left <= 0.0f ? 0 : ((int)left + (left > (float)(int)left));
                int mid_r = right >= (float)count ? count : (int)right;
                int end = right >= (float)count ? count : ((int)right + (right > (float)(int)right));
                if (end > count) end = count;
                if (mid_r - mid_l >= 8) {
                    if (start < mid_l)
                        roman_scalar_composite_row(dst + start, src + start, NULL, 1, op,
                                                   left - (float)start, right - (float)start, top, bottom, false);
                    int n = mid_r - mid_l;
                    if (op == ROMAN_SRC) __builtin_memmove(dst + mid_l, src + mid_l, (size_t)n * 4u);
                    else if (op == ROMAN_CLEAR) __builtin_memset(dst + mid_l, 0, (size_t)n * 4u);
                    else if (op != ROMAN_DST) {
                        int x = blend8(dst + mid_l, src + mid_l, NULL, n, op, 255);
                        if (x < n)
                            roman_scalar_composite_row(dst + mid_l + x, src + mid_l + x, NULL, n - x, op,
                                                       0.0f, (float)(n - x), 0.0f, 1.0f, false);
                    }
                    if (mid_r < end)
                        roman_scalar_composite_row(dst + mid_r, src + mid_r, NULL, 1, op,
                                                   left - (float)mid_r, right - (float)mid_r, top, bottom, false);
                    return;
                }
            }
        } else if (mask && op == ROMAN_SRC) {
            int x = blend_masked_copy8(dst, src, mask, count);
            dst += x; src += x; mask += x; count -= x; left -= (float)x; right -= (float)x;
            if (!count) return;
        }
    }
    roman_scalar_composite_row(dst, src, mask, count, op, left, right, top, bottom, opaque);
}

void roman_layer_row(uint32_t *dst, uint32_t *src, uint32_t *mask, int32_t count,
                     uint32_t opacity, uint32_t op)
{
    if (!opacity) return;
    if (count >= 8 && (!mask || op == ROMAN_OVER)) {
        int x = blend8(dst, src, mask, count, op, opacity);
        if (mask) mask += x;
        dst += x; src += x; count -= x;
        if (!count) return;
    }
    roman_scalar_layer_row(dst, src, mask, count, opacity, op);
}
#endif /* ROMAN_SIMD */

bool roman_target_valid(RomanTarget d)
{
    return d.pixels && (uintptr_t)d.pixels % _Alignof(uint32_t) == 0 &&
        d.width > 0 && d.height > 0 && d.width <= 1048576 && d.height <= 1048576 &&
        d.stride >= d.width && (uint64_t)d.stride * (uint64_t)d.height <= SIZE_MAX / sizeof(uint32_t);
}

#ifndef ROMAN_LITE
static RomanCanvas view_of(RomanTarget d, RomanWindow clip)
{
    RomanCanvas target = {0}, view = {0};
    if (!roman_target_valid(d)) return view;
    if (!roman_canvas_attach(&target, d.pixels, (size_t)d.height * (size_t)d.stride, d.width, d.height, d.stride))
        return view;
    roman_canvas_clip_from(&view, &target, clip.left, clip.top, clip.right - clip.left, clip.bottom - clip.top);
    return view;
}
#else
static bool lite_bounds(RomanTarget d, RomanWindow clip, RomanBounds *out)
{
    if (!roman_target_valid(d)) return false;
    RomanBounds full = {0, 0, d.width * 16, d.height * 16}, region = {0};
    roman_bounds_set(&region, clip.left, clip.top, clip.right - clip.left, clip.bottom - clip.top);
    roman_bounds_crop(out, region, full);
    return roman_bounds_visible(*out);
}
#endif

static RomanBox shape_of(const RomanShape *box)
{
    RomanWindow r = box->bounds;
    return (RomanBox){
        r.left, r.top, r.right - r.left, r.bottom - r.top,
        {box->rx[0], box->ry[0]}, {box->rx[1], box->ry[1]},
        {box->rx[2], box->ry[2]}, {box->rx[3], box->ry[3]}
    };
}

#ifdef ROMAN_SIMD
static void simd_fill_band(uint32_t *pixels, size_t stride, RomanBounds area, uint32_t src)
{
    for (int32_t y = area.top >> 4; y * 16 < area.bottom; y++) {
        int32_t height = roman_min_i32(y * 16 + 16, area.bottom) - roman_max_i32(y * 16, area.top);
        uint32_t *row = pixels + (size_t)y * stride;
        int32_t x = area.left >> 4, end = area.right >> 4;
        if (x == end) {
            roman_scalar_span(row, x, x + 1, src, (area.right - area.left) * height);
            continue;
        }
        if (area.left & 15) {
            roman_scalar_span(row, x, x + 1, src, (16 - (area.left & 15)) * height);
            x++;
        }
        roman_span(row, x, end, src, 16 * height);
        if (area.right & 15) {
            roman_scalar_span(row, end, end + 1, src, (area.right & 15) * height);
        }
    }
}
#endif

void roman_fill_box(RomanTarget dst, RomanWindow clip, const RomanShape *box,
                    const RomanShape *hole, uint32_t argb)
{
    if (!box) return;
#ifdef ROMAN_LITE
    RomanBounds clip_b = {0};
    if (!lite_bounds(dst, clip, &clip_b) || (argb >> 24) == 0u) return;
    RomanBox shape = shape_of(box);
    if (hole) {
        RomanBox inner = shape_of(hole);
        if (inner.width > 0.0f && inner.height > 0.0f) {
            roman_border(dst.pixels, (size_t)dst.stride, clip_b, &shape, &inner, argb);
            return;
        }
    }
    RomanBounds dev = {0}, area = {0};
    roman_bounds_set(&dev, shape.x, shape.y, shape.width, shape.height);
    roman_bounds_crop(&area, dev, clip_b);
    if (!roman_bounds_visible(area)) return;
    uint32_t src = roman_premultiply(argb);
    RomanArcs arcs = {0};
    roman_arcs_prepare(&arcs, &shape, dev);
    if (arcs.top == 0 && arcs.bottom == 0) {
        roman_rectangle(dst.pixels, (size_t)dst.stride, area, src);
    } else {
        roman_arcs_draw(&arcs, dst.pixels, (size_t)dst.stride, area, dev, src);
    }
#else
    RomanCanvas view = view_of(dst, clip);
    RomanBox shape = shape_of(box);
    if (hole) {
        RomanBox inner = shape_of(hole);
#ifdef ROMAN_SIMD
        roman_border_with(view.pixels, view.stride, view.bounds, &shape, &inner, argb, roman_span, false);
#else
        roman_canvas_border(&view, &shape, &inner, argb);
#endif
        return;
    }
#ifdef ROMAN_SIMD
    uint32_t src = roman_premultiply(argb);
    if (!src || !roman_bounds_visible(view.bounds)) return;
    RomanBounds b = {0}, area = {0};
    roman_bounds_set(&b, shape.x, shape.y, shape.width, shape.height);
    roman_bounds_crop(&area, view.bounds, b);
    if (!roman_bounds_visible(area)) return;
    RomanArcs arcs = {0};
    roman_arcs_prepare(&arcs, &shape, b);
    if (arcs.top == 0 && arcs.bottom == 0) {
        simd_fill_band(dst.pixels, (size_t)dst.stride, area, src);
        return;
    }
    int32_t mid_top = roman_max_i32(area.top, (b.top + arcs.top + 15) & ~15);
    int32_t mid_bot = roman_min_i32(area.bottom, (b.bottom - arcs.bottom) & ~15);
    if (mid_top < mid_bot && ((area.right >> 4) - ((area.left + 15) >> 4)) >= 4) {
        if (area.top < mid_top) {
            RomanBounds cap = {area.left, area.top, area.right, mid_top};
            roman_arcs_draw_with(&arcs, view.pixels, view.stride, cap, b, src, roman_span);
        }
        RomanBounds mid = {area.left, mid_top, area.right, mid_bot};
        simd_fill_band(dst.pixels, (size_t)dst.stride, mid, src);
        if (mid_bot < area.bottom) {
            RomanBounds cap = {area.left, mid_bot, area.right, area.bottom};
            roman_arcs_draw_with(&arcs, view.pixels, view.stride, cap, b, src, roman_span);
        }
        return;
    }
    roman_arcs_draw_with(&arcs, view.pixels, view.stride, area, b, src, roman_span);
    return;
#endif
    roman_canvas_fill(&view, &shape, argb);
#endif
}

void roman_fill_box_diff(RomanTarget dst, RomanWindow clip, const RomanShape *box,
                         const RomanShape *hole, uint32_t argb)
{
    if (!box) return;
    if (!hole) { roman_fill_box(dst, clip, box, NULL, argb); return; }
#ifdef ROMAN_LITE
    RomanBounds clip_b = {0};
    if (!lite_bounds(dst, clip, &clip_b) || (argb >> 24) == 0u) return;
    RomanBox shape = shape_of(box), inner = shape_of(hole);
    roman_border_with(dst.pixels, (size_t)dst.stride, clip_b, &shape, &inner, argb, NULL, true);
#else
    RomanCanvas view = view_of(dst, clip);
    if (!roman_bounds_visible(view.bounds)) return;
    RomanBox shape = shape_of(box), inner = shape_of(hole);
#ifdef ROMAN_SIMD
    roman_border_with(view.pixels, view.stride, view.bounds, &shape, &inner, argb, roman_span, true);
#else
    roman_border_with(view.pixels, view.stride, view.bounds, &shape, &inner, argb, NULL, true);
#endif
#endif
}

#ifndef ROMAN_LITE
static void roman_blend_nearest_row(uint32_t *dst, const uint32_t *src, int32_t sw, int32_t sh,
                                    size_t sstride, int32_t count, int64_t uq, int64_t duq,
                                    int64_t vq, uint8_t opacity)
{
    int64_t max_u = (int64_t)(sw - 1) << 24;
    int64_t max_v = (int64_t)(sh - 1) << 24;
    int64_t cv = vq < 0 ? 0 : (vq > max_v ? max_v : vq);
    const uint32_t *row0 = src + (size_t)(cv >> 24) * sstride;
    int32_t i = 0;
    if (duq > 0) {
        while (i < count && uq < 0) {
            uint32_t p = row0[0];
            if (opacity < 255u) p = roman_scale(p, opacity);
            if (p) { uint32_t inv = 255u - (p >> 24); dst[i] = inv ? p + roman_scale(dst[i], inv) : p; }
            i++; uq += duq;
        }
        if (duq == (1LL << 24) && i < count && uq >= 0 && uq <= max_u) {
            int32_t ix = (int32_t)(uq >> 24);
            int32_t run = count - i;
            if (sw - ix < run) run = sw - ix;
            roman_blend_row(dst + i, row0 + ix, run, opacity);
            i += run;
            uq += (int64_t)run << 24;
        } else if (i < count && uq >= 0 && uq <= max_u) {
            int64_t max_steps = (max_u - uq) / duq + 1;
            int32_t run = count - i;
            if (max_steps < (int64_t)run) run = (int32_t)max_steps;
            uint32_t ui = (uint32_t)(uq >> 24), uf = (uint32_t)(uq & 0xffffffu);
            uint32_t dui = (uint32_t)(duq >> 24), duf = (uint32_t)(duq & 0xffffffu);
            int32_t end = i + run;
            if (opacity == 255u) {
                for (; i + 4 <= end; i += 4) {
                    uint32_t p0 = row0[ui]; uf += duf; ui += dui + (uf >> 24); uf &= 0xffffffu;
                    uint32_t p1 = row0[ui]; uf += duf; ui += dui + (uf >> 24); uf &= 0xffffffu;
                    uint32_t p2 = row0[ui]; uf += duf; ui += dui + (uf >> 24); uf &= 0xffffffu;
                    uint32_t p3 = row0[ui]; uf += duf; ui += dui + (uf >> 24); uf &= 0xffffffu;
                    if ((p0 & p1 & p2 & p3) >= 0xff000000u) {
                        dst[i] = p0; dst[i + 1] = p1; dst[i + 2] = p2; dst[i + 3] = p3;
                    } else if (p0 | p1 | p2 | p3) {
                        if (p0) { uint32_t inv = 255u - (p0 >> 24); dst[i]     = inv ? p0 + roman_scale(dst[i],     inv) : p0; }
                        if (p1) { uint32_t inv = 255u - (p1 >> 24); dst[i + 1] = inv ? p1 + roman_scale(dst[i + 1], inv) : p1; }
                        if (p2) { uint32_t inv = 255u - (p2 >> 24); dst[i + 2] = inv ? p2 + roman_scale(dst[i + 2], inv) : p2; }
                        if (p3) { uint32_t inv = 255u - (p3 >> 24); dst[i + 3] = inv ? p3 + roman_scale(dst[i + 3], inv) : p3; }
                    }
                }
                for (; i < end; i++) {
                    uint32_t p = row0[ui]; uf += duf; ui += dui + (uf >> 24); uf &= 0xffffffu;
                    if (p) { uint32_t inv = 255u - (p >> 24); dst[i] = inv ? p + roman_scale(dst[i], inv) : p; }
                }
            } else {
                uint32_t tmp[64];
                while (i < end) {
                    int32_t n = end - i < 64 ? end - i : 64;
                    for (int32_t k = 0; k < n; k++) {
                        tmp[k] = row0[ui]; uf += duf; ui += dui + (uf >> 24); uf &= 0xffffffu;
                    }
                    roman_blend_row(dst + i, tmp, n, opacity);
                    i += n;
                }
            }
            uq = ((int64_t)ui << 24) | (int64_t)uf;
        }
    }
    for (; i < count; i++) {
        int64_t cu = uq < 0 ? 0 : (uq > max_u ? max_u : uq);
        uint32_t p = row0[(size_t)(cu >> 24)];
        if (opacity < 255u) p = roman_scale(p, opacity);
        if (p) { uint32_t inv = 255u - (p >> 24); dst[i] = inv ? p + roman_scale(dst[i], inv) : p; }
        uq += duq;
    }
}

void roman_draw_image_ex(RomanTarget dst, RomanWindow clip, RomanTarget src, RomanWindow r,
                         uint8_t opacity, bool nearest, const RomanAccelOps *ops)
{
    if (!roman_target_valid(src)) return;
    RomanCanvas view = view_of(dst, clip);
    if (r.left >= -1048576.0f && r.top >= -1048576.0f && r.left <= 1048576.0f && r.top <= 1048576.0f &&
        r.left == (float)(int)r.left && r.top == (float)(int)r.top &&
        r.right - r.left == (float)src.width && r.bottom - r.top == (float)src.height &&
        roman_bounds_visible(view.bounds) &&
        !((view.bounds.left | view.bounds.top | view.bounds.right | view.bounds.bottom) & 15)) {
        int x = (int)r.left, y = (int)r.top;
        int l = roman_max_i32(x, view.bounds.left / 16);
        int t = roman_max_i32(y, view.bounds.top / 16);
        int end = roman_min_i32(x + src.width, view.bounds.right / 16);
        int bottom = roman_min_i32(y + src.height, view.bounds.bottom / 16);
        if (l >= end || t >= bottom) return;
        if (ops && ops->blit_over &&
            ops->blit_over(ops->user, dst, l, t, src, l - x, t - y, end - l, bottom - t, opacity))
            return;
        for (int j = t; j < bottom; j++) {
            roman_blend_row(dst.pixels + (size_t)j * (size_t)dst.stride + l,
                            src.pixels + (size_t)(j - y) * (size_t)src.stride + (l - x), end - l, opacity);
        }
        return;
    }
    if (ops && ops->scaled_blit && opacity && roman_bounds_visible(view.bounds) &&
        ops->scaled_blit(ops->user, dst, clip, src, r, opacity, nearest)) {
        return;
    }
    RomanImage image = {0};
    if (!roman_image_attach(&image, src.pixels, (size_t)src.height * (size_t)src.stride,
                            src.width, src.height, src.stride)) return;
    if (opacity == 0u || !roman_bounds_visible(view.bounds)) return;
    float w = r.right - r.left, h = r.bottom - r.top;
    RomanBounds device = {0}, area = {0};
    roman_bounds_set(&device, r.left, r.top, w, h);
    roman_bounds_crop(&area, view.bounds, device);
    if (!roman_bounds_visible(area)) return;
    int32_t x_mid0 = (area.left + 15) >> 4;
    int32_t x_mid1 = area.right >> 4;
    if (x_mid0 < x_mid1) {
        enum { STRIP = 256 };
        uint32_t buf[STRIP];
        bool q24_ok = false;
        int32_t x0_anchor = (int32_t)r.left;
        if ((float)x0_anchor > r.left) x0_anchor--;
        int64_t uq0_anchor = 0, duq_anchor = 0;
        double sy_d = (double)((float)src.height / h);
        double sx_d = (double)((float)src.width / w);
        double u_base = ((double)x0_anchor + 0.5 - (double)r.left) * sx_d - (nearest ? 0.0 : 0.5);
        if (u_base >= -1048576.0 && u_base <= 1048576.0 && sx_d >= -16384.0 && sx_d <= 16384.0) {
            double u0s = u_base * 16777216.0;
            double dus = sx_d * 16777216.0;
            uq0_anchor = (int64_t)(u0s + (u0s >= 0.0 ? 0.5 : -0.5));
            duq_anchor = (int64_t)(dus + (dus >= 0.0 ? 0.5 : -0.5));
            q24_ok = true;
        }
        for (int32_t y = area.top >> 4; y * 16 < area.bottom; y++) {
            int32_t top = y * 16 > area.top ? y * 16 : area.top;
            int32_t bot = y * 16 + 16 < area.bottom ? y * 16 + 16 : area.bottom;
            int32_t cov_y = bot - top;
            uint32_t *dst_row = dst.pixels + (size_t)y * (size_t)dst.stride;
            if (cov_y < 16) {
                roman_image_row(&image, dst_row, y, area.left, area.right, cov_y,
                                r.left, r.top, w, h, nearest, opacity);
                continue;
            }
            if (area.left & 15) {
                roman_image_row(&image, dst_row, y, area.left, x_mid0 * 16, 16,
                                r.left, r.top, w, h, nearest, opacity);
            }
            if (q24_ok && nearest) {
                double v_at = ((double)y + 0.5 - (double)r.top) * sy_d;
                if (v_at >= -1048576.0 && v_at <= 1048576.0) {
                    double v0s = v_at * 16777216.0;
                    int64_t vq0_row = (int64_t)(v0s + (v0s >= 0.0 ? 0.5 : -0.5));
                    roman_blend_nearest_row(dst_row + x_mid0, src.pixels, src.width, src.height,
                                            (size_t)src.stride, x_mid1 - x_mid0,
                                            uq0_anchor + (int64_t)(x_mid0 - x0_anchor) * duq_anchor,
                                            duq_anchor, vq0_row, opacity);
                    if (area.right & 15) {
                        roman_image_row(&image, dst_row, y, x_mid1 * 16, area.right, 16,
                                        r.left, r.top, w, h, nearest, opacity);
                    }
                    continue;
                }
            }
#ifdef ROMAN_SIMD
            if (q24_ok && !nearest) {
                double v_at = ((double)y + 0.5 - (double)r.top) * sy_d - 0.5;
                if (v_at >= -1048576.0 && v_at <= 1048576.0) {
                    double v0s = v_at * 16777216.0;
                    int64_t vq0_row = (int64_t)(v0s + (v0s >= 0.0 ? 0.5 : -0.5));
                    simd_blend_scaled_row(dst_row + x_mid0, src.pixels, src.width, src.height,
                                          (size_t)src.stride, x_mid1 - x_mid0,
                                          uq0_anchor + (int64_t)(x_mid0 - x0_anchor) * duq_anchor,
                                          duq_anchor, vq0_row, opacity);
                    if (area.right & 15) {
                        roman_image_row(&image, dst_row, y, x_mid1 * 16, area.right, 16,
                                        r.left, r.top, w, h, nearest, opacity);
                    }
                    continue;
                }
            }
#endif
            for (int32_t x = x_mid0; x < x_mid1; x += STRIP) {
                int32_t n = roman_tile_size(x_mid1 - x, STRIP);
                roman_image_sample_scaled(&image, buf, x, y, n, r.left, r.top, w, h, nearest, 255u);
                roman_layer_row(dst_row + x, buf, NULL, n, opacity, ROMAN_OVER);
            }
            if (area.right & 15) {
                roman_image_row(&image, dst_row, y, x_mid1 * 16, area.right, 16,
                                r.left, r.top, w, h, nearest, opacity);
            }
        }
        return;
    }
    roman_canvas_image(&view, &image, r.left, r.top, w, h, opacity, nearest);
}

void roman_draw_image(RomanTarget dst, RomanWindow clip, RomanTarget src, RomanWindow r,
                      uint8_t opacity, bool nearest)
{
    roman_draw_image_ex(dst, clip, src, r, opacity, nearest, NULL);
}

static inline void roman_blend_clipped_strip(uint32_t *drow, const uint32_t *row_buf,
                                             int32_t x, int32_t n, int32_t cy,
                                             int32_t bleft, int32_t bright)
{
    if (cy == 16) {
        int32_t s = 0, e = n;
        if (x * 16 < bleft) {
            int32_t r = x * 16 + 16 < bright ? x * 16 + 16 : bright;
            roman_span(drow, x, x + 1, row_buf[0], (r - bleft) * 16);
            s = 1;
        }
        if (e > s && (x + e) * 16 > bright) {
            int32_t px = x + e - 1;
            int32_t l = px * 16 > bleft ? px * 16 : bleft;
            roman_span(drow, px, px + 1, row_buf[e - 1], (bright - l) * 16);
            e--;
        }
        if (e > s) roman_blend_row(drow + x + s, row_buf + s, e - s, 255u);
        return;
    }
    for (int32_t i = 0; i < n; i++) {
        int32_t px = x + i;
        int32_t l = px * 16 > bleft ? px * 16 : bleft;
        int32_t r = px * 16 + 16 < bright ? px * 16 + 16 : bright;
        roman_span(drow, px, px + 1, row_buf[i], (r - l) * cy);
    }
}

void roman_draw_image_area(RomanTarget dst, RomanWindow clip, RomanTarget source, RomanWindow area,
                           uint8_t opacity)
{
    if (!opacity) return;
    float w = area.right - area.left, h = area.bottom - area.top;
    if (!(w > 0.0f && h > 0.0f)) return;
    RomanCanvas view = view_of(dst, clip);
    RomanImage img;
    if (!roman_image_attach(&img, source.pixels, (size_t)source.height * (size_t)source.stride,
                            source.width, source.height, source.stride)) return;
    RomanBounds device, box;
    roman_bounds_set(&device, area.left, area.top, w, h);
    roman_bounds_crop(&box, device, view.bounds);
    if (!roman_bounds_visible(box)) return;
    int32_t x0 = box.left >> 4, x1 = (box.right + 15) >> 4;
    int32_t y0 = box.top >> 4, y1 = (box.bottom + 15) >> 4;
    enum { STRIP = 256 };
    uint32_t row_buf[STRIP];
    for (int32_t y = y0; y < y1; y++) {
        int32_t top = y * 16 > box.top ? y * 16 : box.top;
        int32_t bot = y * 16 + 16 < box.bottom ? y * 16 + 16 : box.bottom;
        int32_t cy = bot - top;
        uint32_t *drow = dst.pixels + (size_t)y * (size_t)dst.stride;
        for (int32_t x = x0; x < x1; x += STRIP) {
            int32_t n = x1 - x < STRIP ? x1 - x : STRIP;
            roman_image_sample_area_row(&img, row_buf, x, y, n, area.left, area.top, w, h, opacity);
            roman_blend_clipped_strip(drow, row_buf, x, n, cy, box.left, box.right);
        }
    }
}

void roman_draw_image_cubic(RomanTarget dst, RomanWindow clip, RomanTarget source, RomanWindow area,
                            uint8_t opacity)
{
    if (!opacity) return;
    float w = area.right - area.left, h = area.bottom - area.top;
    if (!(w > 0.0f && h > 0.0f)) return;
    RomanCanvas view = view_of(dst, clip);
    RomanImage img;
    if (!roman_image_attach(&img, source.pixels, (size_t)source.height * (size_t)source.stride,
                            source.width, source.height, source.stride)) return;
    RomanBounds device, box;
    roman_bounds_set(&device, area.left, area.top, w, h);
    roman_bounds_crop(&box, device, view.bounds);
    if (!roman_bounds_visible(box)) return;
    int32_t x0 = box.left >> 4, x1 = (box.right + 15) >> 4;
    int32_t y0 = box.top >> 4, y1 = (box.bottom + 15) >> 4;
    enum { STRIP = 256 };
    uint32_t row_buf[STRIP];
    for (int32_t y = y0; y < y1; y++) {
        int32_t top = y * 16 > box.top ? y * 16 : box.top;
        int32_t bot = y * 16 + 16 < box.bottom ? y * 16 + 16 : box.bottom;
        int32_t cy = bot - top;
        uint32_t *drow = dst.pixels + (size_t)y * (size_t)dst.stride;
        for (int32_t x = x0; x < x1; x += STRIP) {
            int32_t n = x1 - x < STRIP ? x1 - x : STRIP;
            roman_image_sample_cubic_row(&img, row_buf, x, y, n, area.left, area.top, w, h, opacity);
            roman_blend_clipped_strip(drow, row_buf, x, n, cy, box.left, box.right);
        }
    }
}
#endif /* !ROMAN_LITE */

#ifndef ROMAN_SIMD
static inline void roman_fill_u32_scalar(uint32_t *ptr, size_t count, uint32_t val)
{
    if ((val & 0xffu) * 0x01010101u == val) {
        __builtin_memset(ptr, (int)(val & 0xffu), count * 4u);
        return;
    }
    size_t i = 0u;
    if (count >= 4u && ((uintptr_t)ptr & 7u) == 4u) ptr[i++] = val;
    uint64_t p64 = ((uint64_t)val << 32) | (uint64_t)val;
    for (; i + 8u <= count; i += 8u) {
        __builtin_memcpy(ptr + i,     &p64, 8u);
        __builtin_memcpy(ptr + i + 2, &p64, 8u);
        __builtin_memcpy(ptr + i + 4, &p64, 8u);
        __builtin_memcpy(ptr + i + 6, &p64, 8u);
    }
    for (; i + 2u <= count; i += 2u) __builtin_memcpy(ptr + i, &p64, 8u);
    if (i < count) ptr[i] = val;
}
#endif

void roman_clear_rect_ex(RomanTarget d, int x, int y, int w, int h, uint32_t argb,
                         const RomanAccelOps *ops)
{
    if (!roman_target_valid(d) || x < 0 || y < 0 || w <= 0 || h <= 0 ||
        x > d.width - w || y > d.height - h) return;
    uint32_t p = roman_premultiply(argb);
    if (ops && ops->clear_rect && ops->clear_rect(ops->user, d, x, y, w, h, p)) return;
    bool uniform_byte = (p & 0xffu) * 0x01010101u == p;
    if (x == 0 && w == d.stride) {
        uint32_t *base = d.pixels + (size_t)y * (size_t)d.stride;
        size_t total = (size_t)h * (size_t)d.stride;
        if (uniform_byte) {
            __builtin_memset(base, (int)(p & 0xffu), total * 4u);
            return;
        }
#ifdef ROMAN_SIMD
        simd_clear_u32(base, total, p);
#else
        roman_fill_u32_scalar(base, total, p);
#endif
        return;
    }
    if (uniform_byte) {
        int b = (int)(p & 0xffu);
        size_t bytes = (size_t)w * 4u;
        for (int j = y; j < y + h; j++) {
            __builtin_memset(d.pixels + (size_t)j * (size_t)d.stride + x, b, bytes);
        }
        return;
    }
#ifdef ROMAN_SIMD
    for (int j = y; j < y + h; j++) {
        simd_clear_u32(d.pixels + (size_t)j * (size_t)d.stride + x, (size_t)w, p);
    }
#else
    for (int j = y; j < y + h; j++) {
        roman_fill_u32_scalar(d.pixels + (size_t)j * (size_t)d.stride + x, (size_t)w, p);
    }
#endif
}

void roman_clear_rect(RomanTarget d, int x, int y, int w, int h, uint32_t argb)
{
    roman_clear_rect_ex(d, x, y, w, h, argb, NULL);
}

bool roman_slice_band(int32_t total, int32_t index, int32_t workers, int32_t *start, int32_t *end)
{
    if (!start || !end) return false;
    if (total <= 0 || workers <= 0 || index < 0 || index >= workers) {
        *start = 0; *end = 0;
        return false;
    }
    int32_t q = total / workers;
    int32_t rem = total % workers;
    int32_t s = index * q + (index < rem ? index : rem);
    int32_t e = s + q + (index < rem ? 1 : 0);
    *start = s; *end = e;
    return s < e;
}

bool roman_slice_clip(RomanWindow clip, int32_t index, int32_t workers, RomanWindow *out)
{
    if (!out) return false;
    if (!(clip.right > clip.left && clip.bottom > clip.top)) return false;
    int32_t y0 = (int32_t)clip.top;
    if ((float)y0 > clip.top) y0--;
    int32_t y1 = (int32_t)clip.bottom;
    if ((float)y1 < clip.bottom) y1++;
    int32_t s = 0, e = 0;
    if (!roman_slice_band(y1 - y0, index, workers, &s, &e)) return false;
    float bt = (float)(y0 + s), bb = (float)(y0 + e);
    if (bt < clip.top) bt = clip.top;
    if (bb > clip.bottom) bb = clip.bottom;
    if (!(bb > bt)) return false;
    *out = (RomanWindow){clip.left, bt, clip.right, bb};
    return true;
}

void roman_blend_row(uint32_t *dst, const uint32_t *src, int32_t count, uint8_t opacity)
{
#ifdef ROMAN_LITE
    roman_over_row(dst, src, count, opacity);
#else
    roman_layer_row(dst, (uint32_t *)src, NULL, count, opacity, ROMAN_OVER);
#endif
}

void roman_draw_line(RomanTarget dst, RomanWindow clip, const RomanVertex *points, size_t count,
                     float x, float y, float width, uint32_t color)
{
    if (!points || count < 2u || count > ROMAN_LINE_MAX) return;
#ifdef ROMAN_LITE
    RomanVertex line[ROMAN_LINE_MAX];
    for (size_t i = 0u; i < count; i++) line[i] = (RomanVertex){points[i].x - x, points[i].y - y};
    RomanBounds clip_b = {0};
    if (!lite_bounds(dst, clip, &clip_b)) return;
    roman_polyline(dst.pixels, (size_t)dst.stride, clip_b, line, count, width, color);
#else
    if (!(width > 0.0f && width <= 4096.0f) || (color >> 24) == 0u) return;
    RomanCanvas view = view_of(dst, clip);
    if (!roman_bounds_visible(view.bounds)) return;
    RomanEdge edges[ROMAN_LINE_MAX];
    RomanPathCore path = {0};
    roman_path_core_attach(&path, edges, ROMAN_LINE_MAX);
    roman_path_core_move_to(&path, points[0].x - x, points[0].y - y);
    for (size_t i = 1u; i < count; i++) {
        roman_path_core_line_to(&path, points[i].x - x, points[i].y - y);
    }
    roman_path_core_finish(&path, false);
    if (!roman_path_core_ready(&path)) return;
    if (path.count == 0u) {
        RomanVertex line[ROMAN_LINE_MAX];
        for (size_t i = 0u; i < count; i++) line[i] = (RomanVertex){points[i].x - x, points[i].y - y};
        roman_canvas_polyline(&view, line, count, width, color);
        return;
    }
    RomanInk ink = {0};
    ink.color = roman_premultiply(color);
#ifdef ROMAN_SIMD
    ink.span_fn = roman_span;
#endif
    roman_raster(view.pixels, view.stride, view.bounds, &path, &ink, 0, 0, false, width, false);
#endif
}

#ifndef ROMAN_LITE
struct RomanPath {
    RomanPathCore path;
    RomanStop *stops;
    size_t stop_count;
    size_t stop_capacity;
    RomanEdge edges[];
};

_Static_assert(_Alignof(RomanEdge) >= _Alignof(RomanStop), "stop alignment");

size_t roman_path_bytes(size_t edges, size_t stops)
{
    if (edges > 8192u || stops > 4096u) return 0u;
    return sizeof(RomanPath) + edges * sizeof(RomanEdge) + stops * sizeof(RomanStop);
}

RomanPath *roman_path_begin(void *memory, size_t edges, size_t stops)
{
    if (!memory || !roman_path_bytes(edges, stops)) return NULL;
    RomanPath *p = (RomanPath *)memory;
    roman_path_core_attach(&p->path, p->edges, edges);
    p->stop_capacity = stops;
    p->stop_count = stops;
    p->stops = (RomanStop *)(void *)(p->edges + edges);
    return p;
}

void roman_operand(RomanPath *p, bool even_odd, bool intersection)
{
    p->path.intersection = intersection;
    roman_path_core_operand(&p->path, even_odd);
}

void roman_clip_begin(RomanPath *p, bool intersection) { roman_path_core_clip_begin(&p->path, intersection); }
void roman_clip_end(RomanPath *p) { roman_path_core_clip_end(&p->path); }

void roman_move(RomanPath *p, float x, float y) { roman_path_core_move_to(&p->path, x, y); }
void roman_line(RomanPath *p, float x, float y) { roman_path_core_line_to(&p->path, x, y); }
void roman_quad(RomanPath *p, float cx, float cy, float x, float y)
{
    roman_path_core_quad_to(&p->path, cx, cy, x, y);
}
void roman_cubic(RomanPath *p, const float v[6])
{
    roman_path_core_cubic_to(&p->path, v[0], v[1], v[2], v[3], v[4], v[5]);
}
void roman_close(RomanPath *p) { roman_path_core_finish(&p->path, true); }
size_t roman_finish(RomanPath *p)
{
    roman_path_core_finish(&p->path, false);
    return p->path.invalid ? SIZE_MAX : p->path.count;
}

size_t roman_dash(RomanPath *dst, RomanPath *src, const double *lengths, size_t n, double phase, double scale)
{
    if (!dst || !src || !lengths || dst == src) return SIZE_MAX;
    bool ok = roman_path_core_dash(&dst->path, &src->path, lengths, n, phase, scale);
    return ok || (!dst->path.invalid && dst->path.count > dst->path.edge_cap) ? dst->path.count : SIZE_MAX;
}

size_t roman_stroke_expand(RomanPath *dst, RomanPath *src, float width,
                           uint8_t cap, uint8_t join, float miter_limit,
                           const float mat2x2[4])
{
    if (!dst || !src || dst == src) return SIZE_MAX;
    float a = mat2x2 ? mat2x2[0] : 1.0f, b = mat2x2 ? mat2x2[1] : 0.0f;
    float c = mat2x2 ? mat2x2[2] : 0.0f, d = mat2x2 ? mat2x2[3] : 1.0f;
    bool ok = roman_expand_stroke(&dst->path, &src->path, width, cap, join, miter_limit, a, b, c, d);
    return ok || (!dst->path.invalid && dst->path.count > dst->path.edge_cap) ? dst->path.count : SIZE_MAX;
}

bool roman_use_stops(RomanPath *p, size_t count)
{
    if (!p || count > p->stop_capacity) return false;
    p->stop_count = count;
    return true;
}

void roman_stop(RomanPath *p, size_t i, float offset, uint32_t argb)
{
    if (i < p->stop_count) p->stops[i] = (RomanStop){offset, argb};
}

#ifdef ROMAN_SIMD
static void roman_simd_sample_hook(void *ink_ptr, uint32_t *ramp, uint32_t *row,
                                   int32_t x, int32_t y, int32_t count)
{
    roman_sample_strip_ramp((const RomanInk *)ink_ptr, ramp, row, x, y, count);
}
#endif

static RomanInk brush_ink(RomanBrush brush, const RomanPath *p)
{
    RomanInk ink = {
        .color = roman_premultiply(brush.color),
        .stops = p->stops,
        .stop_count = p->stop_count,
        .nearest = brush.nearest,
        .square = brush.square,
        .radial = brush.radial,
        .conic = brush.conic,
        .dither = brush.dither,
        .spread = brush.spread,
        .fx = brush.fx, .fy = brush.fy, .fr = brush.fr,
        .a = brush.a, .b = brush.b, .c = brush.c,
        .d = brush.d, .e = brush.e, .f = brush.f
    };
#ifdef ROMAN_SIMD
    ink.span_fn = roman_span;
    ink.over_fn = roman_over_row;
    ink.sample_fn = roman_simd_sample_hook;
#endif
    return ink;
}

void roman_draw_path_cached(RomanTarget dst, RomanWindow clip, RomanPath *p, int ox, int oy,
                            RomanBrush brush, bool even_odd, float width, bool flat,
                            const RomanGradientCache *cache)
{
    if (!p || ox < 0 || oy < 0 || ox > 1048576 || oy > 1048576) return;
    RomanCanvas view = view_of(dst, clip);
    RomanInk ink = brush_ink(brush, p);
    RomanTarget t = brush.texture;
    if (t.pixels) {
        if (!roman_target_valid(t)) return;
        roman_image_attach(&ink.texture, t.pixels, (size_t)t.height * (size_t)t.stride,
                           t.width, t.height, t.stride);
    }
    uint32_t *ramp = (cache && cache->has_ramp && !t.pixels) ? (uint32_t *)cache->ramp : NULL;
    roman_raster_ramp(view.pixels, view.stride, view.bounds, &p->path, &ink, ramp, ox, oy, even_odd, width, flat);
}

void roman_draw_path(RomanTarget dst, RomanWindow clip, RomanPath *p, int ox, int oy,
                     RomanBrush brush, bool even_odd, float width, bool flat)
{
    roman_draw_path_cached(dst, clip, p, ox, oy, brush, even_odd, width, flat, NULL);
}

bool roman_inverse3(const double m[9], double out[9])
{
    const double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5], g = m[6], h = m[7], i = m[8];
    double adj[9] = {
        e * i - f * h, c * h - b * i, b * f - c * e,
        f * g - d * i, a * i - c * g, c * d - a * f,
        d * h - e * g, b * g - a * h, a * e - b * d
    };
    double det = a * adj[0] + b * adj[3] + c * adj[6];
    if (!__builtin_isfinite(det) || !det) return false;
    for (int k = 0; k < 9; k++) {
        out[k] = adj[k] / det;
        if (!__builtin_isfinite(out[k])) return false;
    }
    return true;
}

static bool roman_gradient_prepare_ex(RomanGradientCache *cache, RomanPath *path,
                                      RomanBrush brush, bool build_lut)
{
    if (!cache || !path || !path->stop_count) return false;
    RomanInk ink = brush_ink(brush, path);
    bool all_opaque = !(brush.radial && !(brush.fx == 0.0f && brush.fy == 0.0f && brush.fr >= 0.0f && brush.fr < 1.0f));
    for (size_t i = 0u; i < path->stop_count && all_opaque; i++) {
        if ((path->stops[i].color >> 24) != 255u) { all_opaque = false; break; }
    }
    cache->all_opaque = all_opaque;
    cache->has_ramp = false;
    cache->has_d2 = false;
    cache->radial_zero_out = false;
    cache->d2_r0_sq = 0.0f;
    cache->d2_inv_dr2 = 1.0f;
    cache->r_max_sq = 1.0f;
    bool want_linear_ramp = !brush.dither && !brush.radial && !brush.conic &&
                            brush.spread == 0u && brush.a != 0.0f && brush.c != 0.0f;
    if (brush.conic || brush.radial || brush.spread != 0u || path->stop_count > 2u ||
        (path->stop_count == 2u && (path->stops[0].offset != 0.0f || path->stops[1].offset != 1.0f)) ||
        (build_lut && want_linear_ramp)) {
        cache->has_ramp = roman_gradient_ramp(&ink, cache->ramp);
    }
    bool radial_concentric = brush.radial && !brush.dither && brush.spread == 0u &&
                             brush.fx == 0.0f && brush.fy == 0.0f && brush.fr >= 0.0f && brush.fr < 1.0f &&
                             cache->has_ramp;
    if (build_lut && radial_concentric) {
        float r_split = brush.fr >= 0.25f ? brush.fr : 0.25f;
        float r0_sq = r_split * r_split;
        float dr2 = 1.0f - r0_sq;
        float inv_dr2 = 1.0f / dr2;
        float inv_fr = 1.0f / (1.0f - brush.fr);
        for (int i = 0; i <= 1024; i++) {
            float d2 = r0_sq + dr2 * ((float)i * (1.0f / 1024.0f));
            float rv = __builtin_sqrtf(d2);
            float tv = (rv - brush.fr) * inv_fr;
            int ri = tv <= 0.0f ? 0 : (tv >= 1.0f ? 512 : (int)(tv * 512.0f + 0.5f));
            cache->d2_lut[i] = cache->ramp[ri];
        }
        cache->d2_r0_sq = r0_sq;
        cache->d2_inv_dr2 = inv_dr2;
        cache->has_d2 = true;
    }
    if (radial_concentric && brush.b == 0.0f && !all_opaque && cache->ramp[512] == 0u) {
        int last_nz = 512;
        while (last_nz > 0 && cache->ramp[last_nz] == 0u) last_nz--;
        if (last_nz == 0 && cache->ramp[0] == 0u) {
            cache->radial_zero_out = true;
            cache->r_max_sq = 0.0f;
        } else {
            float r_max = brush.fr + (1.0f - brush.fr) * ((float)(last_nz + 1) * (1.0f / 512.0f));
            cache->radial_zero_out = true;
            cache->r_max_sq = r_max < 1.0f ? r_max * r_max : 1.0f;
        }
    }
    return true;
}

bool roman_gradient_prepare(RomanGradientCache *cache, RomanPath *path, RomanBrush brush)
{
    return roman_gradient_prepare_ex(cache, path, brush, true);
}

static void roman_linear_ramp_row(uint32_t *dst, const uint32_t *ramp,
                                  float t0, float dt, int32_t count, bool copy_dst)
{
    int32_t tq = (int32_t)(t0 * 16777216.0f + (t0 >= 0.0f ? 0.5f : -0.5f));
    int32_t dtq = (int32_t)(dt * 16777216.0f + (dt >= 0.0f ? 0.5f : -0.5f));
    int32_t i = 0;
    if (dtq > 0 && tq <= 0) {
        int32_t lead = (int32_t)(((int64_t)(-tq)) / dtq + 1);
        if (lead > count) lead = count;
        if (copy_dst) {
#ifdef ROMAN_SIMD
            simd_clear_u32(dst, (size_t)lead, ramp[0]);
#else
            roman_fill_u32_scalar(dst, (size_t)lead, ramp[0]);
#endif
        } else if (ramp[0]) {
            roman_span(dst, 0, lead, ramp[0], 256);
        }
        tq = (int32_t)((int64_t)tq + (int64_t)lead * dtq);
        i = lead;
    } else if (dtq < 0 && tq >= 16777216) {
        int32_t ndtq = -dtq;
        int32_t lead = (int32_t)(((int64_t)(tq - 16777216)) / ndtq + 1);
        if (lead > count) lead = count;
        if (copy_dst) {
#ifdef ROMAN_SIMD
            simd_clear_u32(dst, (size_t)lead, ramp[512]);
#else
            roman_fill_u32_scalar(dst, (size_t)lead, ramp[512]);
#endif
        } else if (ramp[512]) {
            roman_span(dst, 0, lead, ramp[512], 256);
        }
        tq = (int32_t)((int64_t)tq + (int64_t)lead * dtq);
        i = lead;
    }
    int32_t mid_end = i;
    if (dtq > 0 && i < count && tq < 16777216) {
        int32_t steps = (16777215 - tq) / dtq + 1;
        mid_end = i + steps < count ? i + steps : count;
    } else if (dtq < 0 && i < count && tq > 0) {
        int32_t steps = (tq - 1) / (-dtq) + 1;
        mid_end = i + steps < count ? i + steps : count;
    } else if (dtq == 0 && i < count && tq > 0 && tq < 16777216) {
        mid_end = count;
    }
    if (i < mid_end) {
        if (copy_dst) {
            for (; i + 4 <= mid_end; i += 4) {
                dst[i]     = ramp[(uint32_t)(tq + 16384) >> 15]; tq += dtq;
                dst[i + 1] = ramp[(uint32_t)(tq + 16384) >> 15]; tq += dtq;
                dst[i + 2] = ramp[(uint32_t)(tq + 16384) >> 15]; tq += dtq;
                dst[i + 3] = ramp[(uint32_t)(tq + 16384) >> 15]; tq += dtq;
            }
            for (; i < mid_end; i++) {
                dst[i] = ramp[(uint32_t)(tq + 16384) >> 15]; tq += dtq;
            }
        } else {
#ifdef ROMAN_SIMD
            uint32_t tmp[64];
            while (i < mid_end) {
                int32_t chunk = mid_end - i;
                if (chunk > 64) chunk = 64;
                int32_t k = 0;
                for (; k + 4 <= chunk; k += 4) {
                    tmp[k]     = ramp[(uint32_t)(tq + 16384) >> 15]; tq += dtq;
                    tmp[k + 1] = ramp[(uint32_t)(tq + 16384) >> 15]; tq += dtq;
                    tmp[k + 2] = ramp[(uint32_t)(tq + 16384) >> 15]; tq += dtq;
                    tmp[k + 3] = ramp[(uint32_t)(tq + 16384) >> 15]; tq += dtq;
                }
                for (; k < chunk; k++) {
                    tmp[k] = ramp[(uint32_t)(tq + 16384) >> 15]; tq += dtq;
                }
                roman_over_row(dst + i, tmp, chunk, 255u);
                i += chunk;
            }
#else
            for (; i < mid_end; i++) {
                uint32_t s = ramp[(uint32_t)(tq + 16384) >> 15];
                tq += dtq;
                uint32_t inv = 255u - (s >> 24);
                if (!inv) dst[i] = s;
                else if (s) dst[i] = s + roman_scale(dst[i], inv);
            }
#endif
        }
    }
    if (i < count) {
        uint32_t tail_col = (dtq > 0 || (dtq == 0 && tq >= 16777216)) ? ramp[512] : ramp[0];
        int32_t rem = count - i;
        if (copy_dst) {
#ifdef ROMAN_SIMD
            simd_clear_u32(dst + i, (size_t)rem, tail_col);
#else
            roman_fill_u32_scalar(dst + i, (size_t)rem, tail_col);
#endif
        } else if (tail_col) {
            roman_span(dst + i, 0, rem, tail_col, 256);
        }
    }
}

static void roman_gradient_box_impl(RomanTarget dst, RomanWindow clip, const RomanShape *box,
                                    RomanPath *path, int ox, int oy, RomanBrush brush,
                                    const RomanGradientCache *gc)
{
    RomanCanvas view = view_of(dst, clip);
    if (!box || !path || !gc || !path->stop_count || !roman_bounds_visible(view.bounds)) return;
    RomanWindow r = box->bounds;
    RomanBounds bdev = {0}, area = {0};
    roman_bounds_set(&bdev, r.left, r.top, r.right - r.left, r.bottom - r.top);
    roman_bounds_crop(&area, view.bounds, bdev);
    if (!roman_bounds_visible(area)) return;
    RomanInk ink = brush_ink(brush, path);
    float top = r.top, bottom = r.bottom;
    for (int i = 0; i < 4; i++) {
        if (i < 2 && r.top + box->ry[i] > top) top = r.top + box->ry[i];
        if (i >= 2 && r.bottom - box->ry[i] < bottom) bottom = r.bottom - box->ry[i];
    }
    enum { STRIP = 256 };
    uint32_t colors[STRIP], alpha[STRIP];
    bool want_d2 = (r.right - r.left) * (r.bottom - r.top) >= 2048.0f;
    uint32_t *ramp = gc->has_ramp ? (uint32_t *)gc->ramp : NULL;
    bool all_opaque = gc->all_opaque;
    bool copy_dst = all_opaque || brush.dst_empty;
    int x0 = area.left >> 4, x1 = (area.right + 15) >> 4;
    int y0 = area.top >> 4, y1 = (area.bottom + 15) >> 4;
    int ix0 = (area.left + 15) >> 4, ix1 = area.right >> 4;
    bool vary_y = brush.conic || brush.radial || brush.c != 0.0f || brush.dither;
    bool vert_linear = !brush.conic && !brush.radial && !brush.dither && brush.a == 0.0f;
    bool fast_lin_ramp = ramp && !brush.conic && !brush.radial && !brush.dither &&
                         brush.spread == 0u && brush.a != 0.0f && brush.a >= -1.0f && brush.a <= 1.0f;
    if (vary_y) {
        int top_l = (int)__builtin_ceilf(r.left + box->rx[0]), top_r = (int)__builtin_floorf(r.right - box->rx[1]);
        int bot_l = (int)__builtin_ceilf(r.left + box->rx[3]), bot_r = (int)__builtin_floorf(r.right - box->rx[2]);
        bool use_d2_radial = want_d2 && gc->has_d2;
        const uint32_t *d2_lut = gc->d2_lut;
        float d2_r0_sq = gc->d2_r0_sq, d2_inv_dr2 = gc->d2_inv_dr2;
        bool radial_zero_out = gc->radial_zero_out;
        float r_max_sq = gc->r_max_sq;
        if (radial_zero_out && r_max_sq == 0.0f) return;
        for (int y = y0; y < y1; y++) {
            int rx0 = x0, rx1 = x1;
            if (radial_zero_out) {
                float vy = brush.d * ((float)(y + oy) + 0.5f) + brush.f;
                float v2 = vy * vy;
                if (v2 >= r_max_sq) continue;
                if (brush.a > 0.0f) {
                    float u_out = __builtin_sqrtf(r_max_sq - v2);
                    float base = -brush.c * ((float)(y + oy) + 0.5f) - brush.e;
                    float c0_f = (base - u_out) / brush.a - 0.5f - (float)ox;
                    float c1_f = (base + u_out) / brush.a - 0.5f - (float)ox + 1.0f;
                    if (c0_f > (float)rx0) rx0 = c0_f >= (float)rx1 ? rx1 : (int)__builtin_floorf(c0_f);
                    if (c1_f < (float)rx1) rx1 = c1_f <= (float)rx0 ? rx0 : (int)__builtin_ceilf(c1_f);
                    if (rx0 >= rx1) continue;
                }
            }
            bool row_partial = y * 16 < area.top || (y + 1) * 16 > area.bottom;
            bool in_top = (float)y < top, in_bot = (float)(y + 1) > bottom;
            int mid_l = ix0, mid_r = ix1;
            if (row_partial) {
                mid_l = rx1; mid_r = rx0;
            } else if (in_top || in_bot) {
                if (in_top) {
                    if (top_l > mid_l) mid_l = top_l;
                    if (top_r < mid_r) mid_r = top_r;
                }
                if (in_bot) {
                    if (bot_l > mid_l) mid_l = bot_l;
                    if (bot_r < mid_r) mid_r = bot_r;
                }
            }
            if (mid_l < rx0) mid_l = rx0;
            if (mid_r > rx1) mid_r = rx1;
            uint32_t *row_base = dst.pixels + (size_t)y * (size_t)dst.stride;
            uint32_t vcol = 0u;
            if (vert_linear) roman_sample_strip_ramp(&ink, ramp, &vcol, rx0 + ox, y + oy, 1);
            float fy_rad = (float)(y + oy) + 0.5f;
            float vy_rad = brush.d * fy_rad + brush.f;
            bool row_d2_ok = use_d2_radial && (brush.fr >= 0.25f || (brush.b == 0.0f && vy_rad * vy_rad >= d2_r0_sq));
            bool row_d2_split = false;
            int d2_in_l = rx1, d2_in_r = rx0;
            if (use_d2_radial && !row_d2_ok && brush.b == 0.0f && brush.a > 0.0f) {
                float rem_in = d2_r0_sq - vy_rad * vy_rad;
                if (rem_in > 0.0f) {
                    float u_in = __builtin_sqrtf(rem_in);
                    float base = -brush.c * fy_rad - brush.e;
                    float in0_f = (base - u_in) / brush.a - 0.5f - (float)ox;
                    float in1_f = (base + u_in) / brush.a - 0.5f - (float)ox + 1.0f;
                    int il = in0_f <= (float)rx0 ? rx0 : (in0_f >= (float)rx1 ? rx1 : (int)__builtin_floorf(in0_f));
                    int ir = in1_f <= (float)rx0 ? rx0 : (in1_f >= (float)rx1 ? rx1 : (int)__builtin_ceilf(in1_f));
                    if (il > rx0 || ir < rx1) {
                        row_d2_split = true;
                        d2_in_l = il; d2_in_r = ir;
                    }
                }
            }
            for (int x = rx0; x < rx1; ) {
                bool unmasked = (!row_partial && x >= mid_l && x < mid_r);
                int seg_end = unmasked ? mid_r : (x < mid_l && mid_l < mid_r ? mid_l : rx1);
                if (unmasked && vert_linear) {
                    roman_span(row_base, x, seg_end, vcol, 256);
                    x = seg_end;
                    continue;
                }
                bool seg_d2_ok = row_d2_ok;
                if (row_d2_split) {
                    if (x < d2_in_l) {
                        if (d2_in_l < seg_end) seg_end = d2_in_l;
                        seg_d2_ok = true;
                    } else if (x < d2_in_r) {
                        if (d2_in_r < seg_end) seg_end = d2_in_r;
                        seg_d2_ok = false;
                    } else {
                        seg_d2_ok = true;
                    }
                }
                uint32_t *dst_row = row_base + x;
                if (unmasked && fast_lin_ramp) {
                    int full_n = seg_end - x;
                    float t0 = brush.a * ((float)(x + ox) + 0.5f) + brush.c * fy_rad + brush.e;
                    float t1 = t0 + brush.a * (float)full_n;
                    if (t0 >= -64.0f && t0 <= 64.0f && t1 >= -64.0f && t1 <= 64.0f) {
                        roman_linear_ramp_row(dst_row, ramp, t0, brush.a, full_n, copy_dst);
                        x += full_n;
                        continue;
                    }
                }
                if (unmasked && seg_d2_ok) {
                    int full_n = seg_end - x;
                    float fx_rad = (float)(x + ox) + 0.5f;
                    float u0 = brush.a * fx_rad + brush.c * fy_rad + brush.e;
                    float v0 = brush.b * fx_rad + vy_rad;
                    if (copy_dst) {
#ifdef ROMAN_SIMD
                        simd_sample_radial_d2_row(dst_row, d2_lut, u0, brush.a, v0, brush.b, d2_r0_sq, d2_inv_dr2, full_n);
#else
                        float sc = 1024.0f * d2_inv_dr2, bs = 0.5f - d2_r0_sq * sc;
                        for (int i = 0; i < full_n; i++) {
                            float u = u0 + brush.a * (float)i, v = v0 + brush.b * (float)i;
                            float t = (u * u + v * v) * sc + bs;
                            int idx = t <= 0.5f ? 0 : (t >= 1024.5f ? 1024 : (int)t);
                            dst_row[i] = d2_lut[idx];
                        }
#endif
                    } else {
#ifdef ROMAN_SIMD
                        simd_over_radial_d2_row(dst_row, d2_lut, u0, brush.a, v0, brush.b, d2_r0_sq, d2_inv_dr2, full_n);
#else
                        float sc = 1024.0f * d2_inv_dr2, bs = 0.5f - d2_r0_sq * sc;
                        for (int i = 0; i < full_n; i++) {
                            float u = u0 + brush.a * (float)i, v = v0 + brush.b * (float)i;
                            float t = (u * u + v * v) * sc + bs;
                            int idx = t <= 0.5f ? 0 : (t >= 1024.5f ? 1024 : (int)t);
                            uint32_t s = d2_lut[idx];
                            if (s) {
                                uint32_t inv = 255u - (s >> 24);
                                dst_row[i] = inv ? s + roman_scale(dst_row[i], inv) : s;
                            }
                        }
#endif
                    }
                    x += full_n;
                    continue;
                }
                int n = roman_tile_size(seg_end - x, STRIP);
                if (copy_dst && unmasked) {
                    roman_sample_strip_ramp(&ink, ramp, dst_row, x + ox, y + oy, n);
                    x += n;
                    continue;
                }
                if (vert_linear) {
#ifdef ROMAN_SIMD
                    simd_clear_u32(colors, (size_t)n, vcol);
#else
                    roman_fill_u32_scalar(colors, (size_t)n, vcol);
#endif
                } else if (seg_d2_ok) {
                    float fx_rad = (float)(x + ox) + 0.5f;
                    float u0 = brush.a * fx_rad + brush.c * fy_rad + brush.e;
                    float v0 = brush.b * fx_rad + vy_rad;
#ifdef ROMAN_SIMD
                    simd_sample_radial_d2_row(colors, d2_lut, u0, brush.a, v0, brush.b, d2_r0_sq, d2_inv_dr2, n);
#else
                    float sc = 1024.0f * d2_inv_dr2, bs = 0.5f - d2_r0_sq * sc;
                    for (int i = 0; i < n; i++) {
                        float u = u0 + brush.a * (float)i, v = v0 + brush.b * (float)i;
                        float t = (u * u + v * v) * sc + bs;
                        int idx = t <= 0.5f ? 0 : (t >= 1024.5f ? 1024 : (int)t);
                        colors[i] = d2_lut[idx];
                    }
#endif
                } else {
                    roman_sample_strip_ramp(&ink, ramp, colors, x + ox, y + oy, n);
                }
                uint32_t *mask = NULL;
                if (!unmasked) {
                    RomanShape local = *box;
                    local.bounds = (RomanWindow){r.left - (float)x, r.top - (float)y, r.right - (float)x, r.bottom - (float)y};
                    RomanWindow c = {clip.left - (float)x, clip.top - (float)y, clip.right - (float)x, clip.bottom - (float)y};
                    __builtin_memset(alpha, 0, (size_t)n * 4u);
                    roman_fill_box((RomanTarget){alpha, n, 1, n}, c, &local, NULL, 0xffffffffu);
                    mask = alpha;
                }
                roman_layer_row(dst_row, colors, mask, n, 255u, ROMAN_OVER);
                x += n;
            }
        }
        return;
    }
    for (int x = x0; x < x1; ) {
        int n;
        if (x < ix0) n = 1;
        else if (x < ix1) n = roman_tile_size(ix1 - x, STRIP);
        else n = 1;
        bool col_full = (x >= ix0 && x + n <= ix1);
        roman_sample_strip_ramp(&ink, ramp, colors, x + ox, y0 + oy, n);
        for (int y = y0; y < y1; y++) {
            bool masked = !col_full || (float)y < top || (float)(y + 1) > bottom ||
                          y * 16 < area.top || (y + 1) * 16 > area.bottom;
            uint32_t *dst_row = dst.pixels + (size_t)y * (size_t)dst.stride + x;
            if (copy_dst && !masked) {
                __builtin_memcpy(dst_row, colors, (size_t)n * 4u);
                continue;
            }
            uint32_t *mask = NULL;
            if (masked) {
                RomanShape local = *box;
                local.bounds = (RomanWindow){r.left - (float)x, r.top - (float)y, r.right - (float)x, r.bottom - (float)y};
                RomanWindow c = {clip.left - (float)x, clip.top - (float)y, clip.right - (float)x, clip.bottom - (float)y};
                __builtin_memset(alpha, 0, (size_t)n * 4u);
                roman_fill_box((RomanTarget){alpha, n, 1, n}, c, &local, NULL, 0xffffffffu);
                mask = alpha;
            }
            roman_layer_row(dst_row, colors, mask, n, 255u, ROMAN_OVER);
        }
        x += n;
    }
}

void roman_gradient_box(RomanTarget dst, RomanWindow clip, const RomanShape *box, RomanPath *path,
                        int ox, int oy, RomanBrush brush)
{
    if (!box || !path || !path->stop_count) return;
    RomanWindow r = box->bounds;
    RomanGradientCache local;
    bool want_lut = (r.right - r.left) * (r.bottom - r.top) >= 512.0f;
    bool want_d2 = (r.right - r.left) * (r.bottom - r.top) >= 2048.0f;
    if (!roman_gradient_prepare_ex(&local, path, brush, brush.radial ? want_d2 : want_lut)) return;
    roman_gradient_box_impl(dst, clip, box, path, ox, oy, brush, &local);
}

void roman_gradient_box_cached(RomanTarget dst, RomanWindow clip, const RomanShape *box, RomanPath *path,
                               int ox, int oy, RomanBrush brush, const RomanGradientCache *cache)
{
    if (cache) {
        roman_gradient_box_impl(dst, clip, box, path, ox, oy, brush, cache);
        return;
    }
    roman_gradient_box(dst, clip, box, path, ox, oy, brush);
}

bool roman_filter_ex(uint8_t *pixels, uint8_t *scratch, size_t w, size_t h,
                     size_t channels, size_t radius, uint32_t *weights, bool clamp,
                     const RomanAccelOps *ops)
{
    if (!weights && ops && ops->box_blur &&
        ops->box_blur(ops->user, pixels, scratch, w, h, channels, radius, clamp)) {
        return true;
    }
    if (!weights && clamp) return roman_filter_clamp(pixels, scratch, w, h, channels, radius);
    return roman_filter(pixels, scratch, w, h, channels, radius, weights);
}
#endif /* !ROMAN_LITE */
