/*
 * Roman — Device-Space Path Builder, Boolean Clips & Dashing
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

static inline float path_absf(float x) { return x < 0.0f ? -x : x; }
static inline bool path_coord_ok(float x) { return x >= -1048576.0f && x <= 1048576.0f; }

ROMAN_INTERNAL void roman_path_core_attach(RomanPathCore *p, RomanEdge *storage, size_t cap) {
    p->edges = storage;
    p->edge_cap = cap;
    p->count = 0u;
    p->invalid = false;
    p->intersection = false;
    p->next_rule = 0u;
    p->clip_depth = 0u;
    p->first = 0u;
    p->x = 0.0f;
    p->y = 0.0f;
    p->mx = 0.0f;
    p->my = 0.0f;
}

ROMAN_INTERNAL bool roman_path_core_ready(const RomanPathCore *p) {
    return !p->invalid && p->first == p->count && p->count <= p->edge_cap && p->count <= 8192u;
}

ROMAN_INTERNAL void roman_path_core_line_to(RomanPathCore *p, float x, float y) {
    if (!path_coord_ok(x) || !path_coord_ok(y)) { p->invalid = true; return; }
    if (x == p->x && y == p->y) return;
    if (p->count >= 8192u) { p->count = 8193u; p->invalid = true; return; }
    if (p->count < p->edge_cap) {
        size_t i = p->count;
        p->edges[i].x = p->x;
        p->edges[i].y = p->y;
        p->edges[i].u = x;
        p->edges[i].v = y;
        p->edges[i].implicit = false;
        p->edges[i].head = (i == p->first) ? 1u : 0u;
        p->edges[i].tail = false;
        p->edges[i].rule = p->next_rule;
        p->next_rule = 0u;
    }
    p->count++;
    p->x = x;
    p->y = y;
}

ROMAN_INTERNAL void roman_path_core_finish(RomanPathCore *p, bool closed) {
    if (p->invalid || p->count == p->first) return;
    size_t n = p->count;
    roman_path_core_line_to(p, p->mx, p->my);
    if (!p->invalid && p->count <= p->edge_cap) {
        if (closed) {
            p->edges[p->first].head = 2u;
        } else {
            p->edges[n - 1u].tail = true;
            if (p->count > n) p->edges[n].implicit = true;
        }
    }
    p->first = p->count;
}

ROMAN_INTERNAL void roman_path_core_operand(RomanPathCore *p, bool even_odd) {
    roman_path_core_finish(p, false);
    p->next_rule = even_odd ? 2u : 1u;
}

static void emit_clip_marker(RomanPathCore *p, uint8_t code) {
    roman_path_core_finish(p, false);
    if (p->invalid) return;
    if (p->count >= 8192u) { p->count = 8193u; p->invalid = true; return; }
    if (p->count < p->edge_cap) {
        size_t i = p->count;
        p->edges[i].x = 0.0f;
        p->edges[i].y = 0.0f;
        p->edges[i].u = 0.0f;
        p->edges[i].v = 0.0f;
        p->edges[i].implicit = true;
        p->edges[i].head = code;
        p->edges[i].tail = false;
        p->edges[i].rule = 3u;
    }
    p->count++;
    p->first = p->count;
}

ROMAN_INTERNAL void roman_path_core_clip_begin(RomanPathCore *p, bool intersection) {
    if (p->clip_depth >= 31u) { p->invalid = true; return; }
    p->clip_depth++;
    emit_clip_marker(p, intersection ? 2u : 1u);
}

ROMAN_INTERNAL void roman_path_core_clip_end(RomanPathCore *p) {
    if (p->clip_depth == 0u) { p->invalid = true; return; }
    p->clip_depth--;
    emit_clip_marker(p, 3u);
}

ROMAN_INTERNAL void roman_path_core_move_to(RomanPathCore *p, float x, float y) {
    if (!path_coord_ok(x) || !path_coord_ok(y)) { p->invalid = true; return; }
    roman_path_core_finish(p, false);
    p->x = x;
    p->y = y;
    p->mx = x;
    p->my = y;
}

ROMAN_INTERNAL void roman_path_core_quad_to(RomanPathCore *p, float cx, float cy, float x, float y) {
    if (p->invalid) return;
    if (!path_coord_ok(cx) || !path_coord_ok(cy) || !path_coord_ok(x) || !path_coord_ok(y)) {
        p->invalid = true;
        return;
    }
    float x0 = p->x, y0 = p->y;
    float k = path_absf(x0 - 2.0f * cx + x);
    float ky = path_absf(y0 - 2.0f * cy + y);
    if (ky > k) k = ky;
    int32_t n = 1;
    if (4.0f * k > 1.0f) {
        float root = __builtin_sqrtf(4.0f * k);
        n = (int32_t)root;
        if ((float)(n * n) < 4.0f * k) n++;
        if (n > 8192) n = 8192;
    }
    float inv_n = 1.0f / (float)n;
    for (int32_t i = 1; i < n; i++) {
        float t = (float)i * inv_n;
        float s = 1.0f - t;
        roman_path_core_line_to(p,
            s * s * x0 + 2.0f * s * t * cx + t * t * x,
            s * s * y0 + 2.0f * s * t * cy + t * t * y);
    }
    roman_path_core_line_to(p, x, y);
}

ROMAN_INTERNAL void roman_path_core_cubic_to(RomanPathCore *p, float a, float b, float c, float d,
                                             float x, float y) {
    if (p->invalid) return;
    if (!path_coord_ok(a) || !path_coord_ok(b) || !path_coord_ok(c) ||
        !path_coord_ok(d) || !path_coord_ok(x) || !path_coord_ok(y)) {
        p->invalid = true;
        return;
    }
    float x0 = p->x, y0 = p->y;
    float k = path_absf(x0 - 2.0f * a + c);
    float ky = path_absf(y0 - 2.0f * b + d);
    float ku = path_absf(a - 2.0f * c + x);
    float kv = path_absf(b - 2.0f * d + y);
    if (ky > k) k = ky;
    if (ku > k) k = ku;
    if (kv > k) k = kv;
    int32_t n = 1;
    if (8.0f * k > 1.0f) {
        float root = __builtin_sqrtf(8.0f * k);
        n = (int32_t)root;
        if ((float)(n * n) < 8.0f * k) n++;
        if (n > 8192) n = 8192;
    }
    float inv_n = 1.0f / (float)n;
    for (int32_t i = 1; i < n; i++) {
        float t = (float)i * inv_n;
        float s = 1.0f - t;
        roman_path_core_line_to(p,
            s * s * s * x0 + 3.0f * s * t * (s * a + t * c) + t * t * t * x,
            s * s * s * y0 + 3.0f * s * t * (s * b + t * d) + t * t * t * y);
    }
    roman_path_core_line_to(p, x, y);
}

ROMAN_INTERNAL bool roman_path_core_dash(RomanPathCore *dst, const RomanPathCore *source,
                                         const double *lengths, size_t n, double phase, double scale) {
    if (!roman_path_core_ready(source) || dst->count != 0u || dst->edges == source->edges ||
        n == 0u || n > 4096u || !(phase >= 0.0 && scale > 0.0 && scale <= 1e30)) return false;
    double period = 0.0;
    for (size_t k = 0; k < n; k++) {
        if (!(lengths[k] >= 0.0 && lengths[k] <= 1e38)) return false;
        period += lengths[k];
    }
    if ((n & 1u) != 0u) period *= 2.0;
    if (!(phase < period)) return false;
    size_t start = 0u;
    while (phase > 0.0 && phase >= lengths[start % n]) {
        phase -= lengths[start % n];
        start++;
        if (start > n * 2u) return false;
    }
    size_t part = start, work = 0u, first = 0u, last_run = 0u;
    double remain = 0.0;
    bool join = false, closed = false, began = false, had_gap = false;
    for (size_t i = 0; i < source->count; i++) {
        RomanEdge e = source->edges[i];
        if (e.implicit) continue;
        if (e.head != 0u) {
            part = start;
            remain = (lengths[part % n] - phase) * scale;
            first = dst->count;
            last_run = dst->count;
            closed = (e.head == 2u);
            began = false;
            join = false;
            had_gap = false;
        }
        float dx = e.u - e.x;
        float dy = e.v - e.y;
        double len = (double)__builtin_sqrtf(dx * dx + dy * dy);
        double pos = 0.0;
        while (pos < len) {
            work++;
            if (work > 262144u) { dst->invalid = true; return false; }
            double end = remain >= len - pos ? len : pos + remain;
            if ((part & 1u) == 0u) {
                if (dst->count >= 8192u) { dst->invalid = true; return false; }
                if (!join) last_run = dst->count;
                if (dst->count < dst->edge_cap) {
                    size_t j = dst->count;
                    float t = (float)(pos / len);
                    float u = (float)(end / len);
                    dst->edges[j].x = e.x + t * dx;
                    dst->edges[j].y = e.y + t * dy;
                    dst->edges[j].u = (end == len) ? e.u : e.x + u * dx;
                    dst->edges[j].v = (end == len) ? e.v : e.y + u * dy;
                    dst->edges[j].implicit = false;
                    dst->edges[j].rule = 0u;
                    dst->edges[j].head = join ? 0u : 1u;
                    dst->edges[j].tail = true;
                    if (join) dst->edges[j - 1u].tail = false;
                    if (e.head != 0u && pos == 0.0) began = true;
                }
                dst->count++;
                join = true;
            } else if (end > pos) {
                join = false;
                had_gap = true;
            }
            if (remain <= len - pos) {
                part++;
                remain = lengths[part % n] * scale;
            } else {
                remain -= len - pos;
            }
            pos = end;
        }
        if (closed && began && join && dst->count <= dst->edge_cap &&
            (i + 1u == source->count || source->edges[i + 1u].head != 0u)) {
            if (!had_gap) {
                dst->edges[first].head = 2u;
                dst->edges[dst->count - 1u].tail = false;
            } else if (last_run > first) {
                size_t a = first, b = last_run - 1u;
                while (a < b) { RomanEdge tmp = dst->edges[a]; dst->edges[a] = dst->edges[b]; dst->edges[b] = tmp; a++; b--; }
                a = last_run; b = dst->count - 1u;
                while (a < b) { RomanEdge tmp = dst->edges[a]; dst->edges[a] = dst->edges[b]; dst->edges[b] = tmp; a++; b--; }
                a = first; b = dst->count - 1u;
                while (a < b) { RomanEdge tmp = dst->edges[a]; dst->edges[a] = dst->edges[b]; dst->edges[b] = tmp; a++; b--; }
                size_t seam = first + (dst->count - last_run);
                dst->edges[seam - 1u].tail = false;
                dst->edges[seam].head = 0u;
            }
        }
    }
    dst->first = dst->count;
    return roman_path_core_ready(dst);
}

#endif /* !ROMAN_LITE */
