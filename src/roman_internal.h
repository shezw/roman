/*
 * Roman — Pure C11 Internal Declarations
 * BSD 3-Clause License — see LICENSE.
 */
#ifndef ROMAN_INTERNAL_H
#define ROMAN_INTERNAL_H

#include "roman.h"

#if defined(__clang__) || defined(__GNUC__)
#define ROMAN_NOINLINE __attribute__((noinline))
#else
#define ROMAN_NOINLINE
#endif

#ifdef ROMAN_AMALGAMATION
#define ROMAN_INTERNAL static
#else
#define ROMAN_INTERNAL
#endif

#if !defined(ROMAN_FORCE_SCALAR) && !defined(ROMAN_LITE)
#if defined(__ARM_NEON) && (defined(__AARCH64EL__) || defined(__ARMEL__))
#define ROMAN_NEON 1
#define ROMAN_SIMD 1
#elif defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define ROMAN_SSE2 1
#define ROMAN_SIMD 1
#endif
#endif

#ifdef ROMAN_SIMD
#define ROMAN_SCALAR_FN(name) roman_scalar_##name
#else
#define ROMAN_SCALAR_FN(name) roman_##name
#endif

/* =========================================================================
 * Inline integer & premultiplied ARGB32 helpers (shared by Lite and Full)
 * ========================================================================= */

static inline int32_t roman_min_i32(int32_t a, int32_t b) { return a < b ? a : b; }
static inline int32_t roman_max_i32(int32_t a, int32_t b) { return a > b ? a : b; }

/* Exact round(v / 255) for v in 0..65025 without hardware division. */
static inline uint32_t roman_div255(uint32_t v) {
    uint32_t t = v + 128u;
    return (t + (t >> 8)) >> 8;
}

/* Both lanes compute round(channel * factor / 255), without carry between lanes. */
static inline uint32_t roman_pair(uint32_t pair, uint32_t factor) {
    uint32_t v = (pair & 0x00ff00ffu) * factor + 0x00800080u;
    return ((v + ((v >> 8) & 0x00ff00ffu)) >> 8) & 0x00ff00ffu;
}

static inline uint32_t roman_scale(uint32_t pixel, uint32_t factor) {
    return roman_pair(pixel, factor) | (roman_pair(pixel >> 8, factor) << 8);
}

static inline uint32_t roman_premultiply(uint32_t argb) {
    uint32_t a = argb >> 24;
    if (a == 255u) return argb;
    return (argb & 0xff000000u) | (roman_scale(argb, a) & 0x00ffffffu);
}

/* 4x4 ordered Bayer dithering threshold in 0..15 (branchless bit interleave). */
static inline uint32_t roman_bayer4(int32_t x, int32_t y) {
    uint32_t bx = (uint32_t)(x & 3);
    uint32_t by = (uint32_t)(y & 3);
    uint32_t v = bx ^ by;
    return ((v & 1u) << 3) | ((by & 1u) << 2) | (v & 2u) | ((by & 2u) >> 1);
}

/* =========================================================================
 * Geometry & Bounds (shared by Lite and Full)
 * ========================================================================= */

typedef struct { float x, y; } RomanRadius;

typedef struct {
    float x, y, width, height;
    RomanRadius top_left, top_right, bottom_right, bottom_left;
} RomanBox;

/* Half-open intervals in sixteenths of a pixel. */
typedef struct {
    int32_t left, top, right, bottom;
} RomanBounds;

typedef struct {
    int32_t rx, ry, extent;
} RomanArc;

typedef struct {
    RomanArc tl, tr, br, bl;
    int32_t top, bottom;
} RomanArcs;

typedef void (*RomanSpanFn)(uint32_t *row, int32_t begin, int32_t end, uint32_t src, int32_t samples);

static inline int32_t roman_snap(float v) {
    float scaled = v * 16.0f;
    int32_t n = (int32_t)scaled;
    float fraction = scaled - (float)n;
    return fraction >= 0.5f ? n + 1 : (fraction < -0.5f ? n - 1 : n);
}

static inline void roman_box_set(RomanBox *b, float x, float y, float w, float h, float r) {
    b->x = x; b->y = y; b->width = w; b->height = h;
    b->top_left = (RomanRadius){r, r};
    b->top_right = (RomanRadius){r, r};
    b->bottom_right = (RomanRadius){r, r};
    b->bottom_left = (RomanRadius){r, r};
}

static inline void roman_bounds_empty(RomanBounds *b) {
    b->left = 0; b->top = 0; b->right = 0; b->bottom = 0;
}

static inline void roman_bounds_set(RomanBounds *b, float x, float y, float w, float h) {
    if (!(w > 0.0f && h > 0.0f && w <= 1048576.0f && h <= 1048576.0f &&
          x >= -1048576.0f && x <= 1048576.0f && y >= -1048576.0f && y <= 1048576.0f)) {
        roman_bounds_empty(b);
        return;
    }
    b->left = roman_snap(x);
    b->top = roman_snap(y);
    b->right = roman_snap(x + w);
    b->bottom = roman_snap(y + h);
}

static inline void roman_bounds_crop(RomanBounds *out, RomanBounds a, RomanBounds b) {
    out->left = roman_max_i32(a.left, b.left);
    out->top = roman_max_i32(a.top, b.top);
    out->right = roman_min_i32(a.right, b.right);
    out->bottom = roman_min_i32(a.bottom, b.bottom);
}

static inline bool roman_bounds_visible(RomanBounds b) {
    return b.left < b.right && b.top < b.bottom;
}

/* =========================================================================
 * Lite-included internal functions
 * ========================================================================= */

ROMAN_INTERNAL uint32_t roman_bilinear(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t fx, uint32_t fy);
ROMAN_INTERNAL float roman_distance2(const RomanVertex *points, size_t count, float x, float y);
ROMAN_INTERNAL void roman_rectangle(uint32_t *pixels, size_t stride, RomanBounds area, uint32_t src);
ROMAN_INTERNAL void roman_arcs_prepare(RomanArcs *arcs, const RomanBox *box, RomanBounds b);
ROMAN_INTERNAL void roman_arcs_draw(RomanArcs *arcs, uint32_t *pixels, size_t stride, RomanBounds area, RomanBounds b, uint32_t src);
ROMAN_INTERNAL void roman_arcs_draw_with(RomanArcs *arcs, uint32_t *pixels, size_t stride, RomanBounds area, RomanBounds b, uint32_t src, RomanSpanFn span_fn);
ROMAN_INTERNAL void roman_border(uint32_t *pixels, size_t stride, RomanBounds clip, const RomanBox *outer, const RomanBox *inner, uint32_t argb);
ROMAN_INTERNAL void roman_border_with(uint32_t *pixels, size_t stride, RomanBounds clip, const RomanBox *outer, const RomanBox *inner, uint32_t argb, RomanSpanFn span_fn, bool subtract);
ROMAN_INTERNAL void roman_polyline(uint32_t *pixels, size_t stride, RomanBounds clip, const RomanVertex *points, size_t count, float width, uint32_t color);

/* Scalar vs SIMD row kernels (Lite uses direct roman_*; Full SIMD uses roman_scalar_* + SIMD overrides). */
void roman_span(uint32_t *row, int32_t begin, int32_t end, uint32_t src, int32_t samples);
void roman_over_row(uint32_t *dst, const uint32_t *src, int32_t count, uint32_t opacity);

#ifdef ROMAN_SIMD
ROMAN_INTERNAL void roman_scalar_span(uint32_t *row, int32_t begin, int32_t end, uint32_t src, int32_t samples);
ROMAN_INTERNAL void roman_scalar_over_row(uint32_t *dst, const uint32_t *src, int32_t count, uint32_t opacity);
ROMAN_INTERNAL void roman_scalar_mask_row(uint32_t *row, uint32_t *mask, int32_t count);
ROMAN_INTERNAL void roman_scalar_ink_row(uint32_t *dst, uint8_t *alpha, uint8_t *mask, int32_t count, uint32_t argb);
ROMAN_INTERNAL void roman_scalar_extract_alpha(uint32_t *src, uint8_t *dst, size_t count);
ROMAN_INTERNAL void roman_scalar_argb_to_rgb565(uint16_t *dst, const uint32_t *src, int32_t count, int32_t x, int32_t y, bool swap_bytes, bool dither);
ROMAN_INTERNAL void roman_scalar_rgb565_to_argb(uint32_t *dst, const uint16_t *src, int32_t count, bool swap_bytes);
ROMAN_INTERNAL void roman_scalar_argb_to_rgba8888(uint8_t *dst, const uint32_t *src, int32_t count, bool unpremultiply);
ROMAN_INTERNAL void roman_scalar_layer_row(uint32_t *dst, uint32_t *src, uint32_t *mask, int32_t count, uint32_t opacity, uint32_t op);
ROMAN_INTERNAL void roman_scalar_composite_row(uint32_t *dst, uint32_t *src, uint32_t *mask, int32_t count, uint32_t op, float left, float right, float top, float bottom, bool opaque);
ROMAN_INTERNAL void roman_scalar_tint_row(uint32_t *dst, int32_t count, uint8_t *mask, size_t stride, uint32_t fx, uint32_t fy, bool inverse, bool behind, uint32_t argb);
ROMAN_INTERNAL bool roman_scalar_filter(uint8_t *pixels, uint8_t *scratch, size_t w, size_t h, size_t channels, size_t radius, uint32_t *weights);
ROMAN_INTERNAL bool roman_scalar_filter_clamp(uint8_t *pixels, uint8_t *scratch, size_t w, size_t h, size_t channels, size_t radius);
ROMAN_INTERNAL void roman_scalar_matrix(uint32_t *pixels, size_t count, float *m);
ROMAN_INTERNAL void roman_scalar_project_row(uint32_t *row, int32_t count, uint32_t *source, int32_t width, int32_t height, size_t pitch, double *inverse, int32_t x, int32_t y);
#if defined(ROMAN_NEON) && defined(__aarch64__)
ROMAN_INTERNAL uint32_t roman_scalar_sample4(uint32_t a, uint32_t b, uint32_t c, uint32_t d, float dx, float dy);
#endif
#endif /* ROMAN_SIMD */

/* =========================================================================
 * Full-build internal types & functions (omitted in ROMAN_LITE)
 * ========================================================================= */
#ifndef ROMAN_LITE

typedef struct {
    float x, y, u, v;
    bool implicit;
    uint8_t head; /* 0 continuation, 1 open start, 2 closed start */
    bool tail;
    uint8_t rule; /* 0 continues operand, 1 nonzero, 2 even-odd, 3 nested clip marker */
} RomanEdge;

typedef struct {
    RomanEdge *edges;
    size_t edge_cap;
    size_t count;
    bool invalid;
    uint8_t next_rule;
    uint8_t clip_depth;
    bool intersection;
    size_t first;
    float x, y, mx, my;
} RomanPathCore;

typedef struct {
    float offset;
    uint32_t color; /* straight ARGB */
} RomanStop;

typedef struct {
    uint32_t *pixels;
    size_t pixel_len;
    size_t stride;
    int32_t width, height;
} RomanImage;

typedef struct {
    uint32_t color;
    const RomanStop *stops;
    size_t stop_count;
    RomanImage texture;
    bool nearest;
    bool square;
    bool radial;
    bool conic;
    bool dither;
    uint8_t spread; /* 0 pad, 1 reflect, 2 repeat */
    float fx, fy, fr;
    float a, b, c, d, e, f;
    RomanSpanFn span_fn;
    void (*over_fn)(uint32_t *dst, const uint32_t *src, int32_t count, uint32_t opacity);
    void (*sample_fn)(void *ink_ptr, uint32_t *ramp, uint32_t *row, int32_t x, int32_t y, int32_t count);
} RomanInk;

typedef struct {
    uint32_t *pixels;
    size_t pixel_len;
    size_t stride;
    RomanBounds bounds;
} RomanCanvas;

typedef struct {
    RomanBox box;
    uint32_t argb;
} RomanItem;

typedef struct {
    RomanCanvas target;
    RomanItem *items;
    size_t item_count;
    uint8_t *dirty;
    size_t dirty_len;
    uint32_t *tile_offsets;
    size_t tile_offsets_len;
    uint32_t *tile_items;
    size_t tile_items_len;
    bool has_index;
    bool index_dirty;
    bool index_valid;
    int32_t width, height;
    size_t cols, tile_n;
    uint32_t background;
} RomanScene;

/* Path builder & dash & stroke expansion */
ROMAN_INTERNAL void roman_path_core_attach(RomanPathCore *p, RomanEdge *storage, size_t cap);
ROMAN_INTERNAL bool roman_path_core_ready(const RomanPathCore *p);
ROMAN_INTERNAL void roman_path_core_move_to(RomanPathCore *p, float x, float y);
ROMAN_INTERNAL void roman_path_core_line_to(RomanPathCore *p, float x, float y);
ROMAN_INTERNAL void roman_path_core_quad_to(RomanPathCore *p, float cx, float cy, float x, float y);
ROMAN_INTERNAL void roman_path_core_cubic_to(RomanPathCore *p, float a, float b, float c, float d, float x, float y);
ROMAN_INTERNAL void roman_path_core_finish(RomanPathCore *p, bool closed);
ROMAN_INTERNAL void roman_path_core_operand(RomanPathCore *p, bool even_odd);
ROMAN_INTERNAL void roman_path_core_clip_begin(RomanPathCore *p, bool intersection);
ROMAN_INTERNAL void roman_path_core_clip_end(RomanPathCore *p);
ROMAN_INTERNAL bool roman_path_core_dash(RomanPathCore *dst, const RomanPathCore *src, const double *lengths, size_t n, double phase, double scale);
ROMAN_INTERNAL bool roman_expand_stroke(RomanPathCore *dst, const RomanPathCore *src, float width, uint8_t cap, uint8_t join, float miter_limit, float ma, float mb, float mc, float md);

/* Advanced blend modes */
ROMAN_INTERNAL uint32_t roman_advanced(uint32_t s, uint32_t d, uint32_t op);
ROMAN_INTERNAL void roman_advanced_row(uint32_t *dst, const uint32_t *src, int32_t count, uint32_t op);

/* Image & Ink */
static inline bool roman_image_valid(const RomanImage *img) { return img->width > 0; }
ROMAN_INTERNAL bool roman_image_attach(RomanImage *img, uint32_t *pixels, size_t len, int32_t width, int32_t height, int32_t stride_pixels);
ROMAN_INTERNAL uint32_t roman_image_sample(const RomanImage *img, float x, float y, bool nearest);
ROMAN_INTERNAL void roman_image_sample_affine_at(const RomanImage *img, uint32_t *out, int32_t x, int32_t count, float u_base, float v_base, float du, float dv, bool nearest, uint32_t opacity);
ROMAN_INTERNAL void roman_image_sample_scaled(const RomanImage *img, uint32_t *out, int32_t x, int32_t y, int32_t count, float r_left, float r_top, float w, float h, bool nearest, uint32_t opacity);
ROMAN_INTERNAL void roman_image_sample_area_row(const RomanImage *img, uint32_t *out, int32_t x, int32_t y, int32_t count, float r_left, float r_top, float w, float h, uint32_t opacity);
ROMAN_INTERNAL void roman_image_sample_cubic_row(const RomanImage *img, uint32_t *out, int32_t x, int32_t y, int32_t count, float r_left, float r_top, float w, float h, uint32_t opacity);
ROMAN_INTERNAL void roman_image_row(const RomanImage *img, uint32_t *dst, int32_t y, int32_t left, int32_t right, int32_t coverage_y, float x, float top, float w, float h, bool nearest, uint32_t opacity);

ROMAN_INTERNAL uint32_t roman_ink_sample(const RomanInk *ink, float x, float y);
ROMAN_INTERNAL bool roman_gradient_ramp(const RomanInk *ink, uint32_t *lut);
ROMAN_INTERNAL void roman_sample_strip(const RomanInk *ink, uint32_t *row, int32_t x, int32_t y, int32_t count);
void roman_sample_strip_ramp(const RomanInk *ink, uint32_t *ramp, uint32_t *row, int32_t x, int32_t y, int32_t count);
#ifdef ROMAN_SIMD
ROMAN_INTERNAL void roman_scalar_sample_strip_ramp(const RomanInk *ink, uint32_t *ramp, uint32_t *row, int32_t x, int32_t y, int32_t count);
#endif

/* Rasterizer */
ROMAN_INTERNAL void roman_raster_ramp(uint32_t *pixels, size_t stride, RomanBounds clip, const RomanPathCore *path, const RomanInk *ink, uint32_t *precomputed_ramp, int32_t ox, int32_t oy, bool even_odd, float width, bool flat);
ROMAN_INTERNAL void roman_raster(uint32_t *pixels, size_t stride, RomanBounds clip, const RomanPathCore *path, const RomanInk *ink, int32_t ox, int32_t oy, bool even_odd, float width, bool flat);

/* Canvas & Scene (optional retained box layer) */
ROMAN_INTERNAL bool roman_canvas_attach(RomanCanvas *c, uint32_t *pixels, size_t len, int32_t width, int32_t height, int32_t stride_pixels);
ROMAN_INTERNAL void roman_canvas_clip_from(RomanCanvas *c, const RomanCanvas *parent, float x, float y, float width, float height);
ROMAN_INTERNAL void roman_canvas_paint(const RomanCanvas *c, uint32_t argb);
ROMAN_INTERNAL void roman_canvas_rect(const RomanCanvas *c, float x, float y, float width, float height, uint32_t argb, float radius);
ROMAN_INTERNAL void roman_canvas_fill(const RomanCanvas *c, const RomanBox *box, uint32_t argb);
ROMAN_INTERNAL void roman_canvas_border(const RomanCanvas *c, const RomanBox *outer, const RomanBox *inner, uint32_t argb);
ROMAN_INTERNAL void roman_canvas_image(const RomanCanvas *c, const RomanImage *source, float x, float y, float w, float h, uint8_t opacity, bool nearest);
ROMAN_INTERNAL void roman_canvas_polyline(const RomanCanvas *c, const RomanVertex *points, size_t count, float width, uint32_t argb);
ROMAN_INTERNAL void roman_canvas_fill_path(const RomanCanvas *c, const RomanPathCore *path, uint32_t argb, bool even_odd);
ROMAN_INTERNAL void roman_canvas_stroke_path(const RomanCanvas *c, const RomanPathCore *path, uint32_t argb, float width, bool flat);

ROMAN_INTERNAL bool roman_scene_attach(RomanScene *s, uint32_t *pixels, size_t pixel_len, int32_t width, int32_t height, int32_t stride, RomanItem *items, size_t item_count, uint8_t *dirty, size_t dirty_len, uint32_t background);
ROMAN_INTERNAL size_t roman_scene_tile_count(const RomanScene *s);
ROMAN_INTERNAL bool roman_scene_attach_index(RomanScene *s, uint32_t *tile_offsets, size_t offsets_len, uint32_t *tile_items, size_t items_len);
ROMAN_INTERNAL bool roman_scene_put(RomanScene *s, size_t index, const RomanBox *box, uint32_t argb);
ROMAN_INTERNAL size_t roman_scene_render(RomanScene *s);

#endif /* !ROMAN_LITE */
#endif /* ROMAN_INTERNAL_H */
