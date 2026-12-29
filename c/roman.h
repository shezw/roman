/* Borrowed, premultiplied native ARGB32. All strides count pixels.
 * A window is a half-open rectangle in absolute device coordinates. */
#ifndef ROMAN_H
#define ROMAN_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { uint32_t *pixels; int32_t width, height, stride; } RomanTarget;
typedef struct { float left, top, right, bottom; } RomanWindow;
typedef struct { RomanWindow bounds; float rx[4], ry[4]; } RomanShape; /* TL TR BR BL */
enum { ROMAN_LINE_MAX=32 };
typedef struct { float x, y; } RomanVertex;
/* Up to ROMAN_LINE_MAX device-space points. The offset is the tile origin. */
void roman_draw_line(RomanTarget dst, RomanWindow clip, const RomanVertex *points, size_t count,
                     float x, float y, float width, uint32_t straight_argb);
bool roman_target_valid(RomanTarget dst);
void roman_fill_box(RomanTarget dst, RomanWindow clip, const RomanShape *box, const RomanShape *hole, uint32_t straight_argb);
/* Fill (box \ hole) for any rounded box and hole, including offset holes that extend past box. */
void roman_fill_box_diff(RomanTarget dst, RomanWindow clip, const RomanShape *box, const RomanShape *hole, uint32_t straight_argb);
/* Unconditional replacement in an integer window, including transparent clears. */
void roman_clear_rect(RomanTarget dst, int x, int y, int width, int height, uint32_t straight_argb);
/* Composite a pre-clipped row of count pixels. Rows may not overlap. */
void roman_blend_row(uint32_t *dst, const uint32_t *src, int32_t count, uint8_t opacity);
void roman_mask_row(uint32_t *row, uint32_t *mask, int32_t count);
void roman_ink_row(uint32_t *dst, uint8_t *alpha, uint8_t *mask, int32_t count, uint32_t straight_argb);
void roman_extract_alpha(uint32_t *src, uint8_t *dst, size_t count);
/* Row-level pixel format conversions (RGB565 + Bayer dithering, RGBA8888). */
void roman_argb_to_rgb565(uint16_t *dst, const uint32_t *src, int32_t count,
                          int32_t x, int32_t y, bool swap_bytes, bool dither);
void roman_rgb565_to_argb(uint32_t *dst, const uint16_t *src, int32_t count, bool swap_bytes);
void roman_argb_to_rgba8888(uint8_t *dst, const uint32_t *src, int32_t count, bool unpremultiply);
int32_t roman_tile_size(int32_t remaining, int32_t limit);
bool roman_tile_next(int32_t *x, int32_t *y, int32_t width, int32_t height,
                     int32_t left, int32_t right, int32_t bottom);
/* Lock-free strip partitioning for multi-core CPU rendering (no shared mutable state).
 * Workers call roman_slice_band / roman_slice_clip with index in [0, workers) and
 * render the same immutable RomanPath / RomanShape / RomanTarget concurrently. */
bool roman_slice_band(int32_t total, int32_t index, int32_t workers, int32_t *start, int32_t *end);
bool roman_slice_clip(RomanWindow clip, int32_t index, int32_t workers, RomanWindow *out);
/* Optional thin 2D hardware delegate hooks (RGA, DMA2D, PXP, GPU blitter).
 * Each callback returns true if handled in hardware, or false to fall back to CPU/SIMD.
 * Stateless by design: pass NULL or leave individual hooks NULL for zero overhead. */
typedef struct {
    void *user;
    bool (*clear_rect)(void *user, RomanTarget dst, int x, int y, int w, int h, uint32_t premul_argb);
    bool (*blit_over)(void *user, RomanTarget dst, int dx, int dy,
                      RomanTarget src, int sx, int sy, int w, int h, uint8_t opacity);
    bool (*scaled_blit)(void *user, RomanTarget dst, RomanWindow clip,
                        RomanTarget src, RomanWindow area, uint8_t opacity, bool nearest);
    bool (*box_blur)(void *user, uint8_t *pixels, uint8_t *scratch,
                     size_t w, size_t h, size_t channels, size_t radius, bool clamp);
} RomanAccelOps;
void roman_clear_rect_ex(RomanTarget dst, int x, int y, int width, int height,
                         uint32_t straight_argb, const RomanAccelOps *ops);
#ifndef ROMAN_LITE
/* Borrowed, suitably aligned workspace. A failed finish reports the exact
 * edge count so the caller can resize before rendering. Coordinates are
 * absolute device pixels. Reuse a path for any number of clipped tiles. */
typedef struct RomanPath RomanPath;
typedef struct {
    uint32_t color;
    float a,b,c,d,e,f; /* inverse device-to-brush mapping */
    bool radial, nearest, square, conic; /* conic: angular gradient around (u,v)=(0,0) */
    float fx,fy,fr; /* focal circle (radial) or start_rad, sweep_rad (conic) */
    uint8_t spread; /* 0 pad, 1 reflect, 2 repeat */
    bool dither; /* 4x4 Bayer ordered gradient dithering (reduces 8-bit banding) */
    bool dst_empty; /* caller guarantees dst pixels in clip are 0x00000000 (skip read-modify-write) */
    RomanTarget texture; /* optional, borrowed */
} RomanBrush;
enum { ROMAN_JOIN_MITER=0, ROMAN_JOIN_ROUND=1, ROMAN_JOIN_BEVEL=2 };
enum { ROMAN_CAP_BUTT=0, ROMAN_CAP_ROUND=1, ROMAN_CAP_SQUARE=2 };
size_t roman_path_bytes(size_t edges, size_t stops);
RomanPath *roman_path_begin(void *memory, size_t edges, size_t stops);
void roman_operand(RomanPath *path, bool even_odd, bool intersection);
void roman_clip_begin(RomanPath *path, bool intersection);
void roman_clip_end(RomanPath *path);
void roman_move(RomanPath *path, float x, float y);
void roman_line(RomanPath *path, float x, float y);
void roman_quad(RomanPath *path, float cx, float cy, float x, float y);
void roman_cubic(RomanPath *path, const float xy[6]);
void roman_close(RomanPath *path);
size_t roman_finish(RomanPath *path);
/* Fill a second, empty workspace. Phase is normalized to [0,period).
 * Returns required edge count or SIZE_MAX for invalid/over-limit geometry. */
size_t roman_dash(RomanPath *dst, RomanPath *src, const double *lengths, size_t n, double phase, double scale);
/* Expand explicit stroke edges of src into closed nonzero-fill polygons in dst.
 * mat2x2 ({a,b,c,d}) transforms local pen offsets into device space (NULL => identity).
 * Returns required edge count or SIZE_MAX for invalid/over-limit geometry. */
size_t roman_stroke_expand(RomanPath *dst, RomanPath *src, float width,
                           uint8_t cap, uint8_t join, float miter_limit,
                           const float mat2x2[4]);
/* Reuse one path for fill and stroke with different gradients. */
bool roman_use_stops(RomanPath *path, size_t count);
void roman_stop(RomanPath *path, size_t i, float offset, uint32_t argb);
void roman_draw_path(RomanTarget dst, RomanWindow clip, RomanPath *path, int ox, int oy,
                     RomanBrush brush, bool even_odd, float stroke_width, bool flat);
void roman_draw_image(RomanTarget dst, RomanWindow clip, RomanTarget source, RomanWindow area,
                      uint8_t opacity, bool nearest);
/* Alias-free fractional-coverage box-area downsampling draw (best for >2x minification). */
void roman_draw_image_area(RomanTarget dst, RomanWindow clip, RomanTarget source, RomanWindow area,
                           uint8_t opacity);
/* High-quality 4x4 Mitchell-Netravali bicubic upsampling draw (crisp, ring-free). */
void roman_draw_image_cubic(RomanTarget dst, RomanWindow clip, RomanTarget source, RomanWindow area,
                            uint8_t opacity);
/* Premultiplied ARGB32 row kernels. Source, mask, transform and weights are
 * borrowed read-only. Row lengths and source pitch count pixels. */
extern const uint32_t ROMAN_CLEAR, ROMAN_SRC, ROMAN_DST, ROMAN_OVER, ROMAN_DST_OVER,
    ROMAN_IN, ROMAN_DST_IN, ROMAN_OUT, ROMAN_DST_OUT, ROMAN_ATOP, ROMAN_DST_ATOP,
    ROMAN_XOR, ROMAN_ADD, ROMAN_MULTIPLY, ROMAN_SCREEN, ROMAN_OVERLAY, ROMAN_DARKEN, ROMAN_LIGHTEN,
    ROMAN_COLOR_DODGE, ROMAN_COLOR_BURN, ROMAN_HARD_LIGHT, ROMAN_SOFT_LIGHT, ROMAN_DIFFERENCE,
    ROMAN_EXCLUSION, ROMAN_HUE, ROMAN_SATURATION, ROMAN_COLOR, ROMAN_LUMINOSITY;
void roman_layer_row(uint32_t *dst, uint32_t *src, uint32_t *mask, int32_t count, uint32_t opacity, uint32_t op);
uint32_t roman_compose(uint32_t src, uint32_t dst, uint32_t op);
/* ARGB mask alpha replaces clip. Clip coordinates are relative to this row. */
void roman_composite_row(uint32_t *dst, uint32_t *src, uint32_t *mask, int32_t count, uint32_t op,
                         float left, float right, float top, float bottom, bool opaque);
/* A8 stride in bytes. Phases 0..127, supply an extra column/row for nonzero phases. */
void roman_tint_row(uint32_t *dst, int32_t count, uint8_t *mask, size_t stride,
                    uint32_t fx, uint32_t fy, bool inverse, bool behind, uint32_t straight_argb);
uint32_t roman_sample4(uint32_t a, uint32_t b, uint32_t c, uint32_t d, float dx, float dy);
/* Transform [a,b,c,d,e,f] maps absolute device coordinates into a unit tile.
 * Repeat bits X=1, Y=2. Opacity 0..255 modulates the coverage already in dst. */
void roman_pattern_row(uint32_t *dst, int32_t count, uint32_t *src, size_t w, size_t h, size_t pitch,
                       double *matrix, double x, double y, uint32_t repeat, bool smooth, uint32_t opacity);
/* Two tight, disjoint w*h*channels byte buffers. NULL weights select a box,
 * otherwise supply 2*radius+1 normalized Q16 taps. The exterior is transparent. */
bool roman_filter(uint8_t *pixels, uint8_t *scratch, size_t w, size_t h,
                  size_t channels, size_t radius, uint32_t *weights);
/* Two separable edge-clamped box passes (no transparent exterior / no halo needed). */
bool roman_filter_clamp(uint8_t *pixels, uint8_t *scratch, size_t w, size_t h,
                        size_t channels, size_t radius);
/* Geometry, sampling and layer planning share device-space coordinates. */
bool roman_inverse3(const double m[9], double out[9]);
void roman_project_row(uint32_t *row, int32_t count, uint32_t *src, int32_t width, int32_t height,
                       size_t stride, double *inverse, int32_t x, int32_t y);
void roman_halo(uint32_t *dst, int32_t w, int32_t h, uint32_t *src, int32_t sw, int32_t sh, int32_t x, int32_t y);
void roman_matrix(uint32_t *pixels, size_t count, float *rgba4x5);
void roman_gradient_box(RomanTarget dst, RomanWindow clip, const RomanShape *shape, RomanPath *path,
                        int ox, int oy, RomanBrush brush);
/* Caller-owned precomputed gradient LUT workspace (513-entry color ramp + optional
 * 1025-entry concentric radial d^2 LUT). Prepare once, then share read-only across
 * tiles or multi-core strip workers without rebuilding LUTs per band. */
typedef struct {
    uint32_t ramp[513];
    uint32_t d2_lut[1025];
    float d2_r0_sq;
    float d2_inv_dr2;
    float r_max_sq;
    bool has_ramp;
    bool has_d2;
    bool all_opaque;
    bool radial_zero_out;
} RomanGradientCache;
bool roman_gradient_prepare(RomanGradientCache *cache, RomanPath *path, RomanBrush brush);
void roman_gradient_box_cached(RomanTarget dst, RomanWindow clip, const RomanShape *shape,
                               RomanPath *path, int ox, int oy, RomanBrush brush,
                               const RomanGradientCache *cache);
void roman_draw_path_cached(RomanTarget dst, RomanWindow clip, RomanPath *path, int ox, int oy,
                            RomanBrush brush, bool even_odd, float stroke_width, bool flat,
                            const RomanGradientCache *cache);
void roman_draw_image_ex(RomanTarget dst, RomanWindow clip, RomanTarget source, RomanWindow area,
                         uint8_t opacity, bool nearest, const RomanAccelOps *ops);
bool roman_filter_ex(uint8_t *pixels, uint8_t *scratch, size_t w, size_t h,
                     size_t channels, size_t radius, uint32_t *weights, bool clamp,
                     const RomanAccelOps *ops);
#endif /* !ROMAN_LITE */
#ifdef __cplusplus
}
#endif
#endif
