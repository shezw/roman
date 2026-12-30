/*
 * Roman · Pure C11 Reference Scene (Aqueduct)
 * BSD 3-Clause License — see LICENSE.
 */
#include <assert.h>
#include <stdio.h>
#include "roman_internal.h"

static uint32_t image[960 * 540];

static void arch(const RomanCanvas *c, float center, float y, float radius, float bottom, uint32_t color) {
    RomanBox b;
    roman_box_set(&b, center - radius, y, radius * 2.0f, bottom - y, 0.0f);
    b.top_left = (RomanRadius){radius, radius};
    b.top_right = (RomanRadius){radius, radius};
    roman_canvas_fill(c, &b, color);
}

static void cypress(const RomanCanvas *c, float x, float y, float r) {
    roman_canvas_rect(c, x - 2.0f, y + r * 6.0f, 4.0f, r * 6.0f, 0xff102c37u, 0.0f);
    RomanBox tree;
    roman_box_set(&tree, x - r, y, 2.0f * r, 11.0f * r, 0.0f);
    tree.top_left = (RomanRadius){r, r * 8.0f};
    tree.top_right = (RomanRadius){r, r * 8.0f};
    tree.bottom_left = (RomanRadius){r, r * 3.0f};
    tree.bottom_right = (RomanRadius){r, r * 3.0f};
    roman_canvas_fill(c, &tree, 0xff102c37u);
}

static void scene(const RomanCanvas *c) {
    roman_canvas_paint(c, 0xffffdfa3u);
    roman_canvas_rect(c, 547.0f, 46.0f, 250.0f, 250.0f, 0xffff6036u, 125.0f);
    RomanCanvas haze;
    roman_canvas_clip_from(&haze, c, 0.0f, 140.0f, 960.0f, 90.0f);
    for (int32_t i = 0; i < 6; i++) {
        float n = (float)i;
        roman_canvas_rect(&haze, 0.0f, 140.0f + n * 15.0f, 960.0f, 4.0f + n, 0x55ffdc84u, 0.0f);
    }
    roman_canvas_rect(c, 65.0f, 107.0f, 219.0f, 9.0f, 0xaffff8d4u, 5.0f);
    roman_canvas_rect(c, 126.0f, 90.0f, 94.0f, 26.0f, 0xfffff4cbu, 13.0f);
    roman_canvas_rect(c, 213.0f, 139.0f, 175.0f, 5.0f, 0xc0fff8d4u, 3.0f);
    roman_canvas_rect(c, 747.0f, 115.0f, 160.0f, 8.0f, 0xc0fff8d4u, 4.0f);

    /* Two tiers of stone, with a light rim and an offset reveal. */
    roman_canvas_rect(c, 0.0f, 201.0f, 960.0f, 205.0f, 0xff344457u, 0.0f);
    roman_canvas_rect(c, 0.0f, 196.0f, 960.0f, 7.0f, 0xffbc543eu, 0.0f);
    for (int32_t i = 0; i < 10; i++) {
        float x = 48.0f + (float)i * 96.0f;
        arch(c, x, 210.0f, 37.0f, 254.0f, 0xfff38b50u);
        arch(c, x + 4.0f, 212.0f, 33.0f, 254.0f, 0xff9a4141u);
        arch(c, x + 1.0f, 216.0f, 30.0f, 254.0f, 0xffffbe68u);
    }
    roman_canvas_rect(c, 0.0f, 254.0f, 960.0f, 6.0f, 0xffdd6947u, 0.0f);
    roman_canvas_rect(c, 0.0f, 260.0f, 960.0f, 4.0f, 0xff1e3242u, 0.0f);
    for (int32_t i = 0; i < 5; i++) {
        float x = 96.0f + (float)i * 192.0f;
        arch(c, x, 269.0f, 85.0f, 405.0f, 0xffd96447u);
        arch(c, x + 3.0f, 271.0f, 82.0f, 405.0f, 0xff1e3242u);
        arch(c, x, 274.0f, 77.0f, 405.0f, 0xff944042u);
        arch(c, x - 5.0f, 278.0f, 72.0f, 405.0f, 0xffffa758u);
        RomanCanvas valley;
        roman_canvas_clip_from(&valley, c, x - 77.0f, 352.0f, 144.0f, 53.0f);
        roman_canvas_rect(&valley, x - 137.0f, 356.0f + (float)(i % 3) * 7.0f, 210.0f, 107.0f, 0xffe76847u, 53.0f);
        roman_canvas_rect(&valley, x - 28.0f, 368.0f, 172.0f, 88.0f, 0xffb94b46u, 44.0f);
        roman_canvas_rect(&valley, x - 100.0f, 386.0f, 260.0f, 80.0f, 0xff804052u, 40.0f);
        roman_canvas_rect(c, x - 112.0f, 342.0f, 32.0f, 5.0f, 0xffe3794au, 0.0f);
        roman_canvas_rect(c, x - 112.0f, 347.0f, 32.0f, 3.0f, 0xff1e3242u, 0.0f);
        roman_canvas_rect(c, x - 85.0f, 350.0f, 5.0f, 55.0f, 0xffd96447u, 0.0f);
    }
    roman_canvas_rect(c, 0.0f, 405.0f, 960.0f, 135.0f, 0xff207477u, 0.0f);
    roman_canvas_rect(c, 0.0f, 405.0f, 960.0f, 3.0f, 0xffffba64u, 0.0f);
    for (int32_t i = 0; i < 5; i++) {
        float x = 96.0f + (float)i * 192.0f;
        roman_canvas_rect(c, x - 120.0f, 399.0f, 48.0f, 13.0f, 0xff182f40u, 2.0f);
        roman_canvas_rect(c, x - 116.0f, 412.0f, 40.0f, 132.0f, 0x82203347u, 0.0f);
        roman_canvas_rect(c, x - 70.0f, 411.0f, 132.0f, 5.0f, 0xc0f69050u, 3.0f);
        roman_canvas_rect(c, x - 32.0f, 420.0f, 84.0f, 4.0f, 0x99ffac5fu, 2.0f);
    }
    for (int32_t i = 0; i < 32; i++) {
        float x = (float)((i * 137) % 1000 - 70);
        float y = (float)(427 + (i * 37) % 109);
        roman_canvas_rect(c, x, y, 28.0f + (float)(i % 5) * 28.0f, 3.0f, 0x882f9890u, 2.0f);
    }
    for (int32_t i = 0; i < 10; i++) {
        float n = (float)i;
        roman_canvas_rect(c, 605.0f + n * 4.0f + (float)(i % 3) * 11.0f, 414.0f + n * 11.0f,
                          124.0f - n * 9.0f, 6.0f - n * 0.375f, 0xcaffc761u, 3.0f);
    }
    cypress(c, 40.0f, 167.0f, 26.0f);
    cypress(c, 88.0f, 244.0f, 19.0f);
    cypress(c, 121.0f, 324.0f, 13.0f);
    cypress(c, 923.0f, 352.0f, 15.0f);
    roman_canvas_rect(c, -141.0f, 454.0f, 321.0f, 182.0f, 0xff102c37u, 91.0f);
    roman_canvas_rect(c, -30.0f, 493.0f, 304.0f, 136.0f, 0xff102c37u, 68.0f);
    roman_canvas_rect(c, 854.0f, 509.0f, 194.0f, 112.0f, 0xff102c37u, 56.0f);
}

int main(void) {
    RomanCanvas canvas = {0};
    bool ok = roman_canvas_attach(&canvas, image, 960 * 540, 960, 540, 960);
    assert(ok);
    (void)ok;
    scene(&canvas);
    printf("P6\n960 540\n255\n");
    for (int32_t i = 0; i < 960 * 540; i++) {
        uint32_t p = image[i];
        putchar((int)((p >> 16) & 255u));
        putchar((int)((p >> 8) & 255u));
        putchar((int)(p & 255u));
    }
    return 0;
}
