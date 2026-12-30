/*
 * Roman — Tile Iteration Helpers
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

int32_t roman_tile_size(int32_t remaining, int32_t limit) {
    return remaining < limit ? remaining : limit;
}

bool roman_tile_next(int32_t *x, int32_t *y, int32_t w, int32_t h,
                     int32_t left, int32_t right, int32_t bottom) {
    if (w <= 0 || h <= 0 || *x >= right || *y >= bottom) return false;
    if (w >= right - *x) {
        *x = left;
        if (h >= bottom - *y) {
            *y = bottom;
            return false;
        }
        *y += h;
    } else {
        *x += w;
    }
    return true;
}
