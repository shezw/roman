/* Unified SIMD platform dispatch (ARM NEON or x86/x86-64 SSE2/SSSE3).
 * Included by c/roman.c after roman-generated.inc when ROMAN_SIMD is defined. */
#ifndef ROMAN_PLATFORM_SIMD_H
#define ROMAN_PLATFORM_SIMD_H

#if defined(ROMAN_NEON)
#include "neon.h"
static inline void simd_clear_u32(uint32_t *ptr, size_t count, uint32_t val)
{
    if ((val & 0xffu) * 0x01010101u == val && count >= 16) {
        __builtin_memset(ptr, (int)(val & 0xffu), count * 4);
        return;
    }
    size_t i = 0;
    if (count >= 8) {
        while (i < count && ((uintptr_t)(ptr + i) & 15u) != 0u) ptr[i++] = val;
    }
    uint32x4_t v = vdupq_n_u32(val);
    for (; i + 16 <= count; i += 16) {
        vst1q_u32(ptr + i, v);
        vst1q_u32(ptr + i + 4, v);
        vst1q_u32(ptr + i + 8, v);
        vst1q_u32(ptr + i + 12, v);
    }
    for (; i + 4 <= count; i += 4) vst1q_u32(ptr + i, v);
    for (; i < count; i++) ptr[i] = val;
}
#define simd_blend_scaled_row neon_blend_scaled_row
#define simd_sample_radial_d2_row neon_sample_radial_d2_row
#define simd_over_radial_d2_row neon_over_radial_d2_row
#elif defined(ROMAN_SSE2)
#include "sse2.h"
static inline void simd_clear_u32(uint32_t *ptr, size_t count, uint32_t val)
{
    if ((val & 0xffu) * 0x01010101u == val && count >= 16) {
        __builtin_memset(ptr, (int)(val & 0xffu), count * 4);
        return;
    }
    size_t i = 0;
    if (count >= 8) {
        while (i < count && ((uintptr_t)(ptr + i) & 15u) != 0u) ptr[i++] = val;
    }
    __m128i v = _mm_set1_epi32((int)val);
    for (; i + 16 <= count; i += 16) {
        _mm_store_si128((__m128i *)(ptr + i), v);
        _mm_store_si128((__m128i *)(ptr + i + 4), v);
        _mm_store_si128((__m128i *)(ptr + i + 8), v);
        _mm_store_si128((__m128i *)(ptr + i + 12), v);
    }
    for (; i + 4 <= count; i += 4) _mm_storeu_si128((__m128i *)(ptr + i), v);
    for (; i < count; i++) ptr[i] = val;
}
#define simd_blend_scaled_row sse2_blend_scaled_row
#define simd_sample_radial_d2_row sse2_sample_radial_d2_row
#define simd_over_radial_d2_row sse2_over_radial_d2_row
#endif

#endif /* ROMAN_PLATFORM_SIMD_H */
