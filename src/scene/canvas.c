/*
 * Roman — Borrowed Canvas View
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

ROMAN_INTERNAL bool roman_canvas_attach(RomanCanvas *c, uint32_t *pixels, size_t len,
                                        int32_t width, int32_t height, int32_t stride_pixels) {
    roman_bounds_empty(&c->bounds);
    c->pixels = NULL;
    c->pixel_len = 0u;
    c->stride = 0u;
    if (pixels == NULL || width <= 0 || height <= 0 || stride_pixels < width ||
        width > 1048576 || height > 1048576) return false;
    uint64_t needed = (uint64_t)(height - 1) * (uint64_t)stride_pixels + (uint64_t)width;
    if (needed > (uint64_t)len) return false;
    c->pixels = pixels;
    c->pixel_len = len;
    c->stride = (size_t)stride_pixels;
    c->bounds.right = width * 16;
    c->bounds.bottom = height * 16;
    return true;
}

ROMAN_INTERNAL void roman_canvas_clip_from(RomanCanvas *c, const RomanCanvas *parent,
                                           float x, float y, float width, float height) {
    RomanBounds region;
    roman_bounds_set(&region, x, y, width, height);
    roman_bounds_crop(&c->bounds, region, parent->bounds);
    c->pixels = parent->pixels;
    c->pixel_len = parent->pixel_len;
    c->stride = parent->stride;
}

ROMAN_INTERNAL void roman_canvas_paint(const RomanCanvas *c, uint32_t argb) {
    if (!roman_bounds_visible(c->bounds) || (argb >> 24) == 0u) return;
    roman_rectangle(c->pixels, c->stride, c->bounds, roman_premultiply(argb));
}

ROMAN_INTERNAL void roman_canvas_fill(const RomanCanvas *c, const RomanBox *box, uint32_t argb) {
    if (!roman_bounds_visible(c->bounds) || (argb >> 24) == 0u) return;
    RomanBounds device, area;
    roman_bounds_set(&device, box->x, box->y, box->width, box->height);
    roman_bounds_crop(&area, device, c->bounds);
    if (!roman_bounds_visible(area)) return;
    uint32_t src = roman_premultiply(argb);
    RomanArcs arcs;
    roman_arcs_prepare(&arcs, box, device);
    if (arcs.top == 0 && arcs.bottom == 0) {
        roman_rectangle(c->pixels, c->stride, area, src);
    } else {
        roman_arcs_draw(&arcs, c->pixels, c->stride, area, device, src);
    }
}

ROMAN_INTERNAL void roman_canvas_rect(const RomanCanvas *c, float x, float y, float width, float height,
                                      uint32_t argb, float radius) {
    RomanBox box;
    roman_box_set(&box, x, y, width, height, radius);
    roman_canvas_fill(c, &box, argb);
}

ROMAN_INTERNAL void roman_canvas_border(const RomanCanvas *c, const RomanBox *outer,
                                        const RomanBox *inner, uint32_t argb) {
    if (!roman_bounds_visible(c->bounds) || (argb >> 24) == 0u) return;
    if (inner->width <= 0.0f || inner->height <= 0.0f) { roman_canvas_fill(c, outer, argb); return; }
    roman_border(c->pixels, c->stride, c->bounds, outer, inner, argb);
}

ROMAN_INTERNAL void roman_canvas_image(const RomanCanvas *c, const RomanImage *source,
                                       float x, float y, float w, float h, uint8_t opacity, bool nearest) {
    if (opacity == 0u || !roman_image_valid(source) || !roman_bounds_visible(c->bounds)) return;
    RomanBounds device, area;
    roman_bounds_set(&device, x, y, w, h);
    roman_bounds_crop(&area, device, c->bounds);
    if (!roman_bounds_visible(area)) return;
    for (int32_t j = area.top >> 4; j * 16 < area.bottom; j++) {
        int32_t top = j * 16 > area.top ? j * 16 : area.top;
        int32_t end = j * 16 + 16 < area.bottom ? j * 16 + 16 : area.bottom;
        roman_image_row(source, &c->pixels[(size_t)j * c->stride], j, area.left, area.right,
                        end - top, x, y, w, h, nearest, (uint32_t)opacity);
    }
}

ROMAN_INTERNAL void roman_canvas_polyline(const RomanCanvas *c, const RomanVertex *points,
                                          size_t count, float width, uint32_t argb) {
    if (!roman_bounds_visible(c->bounds)) return;
    roman_polyline(c->pixels, c->stride, c->bounds, points, count, width, argb);
}

ROMAN_INTERNAL void roman_canvas_fill_path(const RomanCanvas *c, const RomanPathCore *path,
                                           uint32_t argb, bool even_odd) {
    RomanInk ink = {0};
    ink.color = roman_premultiply(argb);
    roman_raster(c->pixels, c->stride, c->bounds, path, &ink, 0, 0, even_odd, 0.0f, false);
}

ROMAN_INTERNAL void roman_canvas_stroke_path(const RomanCanvas *c, const RomanPathCore *path,
                                             uint32_t argb, float width, bool flat) {
    if (!(width > 0.0f && width <= 4096.0f)) return;
    RomanInk ink = {0};
    ink.color = roman_premultiply(argb);
    roman_raster(c->pixels, c->stride, c->bounds, path, &ink, 0, 0, false, width, flat);
}

#endif /* !ROMAN_LITE */
