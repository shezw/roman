/*
 * Roman · Pure C11 Core & Exhaustive Reference Unit Tests
 * BSD 3-Clause License — see LICENSE.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "roman_internal.h"

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static int test_borrow_storage(void) {
    uint32_t buffer[17];
    for (int i = 0; i < 17; i++) buffer[i] = 0xdeadbeefu;
    RomanCanvas c = {0};
    CHECK(roman_canvas_attach(&c, buffer + 1, 13, 3, 3, 5));
    roman_canvas_rect(&c, -20.0f, -10.0f, 64.0f, 64.0f, 0xff123456u, 0.0f);
    CHECK(!roman_canvas_attach(&c, buffer + 1, 13, 3, 3, 2));
    roman_canvas_paint(&c, 0xffffffffu);
    CHECK(!roman_canvas_attach(&c, buffer + 1, 13, 4, 3, 5));
    CHECK(!roman_canvas_attach(&c, buffer + 1, 13, 1, 1048576, 2147483647));
    CHECK(!roman_canvas_attach(&c, buffer + 1, 13, 0, 1, 1));
    CHECK(!roman_canvas_attach(&c, buffer + 1, 13, 1, -1, 1));
    for (int i = 0; i < 17; i++) {
        bool inside = i >= 1 && i <= 13 && (i - 1) % 5 < 3;
        CHECK(buffer[i] == (inside ? 0xff123456u : 0xdeadbeefu));
    }
    return 0;
}

static int test_premul_and_over(void) {
    uint32_t p[3] = {0};
    RomanCanvas c = {0};
    CHECK(roman_canvas_attach(&c, p, 3, 3, 1, 3));
    roman_canvas_rect(&c, 0.0f, 0.0f, 2.0f, 1.0f, 0x80ff0000u, 0.0f);
    roman_canvas_rect(&c, 1.0f, 0.0f, 2.0f, 1.0f, 0x800000ffu, 0.0f);
    roman_canvas_paint(&c, 0x00ff00ffu);
    CHECK(p[0] == 0x80800000u && p[2] == 0x80000080u);
    CHECK(p[1] == 0xc0400080u);
    roman_canvas_rect(&c, 2.0f, 0.0f, 1.0f, 1.0f, 0x800000ffu, 0.0f);
    CHECK(p[2] == 0xc00000c0u);
    return 0;
}

static int test_clip_intersect(void) {
    uint32_t p[12] = {0};
    RomanCanvas c = {0}, a = {0}, b = {0};
    CHECK(roman_canvas_attach(&c, p, 12, 4, 3, 4));
    roman_canvas_clip_from(&a, &c, 1.5f, 0.0f, 2.0f, 3.0f);
    roman_canvas_clip_from(&b, &a, -2.0f, 1.25f, 5.0f, 0.5f);
    roman_canvas_rect(&b, 1.5f, 1.0f, 3.0f, 1.0f, 0xffffffffu, 0.0f);
    CHECK(p[5] == 0x40404040u && p[6] == 0x80808080u);
    CHECK(p[4] == 0u && p[7] == 0u && p[2] == 0u && p[10] == 0u);
    roman_canvas_clip_from(&b, &a, 0.0f, 0.0f, 1.0f, 1.0f);
    roman_canvas_paint(&b, 0xffffffffu);
    roman_canvas_rect(&c, 0.0f, 0.0f, 1.0f, 1.0f, 0xffabcdefu, 0.0f);
    CHECK(p[0] == 0xffabcdefu && p[1] == 0u);
    return 0;
}

static int test_degenerate_subpixel(void) {
    uint32_t p[4] = {0};
    RomanCanvas c = {0};
    CHECK(roman_canvas_attach(&c, p, 4, 2, 2, 2));
    roman_canvas_rect(&c, 0.0f, 0.0f, 0.0f, 20.0f, 0xffffffffu, 0.0f);
    roman_canvas_rect(&c, 1.0f, 1.0f, -1.0f, 1.0f, 0xffffffffu, 0.0f);
    roman_canvas_rect(&c, 2.0f, 0.0f, 20.0f, 20.0f, 0xffffffffu, 0.0f);
    roman_canvas_rect(&c, -1048576.0f, 0.0f, 1048576.0f, 2.0f, 0xffffffffu, 0.0f);
    roman_canvas_rect(&c, 0.25f, 0.25f, 0.5f, 0.25f, 0xffffffffu, 0.0f);
    roman_canvas_rect(&c, 1.0f, 1.0f, 0.0625f, 0.0625f, 0xffffffffu, 0.0f);
    CHECK(p[0] == 0x20202020u && p[3] == 0x01010101u);
    CHECK(p[1] == 0u && p[2] == 0u);
    return 0;
}

static int test_corner_fitting(void) {
    uint32_t p[64] = {0}, q[64] = {0};
    RomanCanvas c = {0}, d = {0};
    RomanBox b = {0};
    CHECK(roman_canvas_attach(&c, p, 64, 8, 8, 8) && roman_canvas_attach(&d, q, 64, 8, 8, 8));
    CHECK(sizeof(RomanBox) == 48);
    roman_box_set(&b, 0.0f, 0.0f, 8.0f, 8.0f, 0.0f);
    b.top_left = (RomanRadius){12.0f, 8.0f};
    b.top_right = (RomanRadius){4.0f, 2.0f};
    b.bottom_right = (RomanRadius){8.0f, 14.0f};
    b.bottom_left = (RomanRadius){-5.0f, 12.0f};
    roman_canvas_fill(&c, &b, 0xffffffffu);
    CHECK(b.top_left.x == 12.0f && b.bottom_right.y == 14.0f);
    b.top_left = (RomanRadius){6.0f, 4.0f};
    b.top_right = (RomanRadius){2.0f, 1.0f};
    b.bottom_right = (RomanRadius){4.0f, 7.0f};
    roman_canvas_fill(&d, &b, 0xffffffffu);
    CHECK(!memcmp(p, q, sizeof(p)));
    CHECK(p[0] == 0u && p[56] == 0xffffffffu && p[63] == 0u);
    CHECK(p[7] != 0u && p[7] != 0xffffffffu);
    roman_canvas_rect(&c, 0.0f, 0.0f, 8.0f, 8.0f, 0xffffffffu, 10000.0f);
    roman_canvas_rect(&d, 0.0f, 0.0f, 8.0f, 8.0f, 0xffffffffu, 4.0f);
    CHECK(!memcmp(p, q, sizeof(p)));
    return 0;
}

static int test_tile_seams(void) {
    uint32_t whole[17 * 12] = {0}, tiled[17 * 12] = {0};
    RomanCanvas a = {0}, b = {0}, tile = {0};
    RomanBox shape = {0};
    CHECK(roman_canvas_attach(&a, whole, 17 * 12, 15, 12, 17));
    CHECK(roman_canvas_attach(&b, tiled, 17 * 12, 15, 12, 17));
    roman_canvas_paint(&a, 0x953399ccu);
    roman_canvas_paint(&b, 0x953399ccu);
    roman_box_set(&shape, -2.375f, -0.5f, 18.0f, 11.875f, 0.0f);
    shape.top_left = (RomanRadius){12.0f, 4.5f};
    shape.top_right = (RomanRadius){4.5f, 8.0f};
    shape.bottom_left = (RomanRadius){8.0f, 6.0f};
    shape.bottom_right = (RomanRadius){9.0f, 1.25f};
    roman_canvas_fill(&a, &shape, 0xbeefac48u);
    for (int32_t y = 0; y < 12; y += 3) {
        for (int32_t x = 0; x < 15; x += 5) {
            roman_canvas_clip_from(&tile, &b, (float)x, (float)y, 5.0f, 3.0f);
            roman_canvas_fill(&tile, &shape, 0xbeefac48u);
        }
    }
    CHECK(!memcmp(whole, tiled, sizeof(whole)));
    return 0;
}

static int test_large_arc_and_over_row(void) {
    uint32_t p[8] = {0};
    RomanCanvas c = {0};
    CHECK(roman_canvas_attach(&c, p, 8, 4, 2, 4));
    roman_canvas_rect(&c, -2048.0f, -4095.0f, 4096.0f, 4096.0f, 0xffffffffu, 2048.0f);
    CHECK(p[0] == 0xffffffffu && p[3] == 0xffffffffu && p[4] == 0u);
    roman_canvas_rect(&c, -2048.0f, -2048.0f, 4095.9375f, 4096.0f, 0xff1756aau, 2048.0f);
    for (int i = 0; i < 8; i++) CHECK(p[i] == 0xff1756aau);

    uint32_t dst[4] = {0xff0000ffu, 0xff0000ffu, 0xff0000ffu, 0xff0000ffu};
    uint32_t src[3] = {0xffff0000u, 0x80800000u, 0u};
    roman_over_row(dst, src, 3, 128u);
    CHECK(dst[0] == 0xff80007fu && dst[1] == 0xff4000bfu);
    CHECK(dst[2] == 0xff0000ffu && dst[3] == 0xff0000ffu);
    roman_over_row(dst, src, 1, 255u);
    CHECK(dst[0] == src[0]);
    return 0;
}

static int test_image_border_polyline(void) {
    uint32_t data[5] = {0xff000000u, 0xffff0000u, 0xdeadbeefu, 0xff00ff00u, 0xff0000ffu};
    RomanImage img = {0};
    CHECK(roman_image_attach(&img, data, 5, 2, 2, 3));
    uint32_t full[25] = {0}, tiled[25] = {0};
    RomanCanvas a = {0}, b = {0}, part = {0};
    CHECK(roman_canvas_attach(&a, full, 25, 5, 5, 5) && roman_canvas_attach(&b, tiled, 25, 5, 5, 5));
    roman_canvas_image(&a, &img, 0.0f, 0.0f, 5.0f, 5.0f, 255u, false);
    CHECK(full[12] == 0xff3f3f3fu && full[24] == data[4]);
    for (int x = 0; x < 5; x++) {
        roman_canvas_clip_from(&part, &b, (float)x, 0.0f, 1.0f, 5.0f);
        roman_canvas_image(&part, &img, 0.0f, 0.0f, 5.0f, 5.0f, 255u, false);
    }
    CHECK(!memcmp(full, tiled, sizeof(full)));
    roman_canvas_image(&b, &img, 0.0f, 0.0f, 5.0f, 5.0f, 255u, true);
    CHECK(tiled[12] == data[4]);
    CHECK(!roman_image_attach(&img, data, 5, 3, 2, 3));
    roman_canvas_image(&b, &img, 0.0f, 0.0f, 5.0f, 5.0f, 255u, false);
    CHECK(tiled[12] == data[4]);

    uint32_t pixels[16] = {0};
    RomanCanvas frame = {0};
    CHECK(roman_canvas_attach(&frame, pixels, 16, 4, 4, 4));
    RomanBox box = {0}, hole = {0};
    roman_box_set(&box, 0.0f, 0.0f, 4.0f, 4.0f, 0.0f);
    roman_box_set(&hole, 0.5f, 0.5f, 3.0f, 3.0f, 0.0f);
    roman_canvas_border(&frame, &box, &hole, 0x80ff0000u);
    CHECK(pixels[0] == 0x60600000u && pixels[1] == 0x40400000u && pixels[5] == 0u);

    uint32_t lpx[81] = {0};
    CHECK(roman_canvas_attach(&frame, lpx, 81, 9, 9, 9));
    RomanVertex pts[3] = {{2.5f, 4.5f}, {6.5f, 4.5f}, {2.5f, 4.5f}};
    roman_canvas_polyline(&frame, pts, 3, 2.0f, 0x80ff0000u);
    CHECK(lpx[40] == 0x80800000u && lpx[42] == 0x80800000u);
    CHECK(lpx[39] == lpx[41] && lpx[22] == 0u);
    return 0;
}

static int test_paths_and_curves(void) {
    RomanPathCore path = {0};
    RomanEdge storage[8];
    roman_path_core_attach(&path, storage, 8);
    for (int i = 1; i <= 3; i += 2) {
        float l = (float)i, r = 10.0f - l;
        roman_path_core_move_to(&path, l, l);
        roman_path_core_line_to(&path, r, l);
        roman_path_core_line_to(&path, r, r);
        roman_path_core_line_to(&path, l, r);
    }
    roman_path_core_finish(&path, false);
    CHECK(path.count == 8);
    uint32_t p[100] = {0};
    RomanCanvas canvas = {0};
    CHECK(roman_canvas_attach(&canvas, p, 100, 10, 10, 10));
    roman_canvas_fill_path(&canvas, &path, 0xffff0000u, true);
    CHECK(p[11] == 0xffff0000u && p[44] == 0u && p[99] == 0u);
    roman_canvas_fill_path(&canvas, &path, 0x8000ff00u, false);
    CHECK(p[44] == 0x80008000u);
    roman_canvas_paint(&canvas, 0xff000000u);
    roman_canvas_stroke_path(&canvas, &path, 0xffffffffu, 2.0f, true);
    CHECK(p[51] == 0xff000000u && p[58] == 0xffffffffu);

    roman_path_core_attach(&path, storage, 2);
    roman_path_core_move_to(&path, 0.0f, 0.0f);
    roman_path_core_cubic_to(&path, 0.0f, 9.0f, 9.0f, 9.0f, 9.0f, 0.0f);
    roman_path_core_finish(&path, false);
    CHECK(path.count > 2);
    roman_canvas_fill_path(&canvas, &path, 0xff0000ffu, false);
    CHECK(p[22] == 0xff000000u);

    RomanEdge cstorage[64];
    roman_path_core_attach(&path, cstorage, 64);
    roman_path_core_move_to(&path, 2.0f, 10.0f);
    roman_path_core_cubic_to(&path, 2.0f, 0.0f, 60.0f, 0.0f, 60.0f, 10.0f);
    roman_path_core_line_to(&path, 60.0f, 14.0f);
    roman_path_core_line_to(&path, 2.0f, 14.0f);
    roman_path_core_finish(&path, true);
    uint32_t whole[1024] = {0}, split[1024] = {0};
    RomanCanvas tile = {0};
    CHECK(roman_canvas_attach(&canvas, whole, 1024, 64, 16, 64));
    roman_canvas_fill_path(&canvas, &path, 0xff4280ffu, false);
    roman_canvas_stroke_path(&canvas, &path, 0x80ffffffu, 1.25f, false);
    CHECK(whole[32] == 0u && whole[8 * 64 + 32] == 0xff4280ffu);
    CHECK(roman_canvas_attach(&canvas, split, 1024, 64, 16, 64));
    for (int x = 0; x < 64; x += 11) {
        roman_canvas_clip_from(&tile, &canvas, (float)x, 0.0f, 11.0f, 16.0f);
        roman_canvas_fill_path(&tile, &path, 0xff4280ffu, false);
        roman_canvas_stroke_path(&tile, &path, 0x80ffffffu, 1.25f, false);
    }
    CHECK(!memcmp(whole, split, sizeof(whole)));

    /* Quadratic bezier arch */
    roman_path_core_attach(&path, cstorage, 64);
    roman_path_core_move_to(&path, 4.0f, 28.0f);
    roman_path_core_quad_to(&path, 16.0f, 4.0f, 28.0f, 28.0f);
    roman_path_core_finish(&path, true);
    CHECK(roman_path_core_ready(&path) && path.count >= 6);
    uint32_t qpx[32 * 32] = {0};
    CHECK(roman_canvas_attach(&canvas, qpx, 32 * 32, 32, 32, 32));
    roman_canvas_paint(&canvas, 0xff000000u);
    roman_canvas_fill_path(&canvas, &path, 0xffffffffu, false);
    CHECK(qpx[22 * 32 + 16] == 0xffffffffu);
    CHECK(qpx[10 * 32 + 16] == 0xff000000u);
    CHECK(qpx[20 * 32 + 10] == qpx[20 * 32 + 21]);
    return 0;
}

static int test_composite_ink_filter_pattern_dash_stroke(void) {
    uint32_t src[3] = {0}, dst[3] = {0xff0000ffu, 0xff0000ffu, 0xff0000ffu};
    uint32_t mask[3] = {0xff000000u, 0x80000000u, 0u};
    roman_composite_row(dst, src, mask, 3, ROMAN_SRC, 0.0f, 3.0f, 0.0f, 1.0f, false);
    CHECK(dst[0] == 0u && dst[1] == 0x7f00007fu && dst[2] == 0xff0000ffu);
    roman_composite_row(dst, src, NULL, 3, ROMAN_IN, 1.0f, 2.5f, 0.0f, 1.0f, true);
    CHECK(dst[0] == 0xff000000u && dst[1] == 0xff000000u && dst[2] == 0xff00007fu);
    uint32_t red = 0x80800000u, blue = 0xff0000ffu;
    CHECK(roman_compose(red, blue, ROMAN_ATOP) == 0xff80007fu);
    CHECK(roman_compose(red, blue, ROMAN_XOR) == 0x7f00007fu);
    CHECK(roman_compose(red, blue, ROMAN_MULTIPLY) == 0xff00007fu);
    CHECK(roman_compose(red, blue, ROMAN_SCREEN) == 0xff8000ffu);
    CHECK(roman_compose(red, blue, ROMAN_OVERLAY) == blue);
    CHECK(roman_compose(red, blue, ROMAN_DARKEN) == 0xff00007fu);
    CHECK(roman_compose(red, blue, ROMAN_LIGHTEN) == 0xff8000ffu);
    CHECK(roman_compose(red, red, ROMAN_ADD) == 0xffff0000u);

    uint8_t m[4] = {0, 255, 255, 0}, a[2] = {0};
    uint32_t idst[2] = {0};
    roman_ink_row(idst, NULL, m, 2, 0x80ff0000u);
    roman_ink_row(NULL, a, m, 2, 0x80ff0000u);
    CHECK(idst[0] == 0u && idst[1] == 0x80800000u && a[1] == 128);
    roman_tint_row(&idst[0], 1, m, 2, 64u, 64u, false, true, 0xff0000ffu);
    roman_tint_row(&idst[1], 1, m, 2, 0u, 0u, true, false, 0xff00ff00u);
    CHECK(idst[0] == 0x7f00007fu && idst[1] == 0xff00ff00u);
    roman_extract_alpha(idst, a, 2);
    CHECK(a[0] == 127 && a[1] == 255);

    uint8_t fp[6] = {0, 255, 0, 0, 0, 77}, fs[6] = {0};
    uint32_t weights[3] = {16384u, 32768u, 16384u};
    CHECK(roman_filter(fp, fs, 5, 1, 1, 1, weights));
    CHECK(fp[0] == 32 && fp[1] == 64 && fp[2] == 32 && fp[5] == 77);
    weights[0] = 0u;
    CHECK(!roman_filter(fp, fs, 5, 1, 1, 1, weights));
    fp[0] = 255;
    CHECK(roman_filter(fp, fs, 1, 1, 1, 2, NULL));
    CHECK(fp[0] == 10 && fp[1] == 64);

    uint32_t texels[3] = {0xffff0000u, 0xff00ff00u, 0xdeadbeefu};
    double mat[6] = {0.5, 0.0, 0.0, 1.0, 0.0, 0.0};
    uint32_t pdst[2] = {0xffffffffu, 0xffffffffu};
    roman_pattern_row(pdst, 2, texels, 2, 1, 3, mat, -1, 0, 1u, false, 255u);
    CHECK(pdst[0] == texels[1] && pdst[1] == texels[0]);
    mat[0] = 1.0; mat[2] = -1.0;
    roman_pattern_row(pdst, 1, texels, 2, 1, 3, mat, 0, 0, 0u, true, 255u);
    CHECK(pdst[0] == 0x80404000u && pdst[1] == texels[0]);

    RomanEdge segs[8], pieces[8];
    double lengths[2] = {4.0, 2.0};
    RomanPathCore sp = {0}, dp = {0};
    roman_path_core_attach(&sp, segs, 8);
    roman_path_core_move_to(&sp, 0.0f, 0.0f);
    roman_path_core_line_to(&sp, 2.0f, 0.0f);
    roman_path_core_line_to(&sp, 2.0f, 6.0f);
    roman_path_core_move_to(&sp, 10.0f, 0.0f);
    roman_path_core_line_to(&sp, 18.0f, 0.0f);
    roman_path_core_finish(&sp, false);
    roman_path_core_attach(&dp, pieces, 8);
    CHECK(roman_path_core_dash(&dp, &sp, lengths, 2, 0.0, 1.0) && dp.count == 5);
    CHECK(!pieces[0].tail && pieces[1].head == 0 && pieces[1].v == 2.0f);
    CHECK(pieces[2].y == 4.0f && pieces[3].x == 10.0f && pieces[3].u == 14.0f);
    roman_path_core_attach(&dp, pieces, 1);
    CHECK(!roman_path_core_dash(&dp, &sp, lengths, 2, 0.0, 1.0) && dp.count == 5);

    /* Stroke expansion */
    RomanEdge src_buf[16], exp_buf[256];
    roman_path_core_attach(&sp, src_buf, 16);
    roman_path_core_move_to(&sp, 6.0f, 20.0f);
    roman_path_core_line_to(&sp, 20.0f, 20.0f);
    roman_path_core_line_to(&sp, 20.0f, 34.0f);
    roman_path_core_finish(&sp, false);
    roman_path_core_attach(&dp, exp_buf, 256);
    CHECK(roman_expand_stroke(&dp, &sp, 6.0f, 0, 0, 4.0f, 1.0f, 0.0f, 0.0f, 1.0f));
    uint32_t spx[40 * 40] = {0};
    RomanCanvas frame = {0};
    CHECK(roman_canvas_attach(&frame, spx, 40 * 40, 40, 40, 40));
    roman_canvas_paint(&frame, 0xff000000u);
    roman_canvas_fill_path(&frame, &dp, 0xffffffffu, false);
    CHECK(spx[18 * 40 + 22] == 0xffffffffu);
    CHECK(spx[20 * 40 + 4] == 0xff000000u);

    roman_path_core_attach(&dp, exp_buf, 256);
    CHECK(roman_expand_stroke(&dp, &sp, 6.0f, 2, 2, 4.0f, 1.0f, 0.0f, 0.0f, 1.0f));
    roman_canvas_paint(&frame, 0xff000000u);
    roman_canvas_fill_path(&frame, &dp, 0xffffffffu, false);
    CHECK(spx[17 * 40 + 22] == 0xff000000u);
    CHECK(spx[20 * 40 + 4] == 0xffffffffu);

    roman_path_core_attach(&dp, exp_buf, 256);
    CHECK(roman_expand_stroke(&dp, &sp, 4.0f, 1, 1, 4.0f, 3.0f, 0.0f, 0.0f, 1.0f));
    roman_canvas_paint(&frame, 0xff000000u);
    roman_canvas_fill_path(&frame, &dp, 0xffffffffu, false);
    CHECK(spx[28 * 40 + 25] == 0xffffffffu);
    CHECK(spx[16 * 40 + 12] == 0xff000000u);

    roman_path_core_attach(&dp, exp_buf, 4);
    CHECK(!roman_expand_stroke(&dp, &sp, 6.0f, 0, 0, 4.0f, 1.0f, 0.0f, 0.0f, 1.0f) && dp.count == 12);
    return 0;
}

static int test_conic_clip_blur_formats_sampling(void) {
    /* Conic gradient quadrants */
    RomanEdge edges[8];
    RomanPathCore box = {0};
    roman_path_core_attach(&box, edges, 8);
    roman_path_core_move_to(&box, 0.0f, 0.0f);
    roman_path_core_line_to(&box, 32.0f, 0.0f);
    roman_path_core_line_to(&box, 32.0f, 32.0f);
    roman_path_core_line_to(&box, 0.0f, 32.0f);
    roman_path_core_finish(&box, true);
    RomanStop stops[2] = {{0.0f, 0xffff0000u}, {1.0f, 0xff0000ffu}};
    RomanInk ink = {0};
    ink.stops = stops; ink.stop_count = 2; ink.conic = true;
    ink.a = 1.0f; ink.d = 1.0f; ink.e = -16.0f; ink.f = -16.0f;
    uint32_t px[32 * 32] = {0};
    RomanBounds clip;
    roman_bounds_set(&clip, 0.0f, 0.0f, 32.0f, 32.0f);
    roman_raster(px, 32, clip, &box, &ink, 0, 0, false, 0.0f, false);
    uint32_t p_east = px[16 * 32 + 28], p_south = px[28 * 32 + 16];
    uint32_t p_west = px[16 * 32 + 4], p_north = px[4 * 32 + 16];
    CHECK(((p_east >> 16) & 255u) > 230u && (p_east & 255u) < 25u);
    CHECK(((p_south >> 16) & 255u) > 170u && (p_south & 255u) > 50u);
    CHECK(((p_west >> 16) & 255u) > 110u && (p_west & 255u) > 110u);
    CHECK((p_north & 255u) > 170u && ((p_north >> 16) & 255u) < 85u);

    /* Nested boolean clip */
    RomanEdge cedges[64];
    RomanPathCore cp = {0};
    roman_path_core_attach(&cp, cedges, 64);
    roman_path_core_clip_begin(&cp, true);
      roman_path_core_clip_begin(&cp, false);
        roman_path_core_operand(&cp, false);
        roman_path_core_move_to(&cp, 2, 2); roman_path_core_line_to(&cp, 14, 2);
        roman_path_core_line_to(&cp, 14, 14); roman_path_core_line_to(&cp, 2, 14); roman_path_core_finish(&cp, true);
        roman_path_core_operand(&cp, false);
        roman_path_core_move_to(&cp, 18, 2); roman_path_core_line_to(&cp, 30, 2);
        roman_path_core_line_to(&cp, 30, 14); roman_path_core_line_to(&cp, 18, 14); roman_path_core_finish(&cp, true);
      roman_path_core_clip_end(&cp);
      roman_path_core_clip_begin(&cp, false);
        roman_path_core_operand(&cp, false);
        roman_path_core_move_to(&cp, 8, 2); roman_path_core_line_to(&cp, 24, 2);
        roman_path_core_line_to(&cp, 24, 14); roman_path_core_line_to(&cp, 8, 14); roman_path_core_finish(&cp, true);
        roman_path_core_operand(&cp, false);
        roman_path_core_move_to(&cp, 2, 8); roman_path_core_line_to(&cp, 10, 8);
        roman_path_core_line_to(&cp, 10, 14); roman_path_core_line_to(&cp, 2, 14); roman_path_core_finish(&cp, true);
      roman_path_core_clip_end(&cp);
    roman_path_core_clip_end(&cp);
    CHECK(roman_path_core_ready(&cp));
    uint32_t npx[32 * 16] = {0};
    roman_bounds_set(&clip, 0, 0, 32, 16);
    RomanInk w_ink = {.color = 0xffffffffu};
    roman_raster(npx, 32, clip, &cp, &w_ink, 0, 0, false, 0.0f, false);
    CHECK(npx[5 * 32 + 10] == 0xffffffffu && npx[5 * 32 + 20] == 0xffffffffu && npx[11 * 32 + 5] == 0xffffffffu);
    CHECK(npx[5 * 32 + 5] == 0u && npx[5 * 32 + 16] == 0u && npx[5 * 32 + 27] == 0u);

    /* Clamped box blur */
    uint8_t bpx[16 * 12 * 4], btmp[16 * 12 * 4];
    for (size_t i = 0; i < 16 * 12; i++) {
        bpx[i * 4] = 40; bpx[i * 4 + 1] = 120; bpx[i * 4 + 2] = 200; bpx[i * 4 + 3] = 255;
    }
    CHECK(roman_filter_clamp(bpx, btmp, 16, 12, 4, 5));
    for (size_t i = 0; i < 16 * 12; i++)
        CHECK(bpx[i * 4] == 40 && bpx[i * 4 + 1] == 120 && bpx[i * 4 + 2] == 200 && bpx[i * 4 + 3] == 255);
    uint8_t a8[8], t8[8];
    for (int i = 0; i < 8; i++) a8[i] = i < 4 ? 200 : 40;
    CHECK(roman_filter_clamp(a8, t8, 8, 1, 1, 2));
    CHECK(a8[0] == 200 && a8[7] == 40 && a8[3] > a8[4]);

    /* Area downsampling checkerboard & fractional */
    uint32_t chk[16 * 16];
    for (size_t y = 0; y < 16; y++)
        for (size_t x = 0; x < 16; x++)
            chk[y * 16 + x] = ((x + y) & 1) == 0 ? 0xffffffffu : 0xff000000u;
    RomanImage img = {0};
    CHECK(roman_image_attach(&img, chk, 16 * 16, 16, 16, 16));
    uint32_t row4[4];
    roman_image_sample_area_row(&img, row4, 0, 0, 4, 0, 0, 4, 4, 255u);
    for (int i = 0; i < 4; i++) {
        uint32_t r = (row4[i] >> 16) & 255u, g = (row4[i] >> 8) & 255u, b = row4[i] & 255u;
        CHECK((row4[i] >> 24) == 255u && r >= 127u && r <= 128u && g == r && b == r);
    }

    uint32_t s10[10 * 10];
    for (size_t y = 0; y < 10; y++)
        for (size_t x = 0; x < 10; x++)
            s10[y * 10 + x] = x < 3 ? 0xff000000u : 0xffffffffu;
    CHECK(roman_image_attach(&img, s10, 100, 10, 10, 10));
    roman_image_sample_area_row(&img, row4, 0, 1, 4, 0, 0, 4, 4, 255u);
    CHECK((row4[0] & 255u) == 0u && (row4[1] & 255u) >= 202u && (row4[1] & 255u) <= 206u);
    CHECK((row4[2] & 255u) == 255u && (row4[3] & 255u) == 255u);

    /* Bicubic upsampling */
    uint32_t s4[16];
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            s4[y * 4 + x] = x < 2 ? 0u : 0xff4080f0u;
    CHECK(roman_image_attach(&img, s4, 16, 4, 4, 4));
    uint32_t row16[16];
    roman_image_sample_cubic_row(&img, row16, 0, 8, 16, 0, 0, 16, 16, 255u);
    CHECK(row16[0] == 0u && row16[15] == 0xff4080f0u);
    for (int i = 0; i < 16; i++) {
        uint32_t ca = row16[i] >> 24, cr = (row16[i] >> 16) & 255u, cg = (row16[i] >> 8) & 255u, cb = row16[i] & 255u;
        CHECK(cr <= ca && cg <= ca && cb <= ca);
    }

    /* RGB565 & RGBA8888 */
    uint32_t fsrc[8] = {0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xffffffffu, 0xff000000u, 0x80402010u, 0xff808080u, 0xff848484u};
    uint16_t rgb565[8], swapped[8];
    roman_argb_to_rgb565(rgb565, fsrc, 8, 0, 0, false, false);
    CHECK(rgb565[0] == 0xf800u && rgb565[1] == 0x07e0u && rgb565[2] == 0x001fu && rgb565[3] == 0xffffu && rgb565[4] == 0u);
    roman_argb_to_rgb565(swapped, fsrc, 8, 0, 0, true, false);
    CHECK(swapped[0] == 0x00f8u && swapped[2] == 0x1f00u);
    uint32_t back[8];
    roman_rgb565_to_argb(back, swapped, 8, true);
    CHECK(back[0] == 0xffff0000u && back[1] == 0xff00ff00u && back[2] == 0xff0000ffu && back[3] == 0xffffffffu);
    uint32_t flat[4] = {0xff848284u, 0xff848284u, 0xff848284u, 0xff848284u};
    uint16_t dith[4];
    roman_argb_to_rgb565(dith, flat, 4, 0, 0, false, true);
    CHECK(dith[0] != dith[1]);
    uint8_t rgba[32];
    roman_argb_to_rgba8888(rgba, fsrc, 6, false);
    CHECK(rgba[0] == 255 && rgba[1] == 0 && rgba[2] == 0 && rgba[3] == 255);
    CHECK(rgba[20] == 0x40 && rgba[21] == 0x20 && rgba[22] == 0x10 && rgba[23] == 0x80);
    roman_argb_to_rgba8888(rgba, fsrc, 6, true);
    CHECK(rgba[20] == 128 && rgba[21] == 64 && rgba[22] == 32 && rgba[23] == 128);

    /* Bayer gradient dithering & conic seam AA */
    RomanStop dstops[2] = {{0.0f, 0xff101010u}, {1.0f, 0xff121212u}};
    RomanInk dink = {0};
    dink.stops = dstops; dink.stop_count = 2; dink.a = 1.0f / 64.0f; dink.dither = true;
    uint32_t r0[64], r1[64];
    roman_sample_strip(&dink, r0, 0, 0, 64);
    roman_sample_strip(&dink, r1, 0, 1, 64);
    int diff_count = 0;
    for (int i = 0; i < 64; i++) {
        if (r0[i] != r1[i]) diff_count++;
        uint32_t cb = r0[i] & 255u;
        CHECK(cb >= 0x10u && cb <= 0x12u);
    }
    CHECK(diff_count > 0);

    RomanInk cink = {0};
    cink.stops = stops; cink.stop_count = 2; cink.conic = true;
    cink.a = 1.0f; cink.d = 1.0f; cink.e = -16.0f; cink.f = -16.35f;
    uint32_t ramp[513], crow[32];
    CHECK(roman_gradient_ramp(&cink, ramp));
    roman_sample_strip_ramp(&cink, ramp, crow, 0, 16, 32);
    CHECK(((crow[28] >> 16) & 255u) > 40u && (crow[28] & 255u) > 40u);
    return 0;
}

/* =========================================================================
 * Exhaustive 16x16 subpixel reference tests (ported from reference.cx)
 * ========================================================================= */

static bool inside_corner(int32_t x, int32_t y, int32_t a, int32_t b) {
    if (x >= a || y >= b) return true;
    int64_t dx = a - x, dy = b - y;
    int64_t aa = (int64_t)a * a, bb = (int64_t)b * b;
    return dx * dx * bb + dy * dy * aa <= aa * bb;
}

static uint32_t reference_pixel(uint32_t dst, uint32_t straight, int32_t count) {
    uint32_t mask = (uint32_t)((count * 255 + 128) / 256);
    uint32_t alpha = straight >> 24;
    uint32_t effective = (alpha * mask + 127u) / 255u;
    uint32_t out = 0u;
    for (uint32_t shift = 0u; shift < 32u; shift += 8u) {
        uint32_t source = (straight >> shift) & 255u;
        uint32_t dest = (dst >> shift) & 255u;
        uint32_t channel = shift == 24u ? alpha : (source * alpha + 127u) / 255u;
        uint32_t value = (channel * mask + 127u) / 255u + (dest * (255u - effective) + 127u) / 255u;
        out |= value << shift;
    }
    return out;
}

static float px16(int32_t units) { return (float)units / 16.0f; }

static int32_t rng_next(uint32_t *seed, int32_t limit) {
    *seed = (*seed) * 1664525u + 1013904223u;
    return (int32_t)((*seed >> 8) % (uint32_t)limit);
}

static bool in_box(const RomanBox *box, int32_t x, int32_t y) {
    int32_t l = x - (int32_t)(box->x * 16.0f);
    int32_t t = y - (int32_t)(box->y * 16.0f);
    int32_t r = (int32_t)(box->width * 16.0f) - 1 - l;
    int32_t b = (int32_t)(box->height * 16.0f) - 1 - t;
    if (l < 0 || r < 0 || t < 0 || b < 0) return false;
    return inside_corner(2 * l + 1, 2 * t + 1, (int32_t)(box->top_left.x * 32.0f), (int32_t)(box->top_left.y * 32.0f)) &&
           inside_corner(2 * r + 1, 2 * t + 1, (int32_t)(box->top_right.x * 32.0f), (int32_t)(box->top_right.y * 32.0f)) &&
           inside_corner(2 * r + 1, 2 * b + 1, (int32_t)(box->bottom_right.x * 32.0f), (int32_t)(box->bottom_right.y * 32.0f)) &&
           inside_corner(2 * l + 1, 2 * b + 1, (int32_t)(box->bottom_left.x * 32.0f), (int32_t)(box->bottom_left.y * 32.0f));
}

static int test_reference_512_scenes(void) {
    uint32_t seed = 271828u;
    uint32_t pixels[16 * 9];
    RomanCanvas target = {0}, clip = {0};
    RomanBox box = {0};
    CHECK(roman_canvas_attach(&target, pixels, 16 * 9, 13, 9, 16));
    for (int32_t scene = 0; scene < 512; scene++) {
        for (int i = 0; i < 144; i++) pixels[i] = 0x85352d7eu;
        int32_t x = rng_next(&seed, 172) - 40;
        int32_t y = rng_next(&seed, 112) - 32;
        int32_t w = rng_next(&seed, 184) + 1;
        int32_t h = rng_next(&seed, 144) + 1;
        int32_t cx = rng_next(&seed, 128) - 32;
        int32_t cy = rng_next(&seed, 96) - 32;
        int32_t cw = rng_next(&seed, 224) + 1;
        int32_t ch = rng_next(&seed, 160) + 1;
        int32_t radius[8] = {0};
        if (scene % 4 != 0) {
            for (int n = 0; n < 8; n += 2) {
                radius[n] = rng_next(&seed, w / 2 + 1);
                radius[n + 1] = rng_next(&seed, h / 2 + 1);
            }
        }
        uint32_t src = seed;
        roman_box_set(&box, px16(x), px16(y), px16(w), px16(h), 0.0f);
        box.top_left = (RomanRadius){px16(radius[0]), px16(radius[1])};
        box.top_right = (RomanRadius){px16(radius[2]), px16(radius[3])};
        box.bottom_right = (RomanRadius){px16(radius[4]), px16(radius[5])};
        box.bottom_left = (RomanRadius){px16(radius[6]), px16(radius[7])};
        roman_canvas_clip_from(&clip, &target, px16(cx), px16(cy), px16(cw), px16(ch));
        roman_canvas_fill(&clip, &box, src);
        for (int32_t j = 0; j < 144; j++) {
            int32_t count = 0;
            if (j % 16 < 13) {
                for (int32_t sy = (j / 16) * 16; sy < (j / 16 + 1) * 16; sy++) {
                    if (sy < cy || sy >= cy + ch || sy < y || sy >= y + h) continue;
                    for (int32_t sx = (j % 16) * 16; sx < (j % 16 + 1) * 16; sx++) {
                        if (sx < cx || sx >= cx + cw || sx < x || sx >= x + w) continue;
                        int32_t l = 2 * (sx - x) + 1;
                        int32_t t = 2 * (sy - y) + 1;
                        int32_t r = 2 * w - l;
                        int32_t b = 2 * h - t;
                        if (inside_corner(l, t, 2 * radius[0], 2 * radius[1]) &&
                            inside_corner(r, t, 2 * radius[2], 2 * radius[3]) &&
                            inside_corner(r, b, 2 * radius[4], 2 * radius[5]) &&
                            inside_corner(l, b, 2 * radius[6], 2 * radius[7])) {
                            count += 1;
                        }
                    }
                }
            }
            CHECK(pixels[j] == reference_pixel(0x85352d7eu, src, count));
        }
    }
    return 0;
}

static int test_reference_256_borders(void) {
    uint32_t seed = 73023u;
    RomanCanvas frame = {0}, clip = {0};
    RomanBox outer = {0}, inner = {0};
    uint32_t pixels[14 * 8];
    CHECK(roman_canvas_attach(&frame, pixels, 14 * 8, 12, 8, 14));
    for (int32_t n = 0; n < 256; n++) {
        int32_t dx = rng_next(&seed, 20) - 8;
        int32_t dy = rng_next(&seed, 15);
        int32_t w = 192 - 2 * dx;
        int32_t h = 128 - 2 * dy;
        roman_box_set(&outer, px16(dx), px16(dy), px16(w), px16(h), px16(rng_next(&seed, h / 2 + 1)));
        int32_t ix = rng_next(&seed, w / 2);
        int32_t iy = rng_next(&seed, h / 2);
        int32_t iw = w - ix * 2;
        int32_t ih = h - iy * 2;
        roman_box_set(&inner, px16(dx + ix), px16(dy + iy), px16(iw), px16(ih),
                      px16(rng_next(&seed, (iw < ih ? iw : ih) / 2 + 1)));
        if (n & 1) outer.top_left = (RomanRadius){px16(rng_next(&seed, w / 2 + 1)), px16(rng_next(&seed, h / 2 + 1))};
        if (n & 2) inner.bottom_right = (RomanRadius){px16(rng_next(&seed, iw / 2 + 1)), px16(rng_next(&seed, ih / 2 + 1))};
        int32_t l = (n & 4) ? rng_next(&seed, 100) : 0;
        int32_t t = (n & 8) ? rng_next(&seed, 75) : 0;
        int32_t r = 192 - ((n & 16) ? rng_next(&seed, 90) : 0);
        int32_t b = 128 - ((n & 32) ? rng_next(&seed, 50) : 0);
        uint32_t ink = seed;
        for (int32_t j = 0; j < 112; j++) pixels[j] = 0x93792100u + (uint32_t)j;
        roman_canvas_clip_from(&clip, &frame, px16(l), px16(t), px16(r - l), px16(b - t));
        roman_canvas_border(&clip, &outer, &inner, ink);
        for (int32_t j = 0; j < 112; j++) {
            int32_t x = (j % 14) * 16;
            int32_t y = (j / 14) * 16;
            int32_t samples = 0;
            for (int32_t v = y; v < y + 16; v++) {
                if (v < t || v >= b) continue;
                for (int32_t u = x; u < x + 16; u++) {
                    if (u >= l && u < r && in_box(&outer, u, v) != in_box(&inner, u, v)) samples++;
                }
            }
            CHECK(pixels[j] == reference_pixel(0x93792100u + (uint32_t)j, ink, samples));
        }
    }
    return 0;
}

int main(void) {
    if (test_borrow_storage()) return 1;
    if (test_premul_and_over()) return 1;
    if (test_clip_intersect()) return 1;
    if (test_degenerate_subpixel()) return 1;
    if (test_corner_fitting()) return 1;
    if (test_tile_seams()) return 1;
    if (test_large_arc_and_over_row()) return 1;
    if (test_image_border_polyline()) return 1;
    if (test_paths_and_curves()) return 1;
    if (test_composite_ink_filter_pattern_dash_stroke()) return 1;
    if (test_conic_clip_blur_formats_sampling()) return 1;
    if (test_reference_512_scenes()) return 1;
    if (test_reference_256_borders()) return 1;
    puts("PASS roman_test: core, paths, strokes, gradients, formats, 512 scenes + 256 borders");
    return 0;
}
