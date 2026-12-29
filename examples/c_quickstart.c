/*
 * Roman C11 Quickstart — zero-CX-toolchain standalone example.
 * Build with either CMake or directly:
 *   cc -std=c11 -O2 -Idist examples/c_quickstart.c dist/roman_amalgamation.c -lm -o quickstart
 */
#include "roman.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { W = 160, H = 96 };

int main(int argc, char **argv)
{
    static uint32_t fb[W * H];
    static uint32_t tmp[W * H];
    static uint16_t rgb565_row[W];
    static uint8_t path_mem[65536];
    static uint8_t stroke_mem[131072];

    RomanTarget dst = { fb, W, H, W };
    RomanWindow full = { 0.0f, 0.0f, (float)W, (float)H };

    /* 1. Clear background and draw a rounded card using lock-free strip bands. */
    roman_clear_rect(dst, 0, 0, W, H, 0xff141820u);
    RomanShape card = {
        .bounds = { 8.0f, 8.0f, (float)(W - 8), (float)(H - 8) },
        .rx = { 12.0f, 12.0f, 12.0f, 12.0f },
        .ry = { 12.0f, 12.0f, 12.0f, 12.0f }
    };
    for (int32_t worker = 0; worker < 4; worker++) {
        RomanWindow band;
        if (roman_slice_clip(full, worker, 4, &band)) {
            roman_fill_box(dst, band, &card, NULL, 0xff1f2633u);
        }
    }

    /* 2. Quadratic Bezier arch expanded with MITER/ROUND stroke-to-fill. */
    size_t pbytes = roman_path_bytes(256, 0);
    assert(pbytes > 0 && pbytes <= sizeof(path_mem));
    RomanPath *src = roman_path_begin(path_mem, 256, 0);
    roman_move(src, 24.0f, 70.0f);
    roman_quad(src, 56.0f, 12.0f, 88.0f, 70.0f);
    roman_line(src, 24.0f, 70.0f);
    assert(roman_finish(src) != SIZE_MAX);

    size_t sbytes = roman_path_bytes(1024, 0);
    assert(sbytes > 0 && sbytes <= sizeof(stroke_mem));
    RomanPath *outline = roman_path_begin(stroke_mem, 1024, 0);
    size_t nedges = roman_stroke_expand(outline, src, 5.0f, ROMAN_CAP_ROUND, ROMAN_JOIN_MITER, 4.0f, NULL);
    assert(nedges > 0 && nedges <= 1024);

    RomanBrush stroke_brush = { .color = 0xff38bdf8u };
    roman_draw_path(dst, full, outline, 0, 0, stroke_brush, false, 0.0f, false);

    /* 3. Conic gradient badge on the right side. */
    RomanPath *badge = roman_path_begin(path_mem, 256, 8);
    roman_move(badge, 108.0f, 24.0f);
    roman_line(badge, 144.0f, 24.0f);
    roman_line(badge, 144.0f, 60.0f);
    roman_line(badge, 108.0f, 60.0f);
    roman_close(badge);
    assert(roman_finish(badge) != SIZE_MAX);
    assert(roman_use_stops(badge, 3));
    roman_stop(badge, 0, 0.0f, 0xffff5f6du);
    roman_stop(badge, 1, 0.5f, 0xffffc371u);
    roman_stop(badge, 2, 1.0f, 0xff38bdf8u);
    RomanBrush conic = {
        .a = 1.0f, .b = 0.0f, .c = 0.0f, .d = 1.0f,
        .e = -126.0f, .f = -42.0f,
        .fx = 0.0f, .fy = 6.2831853f,
        .conic = true
    };
    roman_draw_path(dst, full, badge, 0, 0, conic, false, 0.0f, false);

    /* 4. Edge-clamped box blur on a copy + RGB565 Bayer-dithered scanline export. */
    memcpy(tmp, fb, sizeof(fb));
    assert(roman_filter_clamp((uint8_t *)tmp, (uint8_t *)path_mem, W, H, 4, 2));
    roman_argb_to_rgb565(rgb565_row, fb + 42 * W, W, 0, 42, false, true);

    /* Verify key rendered pixels. */
    assert(fb[0] == 0xff141820u);
    assert(fb[16 * W + 16] == 0xff1f2633u);
    assert(fb[70 * W + 56] == 0xff38bdf8u);
    assert((fb[42 * W + 138] >> 24) == 0xffu);
    assert(rgb565_row[138] != 0);

    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", W, H);
            for (int i = 0; i < W * H; i++) {
                uint8_t rgb[3] = {
                    (uint8_t)((fb[i] >> 16) & 255u),
                    (uint8_t)((fb[i] >> 8) & 255u),
                    (uint8_t)(fb[i] & 255u)
                };
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
        }
    }
    puts("PASS roman C11 quickstart (amalgamation, stroke-expand, conic, blur, RGB565)");
    return 0;
}
