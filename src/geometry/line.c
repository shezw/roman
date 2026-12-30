/*
 * Roman — Polyline Distance Geometry
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

/* Squared distance to the nearest point of an open, round-joined polyline. */
ROMAN_INTERNAL float roman_distance2(const RomanVertex *points, size_t count, float x, float y) {
    float best = 1.0e20f;
    for (size_t i = 1; i < count; i++) {
        float dx = points[i].x - points[i - 1].x;
        float dy = points[i].y - points[i - 1].y;
        float px = x - points[i - 1].x;
        float py = y - points[i - 1].y;
        float length2 = dx * dx + dy * dy;
        float dot = px * dx + py * dy;
        float k = 0.0f;
        if (dot > 0.0f && length2 > 0.0f) k = dot >= length2 ? 1.0f : dot / length2;
        float u = px - k * dx;
        float v = py - k * dy;
        float d = u * u + v * v;
        if (d < best) best = d;
    }
    return best;
}
