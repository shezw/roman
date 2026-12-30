/*
 * Roman — Optional Retained Box Layer with Zero-Heap CSR Tile Spatial Index
 * BSD 3-Clause License — see LICENSE.
 */
#include "roman_internal.h"

#ifndef ROMAN_LITE

ROMAN_INTERNAL bool roman_scene_attach(RomanScene *s, uint32_t *pixels, size_t pixel_len,
                                       int32_t width, int32_t height, int32_t stride,
                                       RomanItem *items, size_t item_count,
                                       uint8_t *dirty, size_t dirty_len, uint32_t background) {
    s->width = 0;
    s->height = 0;
    s->has_index = false;
    s->index_dirty = false;
    s->index_valid = false;
    if ((background >> 24) != 255u ||
        !roman_canvas_attach(&s->target, pixels, pixel_len, width, height, stride)) return false;
    s->cols = (size_t)((width + 127) / 128);
    size_t count = s->cols * (size_t)((height + 63) / 64);
    if (dirty_len < count) return false;
    s->width = width;
    s->height = height;
    s->items = items;
    s->item_count = item_count;
    s->dirty = dirty;
    s->dirty_len = dirty_len;
    s->tile_n = count;
    s->background = background;
    for (size_t i = 0; i < count; i++) s->dirty[i] = 1u;
    return true;
}

ROMAN_INTERNAL size_t roman_scene_tile_count(const RomanScene *s) {
    return s->tile_n;
}

ROMAN_INTERNAL bool roman_scene_attach_index(RomanScene *s, uint32_t *tile_offsets, size_t offsets_len,
                                             uint32_t *tile_items, size_t items_len) {
    s->has_index = false;
    s->index_valid = false;
    if (s->width == 0 || offsets_len <= s->tile_n || items_len == 0u) return false;
    s->tile_offsets = tile_offsets;
    s->tile_offsets_len = offsets_len;
    s->tile_items = tile_items;
    s->tile_items_len = items_len;
    s->has_index = true;
    s->index_dirty = true;
    return true;
}

static void scene_invalidate(RomanScene *s, const RomanBox *box) {
    RomanBounds b;
    roman_bounds_set(&b, box->x, box->y, box->width, box->height);
    int32_t bottom = roman_min_i32(s->height * 16, b.bottom);
    int32_t right = roman_min_i32(s->width * 16, b.right);
    for (int32_t y = roman_max_i32(0, b.top) / 1024; y * 1024 < bottom; y++) {
        for (int32_t x = roman_max_i32(0, b.left) / 2048; x * 2048 < right; x++) {
            s->dirty[(size_t)y * s->cols + (size_t)x] = 1u;
        }
    }
}

static void scene_rebuild_index(RomanScene *s) {
    s->index_dirty = false;
    s->index_valid = false;
    size_t tn = s->tile_n;
    for (size_t t = 0; t <= tn; t++) s->tile_offsets[t] = 0u;
    int32_t mh = s->height * 16;
    int32_t mw = s->width * 16;
    for (size_t i = 0; i < s->item_count; i++) {
        if ((s->items[i].argb >> 24) == 0u) continue;
        RomanBounds b;
        roman_bounds_set(&b, s->items[i].box.x, s->items[i].box.y, s->items[i].box.width, s->items[i].box.height);
        int32_t bottom = roman_min_i32(mh, b.bottom);
        int32_t right = roman_min_i32(mw, b.right);
        int32_t y0 = roman_max_i32(0, b.top) / 1024;
        int32_t x0 = roman_max_i32(0, b.left) / 2048;
        for (int32_t ty = y0; ty * 1024 < bottom; ty++) {
            size_t row = (size_t)ty * s->cols;
            for (int32_t tx = x0; tx * 2048 < right; tx++) {
                s->tile_offsets[row + (size_t)tx + 1u]++;
            }
        }
    }
    for (size_t t = 1u; t <= tn; t++) s->tile_offsets[t] += s->tile_offsets[t - 1u];
    if ((size_t)s->tile_offsets[tn] > s->tile_items_len) return;
    for (size_t i = 0; i < s->item_count; i++) {
        if ((s->items[i].argb >> 24) == 0u) continue;
        RomanBounds b;
        roman_bounds_set(&b, s->items[i].box.x, s->items[i].box.y, s->items[i].box.width, s->items[i].box.height);
        int32_t bottom = roman_min_i32(mh, b.bottom);
        int32_t right = roman_min_i32(mw, b.right);
        int32_t y0 = roman_max_i32(0, b.top) / 1024;
        int32_t x0 = roman_max_i32(0, b.left) / 2048;
        for (int32_t ty = y0; ty * 1024 < bottom; ty++) {
            size_t row = (size_t)ty * s->cols;
            for (int32_t tx = x0; tx * 2048 < right; tx++) {
                size_t ti = row + (size_t)tx;
                size_t pos = (size_t)s->tile_offsets[ti];
                s->tile_items[pos] = (uint32_t)i;
                s->tile_offsets[ti] = (uint32_t)(pos + 1u);
            }
        }
    }
    for (size_t t = tn; t > 0u; t--) s->tile_offsets[t] = s->tile_offsets[t - 1u];
    s->tile_offsets[0] = 0u;
    s->index_valid = true;
}

ROMAN_INTERNAL bool roman_scene_put(RomanScene *s, size_t index, const RomanBox *box, uint32_t argb) {
    if (s->width == 0 || index >= s->item_count) return false;
    bool old_vis = (s->items[index].argb >> 24) != 0u;
    bool new_vis = (argb >> 24) != 0u;
    RomanBox old_b = s->items[index].box;
    bool same_rect = old_vis == new_vis &&
                     old_b.x == box->x && old_b.y == box->y &&
                     old_b.width == box->width && old_b.height == box->height;
    if (old_vis) scene_invalidate(s, &old_b);
    s->items[index].box = *box;
    s->items[index].argb = argb;
    if (new_vis) scene_invalidate(s, box);
    if (!same_rect) s->index_dirty = true;
    return true;
}

ROMAN_INTERNAL size_t roman_scene_render(RomanScene *s) {
    if (s->width == 0) return 0u;
    if (s->has_index && s->index_dirty) scene_rebuild_index(s);
    size_t count = 0u, index = 0u;
    int32_t x = 0, y = 0;
    while (y < s->height) {
        int32_t w = roman_tile_size(s->width - x, 128);
        int32_t h = roman_tile_size(s->height - y, 64);
        if (s->dirty[index] != 0u) {
            RomanCanvas part;
            roman_canvas_clip_from(&part, &s->target, (float)x, (float)y, (float)w, (float)h);
            roman_canvas_paint(&part, s->background);
            if (s->has_index && s->index_valid) {
                size_t k0 = (size_t)s->tile_offsets[index];
                size_t k1 = (size_t)s->tile_offsets[index + 1u];
                for (size_t k = k0; k < k1; k++) {
                    size_t idx = (size_t)s->tile_items[k];
                    uint32_t c = s->items[idx].argb;
                    if ((c >> 24) == 0u) continue;
                    roman_canvas_fill(&part, &s->items[idx].box, c);
                }
            } else {
                for (size_t i = 0; i < s->item_count; i++) {
                    uint32_t c = s->items[i].argb;
                    if ((c >> 24) == 0u) continue;
                    const RomanBox *b = &s->items[i].box;
                    if (b->x >= (float)(x + w) || b->y >= (float)(y + h) ||
                        b->x + b->width <= (float)x || b->y + b->height <= (float)y) continue;
                    roman_canvas_fill(&part, b, c);
                }
            }
            s->dirty[index] = 0u;
            count++;
        }
        index++;
        if (!roman_tile_next(&x, &y, w, h, 0, s->width, s->height)) break;
    }
    return count;
}

#endif /* !ROMAN_LITE */
