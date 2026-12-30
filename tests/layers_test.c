/*
 * Roman · Pure C11 Scene, Blend & Projection Unit Tests
 * BSD 3-Clause License — see LICENSE.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "roman_internal.h"

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static int test_scene_damage(void) {
    static uint32_t pixels[390 * 66];
    memset(pixels, 0, sizeof(pixels));
    RomanScene scene = {0};
    RomanItem items[2] = {0};
    uint8_t map[8] = {0};
    CHECK(!roman_scene_attach(&scene, pixels, 390 * 66, 389, 66, 390, items, 2, map, 7, 0xff101010u));
    CHECK(roman_scene_attach(&scene, pixels, 390 * 66, 389, 66, 390, items, 2, map, 8, 0xff101010u));
    RomanBox box = {0};
    roman_box_set(&box, 4.0f, 4.0f, 30.0f, 16.0f, 3.0f);
    CHECK(roman_scene_put(&scene, 0, &box, 0xffff0000u));
    roman_box_set(&box, 8.0f, 8.0f, 360.0f, 4.0f, 0.0f);
    CHECK(roman_scene_put(&scene, 1, &box, 0x8000ff00u));
    CHECK(roman_scene_render(&scene) == 8 && roman_scene_render(&scene) == 0);
    CHECK(pixels[9 * 390 + 10] == 0xff7f8000u);
    roman_box_set(&box, 350.0f, 4.0f, 30.0f, 16.0f, 3.0f);
    CHECK(roman_scene_put(&scene, 0, &box, 0xffff0000u) && roman_scene_render(&scene) == 2);
    CHECK(pixels[9 * 390 + 10] == 0xff088808u && pixels[9 * 390 + 360] == 0xff7f8000u);
    CHECK(roman_scene_put(&scene, 0, &box, 0u) && roman_scene_render(&scene) == 1);
    CHECK(pixels[9 * 390 + 360] == 0xff088808u && pixels[65 * 390 + 388] == 0xff101010u);
    return 0;
}

static int test_scene_spatial_index(void) {
    static uint32_t px_a[384 * 128], px_b[384 * 128];
    memset(px_a, 0, sizeof(px_a));
    memset(px_b, 0, sizeof(px_b));
    RomanScene plain = {0}, indexed = {0};
    RomanItem items_a[64] = {0}, items_b[64] = {0};
    uint8_t dirty_a[6] = {0}, dirty_b[6] = {0};
    uint32_t offsets[7] = {0}, refs[256] = {0};
    CHECK(roman_scene_attach(&plain, px_a, 384 * 128, 384, 128, 384, items_a, 64, dirty_a, 6, 0xff12161eu));
    CHECK(roman_scene_attach(&indexed, px_b, 384 * 128, 384, 128, 384, items_b, 64, dirty_b, 6, 0xff12161eu));
    CHECK(roman_scene_tile_count(&indexed) == 6);
    CHECK(!roman_scene_attach_index(&indexed, offsets, 6, refs, 256));
    CHECK(roman_scene_attach_index(&indexed, offsets, 7, refs, 256));
    for (size_t i = 0; i < 64; i++) {
        RomanBox b = {0};
        roman_box_set(&b, (float)((i * 37) % 340), (float)((i * 23) % 100), 42.0f, 24.0f, 5.0f);
        uint32_t col = ((i & 3) == 0 ? 0x99000000u : 0xff000000u) |
                       (((uint32_t)((i * 53) & 255)) << 16) |
                       (((uint32_t)((i * 97) & 255)) << 8) |
                       ((uint32_t)((i * 193) & 255));
        CHECK(roman_scene_put(&plain, i, &b, col) && roman_scene_put(&indexed, i, &b, col));
    }
    CHECK(roman_scene_render(&plain) == 6 && roman_scene_render(&indexed) == 6);
    CHECK(!memcmp(px_a, px_b, sizeof(px_a)));

    RomanBox same = items_a[10].box;
    CHECK(roman_scene_put(&plain, 10, &same, 0xccff8844u) && roman_scene_put(&indexed, 10, &same, 0xccff8844u));
    CHECK(roman_scene_render(&plain) == roman_scene_render(&indexed));
    CHECK(!memcmp(px_a, px_b, sizeof(px_a)));

    RomanBox moved = {0};
    roman_box_set(&moved, 300.0f, 90.0f, 60.0f, 28.0f, 6.0f);
    CHECK(roman_scene_put(&plain, 5, &moved, 0xff44cc88u) && roman_scene_put(&indexed, 5, &moved, 0xff44cc88u));
    CHECK(roman_scene_put(&plain, 20, &items_a[20].box, 0u) && roman_scene_put(&indexed, 20, &items_b[20].box, 0u));
    CHECK(roman_scene_render(&plain) == roman_scene_render(&indexed));
    CHECK(!memcmp(px_a, px_b, sizeof(px_a)));

    uint32_t tiny_refs[4] = {0};
    CHECK(roman_scene_attach_index(&indexed, offsets, 7, tiny_refs, 4));
    CHECK(roman_scene_put(&plain, 0, &moved, 0xaaff3366u) && roman_scene_put(&indexed, 0, &moved, 0xaaff3366u));
    CHECK(roman_scene_render(&plain) == roman_scene_render(&indexed));
    CHECK(!memcmp(px_a, px_b, sizeof(px_a)));
    return 0;
}

static int test_blend_and_projection(void) {
    for (uint32_t op = ROMAN_MULTIPLY; op <= ROMAN_LUMINOSITY; op++) {
        CHECK(roman_compose(0x80408020u, 0u, op) == 0x80408020u);
        CHECK(roman_compose(0u, 0x80408020u, op) == 0x80408020u);
    }
    CHECK(roman_compose(0xffff0000u, 0xff00ff00u, ROMAN_DIFFERENCE) == 0xffffff00u);
    CHECK(roman_compose(0xffffffffu, 0xff000000u, ROMAN_COLOR_DODGE) == 0xff000000u);
    CHECK(roman_compose(0xff000000u, 0xffffffffu, ROMAN_COLOR_BURN) == 0xffffffffu);

    RomanStop stops[2] = {{0.0f, 0xffff0000u}, {1.0f, 0x000000ffu}};
    RomanInk ink = {0};
    ink.a = 1.0f; ink.stops = stops; ink.stop_count = 2;
    CHECK(roman_ink_sample(&ink, 0.5f, 0.0f) == 0x80400040u);

    double inverse[9] = {1.0, 0.0, -0.5, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
    uint32_t texels[3] = {0xffffffffu, 0xdeadbeefu, 0xff000000u};
    uint32_t out[3] = {0};
    roman_project_row(out, 3, texels, 1, 2, 2, inverse, 0, 0);
    CHECK(out[0] == 0x80808080u && out[1] == 0x80808080u && out[2] == 0u);
    inverse[8] = 0.0;
    roman_project_row(out, 3, texels, 1, 2, 2, inverse, 0, 0);
    CHECK(out[0] == 0u && out[1] == 0u && out[2] == 0u);
    return 0;
}

int main(void) {
    if (test_scene_damage()) return 1;
    if (test_scene_spatial_index()) return 1;
    if (test_blend_and_projection()) return 1;
    puts("PASS layers_test: scene damage, spatial index, blend endpoints, homography");
    return 0;
}
