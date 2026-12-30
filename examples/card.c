/*
 * Roman · Pure C11 Dirty-Region Card Redraw Demo
 * BSD 3-Clause License — see LICENSE.
 */
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include "roman_internal.h"

static void card(const RomanCanvas *view, float x, bool active) {
    roman_canvas_rect(view, x, 8.0f, 190.0f, 63.0f, active ? 0xff2d3b4eu : 0xff1e232au, 8.0f);
    roman_canvas_rect(view, x + 163.703125f, 16.5f, 18.296875f, 19.0f, 0xff3a4759u, 4.0f);
    roman_canvas_rect(view, x + 8.0f, 59.0f, 174.0f, 4.0f, 0xff3a86ffu, 2.0f);
}

static void update(const RomanCanvas *frame, float old_x, float x, bool active) {
    float left = old_x < x ? old_x : x;
    float right = old_x > x ? old_x : x;
    RomanCanvas patch = {0};
    roman_canvas_clip_from(&patch, frame, left, 8.0f, right - left + 190.0f, 63.0f);
    roman_canvas_paint(&patch, 0xff121417u);
    card(&patch, x, active);
}

int main(void) {
    static uint32_t pixels[224 * 80];
    static uint32_t reference[224 * 80];
    RomanCanvas frame = {0};
    RomanCanvas full = {0};
    bool ok1 = roman_canvas_attach(&frame, pixels, 224 * 80, 220, 80, 224);
    bool ok2 = roman_canvas_attach(&full, reference, 224 * 80, 220, 80, 224);
    assert(ok1 && ok2);
    (void)ok1;
    (void)ok2;

    roman_canvas_paint(&frame, 0xff121417u);
    float x = 8.0f;
    card(&frame, x, false);
    for (int32_t i = 0; i < 60; i++) {
        float next = 8.0f + (float)((i / 2) % 16);
        bool active = (i & 1) == 0;
        update(&frame, x, next, active);
        roman_canvas_paint(&full, 0xff121417u);
        card(&full, next, active);
        for (int32_t j = 0; j < 224 * 80; j++) {
            assert(pixels[j] == reference[j]);
        }
        x = next;
    }
    puts("60 partial redraws matched the full frame.");

    const int32_t iterations = 20000;
    uint32_t check = 0u;
    for (int32_t run = 0; run < 5; run++) {
        clock_t start = clock();
        for (int32_t i = 0; i < iterations; i++) {
            float next = 8.0f + (float)((i / 2) % 16);
            update(&frame, x, next, (i & 1) == 0);
            x = next;
            check += pixels[i % (224 * 80)];
        }
        double ticks = (double)(clock() - start);
        double us = ticks * 1000000.0 / (double)CLOCKS_PER_SEC / (double)iterations;
        printf("%.3f us/update  %08x\n", us, check);
    }
    return 0;
}
