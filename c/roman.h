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
/* Borrowed, suitably aligned workspace. A failed finish reports the exact
 * edge count so the caller can resize before rendering. Coordinates are
 * absolute device pixels. Reuse a path for any number of clipped tiles. */
typedef struct RomanPath RomanPath;
typedef struct {
    uint32_t color;
    float a,b,c,d,e,f; /* inverse device-to-brush mapping */
    bool radial, nearest, square;
    float fx,fy,fr; /* focal circle, relative to the unit end circle */
    uint8_t spread; /* 0 pad, 1 reflect, 2 repeat */
    RomanTarget texture; /* optional, borrowed */
} RomanBrush;
size_t roman_path_bytes(size_t edges, size_t stops);
RomanPath *roman_path_begin(void *memory, size_t edges, size_t stops);
void roman_operand(RomanPath *path, bool even_odd, bool intersection);
void roman_move(RomanPath *path, float x, float y);
void roman_line(RomanPath *path, float x, float y);
void roman_cubic(RomanPath *path, const float xy[6]);
void roman_close(RomanPath *path);
size_t roman_finish(RomanPath *path);
/* Fill a second, empty workspace. Phase is normalized to [0,period).
 * Returns required edge count or SIZE_MAX for invalid/over-limit geometry. */
size_t roman_dash(RomanPath *dst, RomanPath *src, const double *lengths, size_t n, double phase, double scale);
/* Reuse one path for fill and stroke with different gradients. */
bool roman_use_stops(RomanPath *path, size_t count);
void roman_stop(RomanPath *path, size_t i, float offset, uint32_t argb);
void roman_draw_path(RomanTarget dst, RomanWindow clip, RomanPath *path, int ox, int oy,
                     RomanBrush brush, bool even_odd, float stroke_width, bool flat);
bool roman_target_valid(RomanTarget dst);
void roman_fill_box(RomanTarget dst, RomanWindow clip, const RomanShape *box, const RomanShape *hole, uint32_t straight_argb);
void roman_draw_image(RomanTarget dst, RomanWindow clip, RomanTarget source, RomanWindow area,
                      uint8_t opacity, bool nearest);
/* Unconditional replacement in an integer window, including transparent clears. */
void roman_clear_rect(RomanTarget dst, int x, int y, int width, int height, uint32_t straight_argb);
/* Composite a pre-clipped row of count pixels. Rows may not overlap. */
void roman_blend_row(uint32_t *dst, const uint32_t *src, int32_t count, uint8_t opacity);
void roman_mask_row(uint32_t *row, uint32_t *mask, int32_t count);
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
void roman_ink_row(uint32_t *dst, uint8_t *alpha, uint8_t *mask, int32_t count, uint32_t straight_argb);
void roman_extract_alpha(uint32_t *src, uint8_t *dst, size_t count);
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
/* Geometry, sampling and layer planning share device-space coordinates. */
bool roman_inverse3(const double m[9], double out[9]);
void roman_project_row(uint32_t *row, int32_t count, uint32_t *src, int32_t width, int32_t height,
                       size_t stride, double *inverse, int32_t x, int32_t y);
void roman_halo(uint32_t *dst, int32_t w, int32_t h, uint32_t *src, int32_t sw, int32_t sh, int32_t x, int32_t y);
void roman_matrix(uint32_t *pixels, size_t count, float *rgba4x5);
int32_t roman_tile_size(int32_t remaining, int32_t limit);
bool roman_tile_next(int32_t *x, int32_t *y, int32_t width, int32_t height,
                     int32_t left, int32_t right, int32_t bottom);
void roman_gradient_box(RomanTarget dst, RomanWindow clip, const RomanShape *shape, RomanPath *path,
                        int ox, int oy, RomanBrush brush);
#ifdef __cplusplus
}
#endif
#endif
