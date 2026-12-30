/*
 * Roman — Zero-Heap Stroke-to-Fill Contour Expansion
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

static float stroke_cos(float a) {
    const float twopi = 6.2831853f;
    const float pi = 3.14159265f;
    const float halfpi = 1.57079633f;
    const float inv2pi = 0.15915494f;
    int32_t k = (int32_t)(a * inv2pi + (a >= 0.0f ? 0.5f : -0.5f));
    float x = a - (float)k * twopi;
    if (x < 0.0f) x = -x;
    float sign = 1.0f;
    if (x > halfpi) { x = pi - x; sign = -1.0f; }
    float x2 = x * x;
    return sign * (1.0f + x2 * (-0.4999999f + x2 * (0.0416663f + x2 * (-0.00138537f + x2 * 0.00002315f))));
}

static float stroke_sin(float a) {
    return stroke_cos(a - 1.57079633f);
}

static float stroke_atan2(float y, float x) {
    const float pi = 3.14159265f;
    const float halfpi = 1.57079633f;
    float ax = x < 0.0f ? -x : x;
    float ay = y < 0.0f ? -y : y;
    if (ax == 0.0f && ay == 0.0f) return 0.0f;
    bool swap = ay > ax;
    float z = swap ? ax / ay : ay / ax;
    float z2 = z * z;
    float r = z * (0.999866f + z2 * (-0.3302995f + z2 * (0.180141f + z2 * (-0.085133f + z2 * 0.0208351f))));
    if (swap) r = halfpi - r;
    if (x < 0.0f) r = pi - r;
    if (y < 0.0f) r = -r;
    return r;
}

typedef struct {
    float ma, mb, mc, md;
    float ia, ib, ic, id;
    float radius;
    float max_scale;
} StrokePen;

static bool pen_init(StrokePen *pen, float width, float a, float b, float c, float d) {
    if (!(width > 0.0f && width <= 4096.0f)) return false;
    float det = a * d - b * c;
    if (!(det > 1e-12f || det < -1e-12f)) return false;
    float inv = 1.0f / det;
    pen->ma = a; pen->mb = b; pen->mc = c; pen->md = d;
    pen->ia = d * inv; pen->ib = -b * inv;
    pen->ic = -c * inv; pen->id = a * inv;
    pen->radius = width * 0.5f;
    float s0 = __builtin_sqrtf(a * a + b * b);
    float s1 = __builtin_sqrtf(c * c + d * d);
    pen->max_scale = s0 > s1 ? s0 : s1;
    return pen->max_scale > 0.0f && pen->max_scale <= 1048576.0f;
}

static bool pen_local_dir(const StrokePen *pen, float dx, float dy, float *tx, float *ty) {
    float lx = pen->ia * dx + pen->ic * dy;
    float ly = pen->ib * dx + pen->id * dy;
    float len2 = lx * lx + ly * ly;
    if (!(len2 > 0.0f)) return false;
    float inv = 1.0f / __builtin_sqrtf(len2);
    *tx = lx * inv;
    *ty = ly * inv;
    return true;
}

static inline float pen_dev_x(const StrokePen *pen, float lx, float ly) { return pen->ma * lx + pen->mc * ly; }
static inline float pen_dev_y(const StrokePen *pen, float lx, float ly) { return pen->mb * lx + pen->md * ly; }

static int32_t pen_arc_steps(const StrokePen *pen, float angle) {
    float a = angle < 0.0f ? -angle : angle;
    float dev_r = pen->radius * pen->max_scale;
    const float tol = 0.125f;
    if (dev_r <= tol) return 2;
    float max_step = __builtin_sqrtf(8.0f * tol / dev_r);
    if (max_step <= 0.0f) return 64;
    int32_t n = (int32_t)(a / max_step) + 1;
    if (n < 2) n = 2;
    if (n > 64) n = 64;
    return n;
}

static void emit_quad(RomanPathCore *dst, float x0, float y0, float x1, float y1,
                      float x2, float y2, float x3, float y3) {
    roman_path_core_move_to(dst, x0, y0);
    roman_path_core_line_to(dst, x1, y1);
    roman_path_core_line_to(dst, x2, y2);
    roman_path_core_line_to(dst, x3, y3);
    roman_path_core_finish(dst, true);
}

static void emit_round_arc(RomanPathCore *dst, const StrokePen *pen, float cx, float cy,
                           float a0, float sweep) {
    int32_t steps = pen_arc_steps(pen, sweep);
    float r = pen->radius;
    roman_path_core_move_to(dst, cx, cy);
    for (int32_t i = 0; i <= steps; i++) {
        float ang = a0 + sweep * ((float)i / (float)steps);
        float lx = stroke_cos(ang) * r;
        float ly = stroke_sin(ang) * r;
        roman_path_core_line_to(dst, cx + pen_dev_x(pen, lx, ly), cy + pen_dev_y(pen, lx, ly));
    }
    roman_path_core_finish(dst, true);
}

static void emit_cap(RomanPathCore *dst, const StrokePen *pen, float px, float py,
                     float tx, float ty, uint8_t cap) {
    if (cap == 0u) return;
    float r = pen->radius;
    if (cap == 2u) {
        float nx = -ty * r, ny = tx * r;
        float ex = tx * r, ey = ty * r;
        float dx_n = pen_dev_x(pen, nx, ny), dy_n = pen_dev_y(pen, nx, ny);
        float dx_e = pen_dev_x(pen, ex, ey), dy_e = pen_dev_y(pen, ex, ey);
        emit_quad(dst,
                  px - dx_n, py - dy_n,
                  px + dx_n, py + dy_n,
                  px + dx_n + dx_e, py + dy_n + dy_e,
                  px - dx_n + dx_e, py - dy_n + dy_e);
        return;
    }
    float a0 = stroke_atan2(tx, -ty);
    emit_round_arc(dst, pen, px, py, a0, -3.14159265f);
}

static void emit_join(RomanPathCore *dst, const StrokePen *pen, float px, float py,
                      float t0x, float t0y, float t1x, float t1y, uint8_t join, float miter_limit) {
    float cross = t0x * t1y - t0y * t1x;
    float dot = t0x * t1x + t0y * t1y;
    if (cross > -1e-5f && cross < 1e-5f) {
        if (dot < 0.0f && join == 1u) emit_cap(dst, pen, px, py, t0x, t0y, 1u);
        return;
    }
    float r = pen->radius;
    float s = cross > 0.0f ? -1.0f : 1.0f;
    float n0x = -t0y * s * r, n0y = t0x * s * r;
    float n1x = -t1y * s * r, n1y = t1x * s * r;
    if (join == 1u) {
        float a0 = stroke_atan2(n0y, n0x);
        float a1 = stroke_atan2(n1y, n1x);
        float sweep = a1 - a0;
        const float pi = 3.14159265f, twopi = 6.2831853f;
        if (s < 0.0f) {
            while (sweep < 0.0f) sweep += twopi;
            while (sweep > pi) sweep -= twopi;
            emit_round_arc(dst, pen, px, py, a1, -sweep);
        } else {
            while (sweep > 0.0f) sweep -= twopi;
            while (sweep < -pi) sweep += twopi;
            emit_round_arc(dst, pen, px, py, a0, sweep);
        }
        return;
    }
    float ox0 = px + pen_dev_x(pen, n0x, n0y), oy0 = py + pen_dev_y(pen, n0x, n0y);
    float ox1 = px + pen_dev_x(pen, n1x, n1y), oy1 = py + pen_dev_y(pen, n1x, n1y);
    if (join == 0u) {
        float denom = 1.0f + dot;
        float ml = miter_limit > 0.0f ? miter_limit : 4.0f;
        if (denom > 1e-6f && (2.0f <= ml * ml * denom)) {
            float bx = (n0x + n1x) / denom;
            float by = (n0y + n1y) / denom;
            float mx = px + pen_dev_x(pen, bx, by);
            float my = py + pen_dev_y(pen, bx, by);
            if (s < 0.0f) emit_quad(dst, px, py, ox1, oy1, mx, my, ox0, oy0);
            else emit_quad(dst, px, py, ox0, oy0, mx, my, ox1, oy1);
            return;
        }
    }
    roman_path_core_move_to(dst, px, py);
    if (s < 0.0f) {
        roman_path_core_line_to(dst, ox1, oy1);
        roman_path_core_line_to(dst, ox0, oy0);
    } else {
        roman_path_core_line_to(dst, ox0, oy0);
        roman_path_core_line_to(dst, ox1, oy1);
    }
    roman_path_core_finish(dst, true);
}

ROMAN_INTERNAL bool roman_expand_stroke(RomanPathCore *dst, const RomanPathCore *source,
                                        float width, uint8_t cap, uint8_t join, float miter_limit,
                                        float ma, float mb, float mc, float md) {
    if (!roman_path_core_ready(source) || dst->count != 0u || dst->edges == source->edges) return false;
    StrokePen pen;
    if (!pen_init(&pen, width, ma, mb, mc, md)) return false;
    float r = pen.radius;
    size_t i = 0u;
    while (i < source->count) {
        RomanEdge first_e = source->edges[i];
        if (first_e.implicit || first_e.rule == 3u) { i++; continue; }
        bool closed = (first_e.head == 2u);
        size_t sub_start = i;
        i++;
        while (i < source->count) {
            RomanEdge e = source->edges[i];
            if (e.implicit || e.head != 0u || e.rule == 3u) break;
            i++;
        }
        size_t sub_end = i;
        bool has_prev = false;
        float prev_tx = 0.0f, prev_ty = 0.0f;
        float first_tx = 0.0f, first_ty = 0.0f;
        float first_x = 0.0f, first_y = 0.0f;
        float last_x = 0.0f, last_y = 0.0f;
        for (size_t k = sub_start; k < sub_end; k++) {
            RomanEdge e = source->edges[k];
            float tx = 0.0f, ty = 0.0f;
            if (!pen_local_dir(&pen, e.u - e.x, e.v - e.y, &tx, &ty)) continue;
            float nx = -ty * r, ny = tx * r;
            float dx = pen_dev_x(&pen, nx, ny);
            float dy = pen_dev_y(&pen, nx, ny);
            emit_quad(dst,
                      e.x - dx, e.y - dy,
                      e.x + dx, e.y + dy,
                      e.u + dx, e.v + dy,
                      e.u - dx, e.v - dy);
            if (has_prev) {
                emit_join(dst, &pen, e.x, e.y, prev_tx, prev_ty, tx, ty, join, miter_limit);
            } else {
                first_tx = tx; first_ty = ty;
                first_x = e.x; first_y = e.y;
                has_prev = true;
            }
            prev_tx = tx; prev_ty = ty;
            last_x = e.u; last_y = e.v;
        }
        if (has_prev) {
            if (closed) {
                emit_join(dst, &pen, first_x, first_y, prev_tx, prev_ty, first_tx, first_ty, join, miter_limit);
            } else {
                emit_cap(dst, &pen, first_x, first_y, -first_tx, -first_ty, cap);
                emit_cap(dst, &pen, last_x, last_y, prev_tx, prev_ty, cap);
            }
        }
    }
    return roman_path_core_ready(dst);
}

#endif /* !ROMAN_LITE */
