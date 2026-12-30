/* x86 / x86-64 SSE2 (with optional SSSE3 fast paths).
 * Four associated channels (little-endian BGRA), exact round(x / 255).
 * Never reads padding; remaining tails fall through to the CX scalar kernel. */
#include <emmintrin.h>
#ifdef __SSSE3__
#include <tmmintrin.h>
#endif

static inline __m128i sse_div255(__m128i n)
{
    __m128i t = _mm_add_epi16(n, _mm_set1_epi16(128));
    return _mm_srli_epi16(_mm_add_epi16(t, _mm_srli_epi16(t, 8)), 8);
}

static inline __m128i sse_scale16(__m128i v, __m128i a)
{
    return sse_div255(_mm_mullo_epi16(v, a));
}

/* Broadcast lane 3 (alpha) of each pixel into all 4 16-bit lanes of that pixel. */
static inline __m128i sse_splat_alpha16(__m128i px16)
{
    __m128i lo = _mm_shufflelo_epi16(px16, _MM_SHUFFLE(3, 3, 3, 3));
    return _mm_shufflehi_epi16(lo, _MM_SHUFFLE(3, 3, 3, 3));
}

static inline __m128i sse_inv16(__m128i v)
{
    return _mm_sub_epi16(_mm_set1_epi16(255), v);
}

static inline __m128i sse_min_epu16(__m128i a, __m128i b)
{
    __m128i bias = _mm_set1_epi16((short)-32768);
    __m128i m = _mm_cmpgt_epi16(_mm_xor_si128(a, bias), _mm_xor_si128(b, bias));
    return _mm_or_si128(_mm_and_si128(m, b), _mm_andnot_si128(m, a));
}

static inline __m128i sse_max_epu16(__m128i a, __m128i b)
{
    __m128i bias = _mm_set1_epi16((short)-32768);
    __m128i m = _mm_cmpgt_epi16(_mm_xor_si128(a, bias), _mm_xor_si128(b, bias));
    return _mm_or_si128(_mm_and_si128(m, a), _mm_andnot_si128(m, b));
}

/* Load 4 pixels as two 16-bit vectors (2 pixels each), optionally scaled by mask*opacity. */
static inline void sse_load_src4(const uint32_t *src, const uint32_t *mask, uint8_t opacity,
                                 __m128i *s_lo, __m128i *s_hi)
{
    __m128i zero = _mm_setzero_si128();
    __m128i sv = _mm_loadu_si128((const __m128i *)src);
    __m128i lo = _mm_unpacklo_epi8(sv, zero);
    __m128i hi = _mm_unpackhi_epi8(sv, zero);
    if (mask || opacity != 255) {
        __m128i op = _mm_set1_epi16((short)opacity);
        __m128i alo = op, ahi = op;
        if (mask) {
            __m128i mv = _mm_loadu_si128((const __m128i *)mask);
            alo = sse_splat_alpha16(_mm_unpacklo_epi8(mv, zero));
            ahi = sse_splat_alpha16(_mm_unpackhi_epi8(mv, zero));
            if (opacity != 255) {
                alo = sse_scale16(alo, op);
                ahi = sse_scale16(ahi, op);
            }
        }
        lo = sse_scale16(lo, alo);
        hi = sse_scale16(hi, ahi);
    }
    *s_lo = lo;
    *s_hi = hi;
}

static int blend_over8(uint32_t *dst, const uint32_t *src, const uint32_t *mask, int n, uint8_t opacity)
{
    __m128i zero = _mm_setzero_si128();
    int x = 0;
    if (!mask && opacity == 255) {
        __m128i all_ff = _mm_set1_epi8((char)-1);
        for (; x <= n - 4; x += 4) {
            __m128i sv = _mm_loadu_si128((const __m128i *)(src + x));
            if ((_mm_movemask_epi8(_mm_cmpeq_epi8(sv, all_ff)) & 0x8888) == 0x8888) {
                _mm_storeu_si128((__m128i *)(dst + x), sv);
                continue;
            }
            if (_mm_movemask_epi8(_mm_cmpeq_epi8(sv, zero)) == 0xffff) continue;
            __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
            __m128i slo = _mm_unpacklo_epi8(sv, zero);
            __m128i shi = _mm_unpackhi_epi8(sv, zero);
            __m128i dlo = _mm_unpacklo_epi8(dv, zero);
            __m128i dhi = _mm_unpackhi_epi8(dv, zero);
            __m128i ilo = sse_inv16(sse_splat_alpha16(slo));
            __m128i ihi = sse_inv16(sse_splat_alpha16(shi));
            __m128i rlo = _mm_add_epi16(slo, sse_scale16(dlo, ilo));
            __m128i rhi = _mm_add_epi16(shi, sse_scale16(dhi, ihi));
            _mm_storeu_si128((__m128i *)(dst + x), _mm_packus_epi16(rlo, rhi));
        }
        return x;
    }
    for (; x <= n - 4; x += 4) {
        __m128i slo, shi;
        sse_load_src4(src + x, mask ? mask + x : NULL, opacity, &slo, &shi);
        __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
        __m128i dlo = _mm_unpacklo_epi8(dv, zero);
        __m128i dhi = _mm_unpackhi_epi8(dv, zero);
        __m128i ilo = sse_inv16(sse_splat_alpha16(slo));
        __m128i ihi = sse_inv16(sse_splat_alpha16(shi));
        __m128i rlo = _mm_add_epi16(slo, sse_scale16(dlo, ilo));
        __m128i rhi = _mm_add_epi16(shi, sse_scale16(dhi, ihi));
        _mm_storeu_si128((__m128i *)(dst + x), _mm_packus_epi16(rlo, rhi));
    }
    return x;
}

static int blend_masked_copy8(uint32_t *dst, const uint32_t *src, const uint32_t *mask, int n)
{
    __m128i zero = _mm_setzero_si128();
    int x = 0;
    for (; x <= n - 4; x += 4) {
        __m128i sv = _mm_loadu_si128((const __m128i *)(src + x));
        __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
        __m128i mv = _mm_loadu_si128((const __m128i *)(mask + x));
        __m128i slo = _mm_unpacklo_epi8(sv, zero);
        __m128i shi = _mm_unpackhi_epi8(sv, zero);
        __m128i dlo = _mm_unpacklo_epi8(dv, zero);
        __m128i dhi = _mm_unpackhi_epi8(dv, zero);
        __m128i mlo = sse_splat_alpha16(_mm_unpacklo_epi8(mv, zero));
        __m128i mhi = sse_splat_alpha16(_mm_unpackhi_epi8(mv, zero));
        __m128i rlo = sse_div255(_mm_add_epi16(_mm_mullo_epi16(slo, mlo),
                                               _mm_mullo_epi16(dlo, sse_inv16(mlo))));
        __m128i rhi = sse_div255(_mm_add_epi16(_mm_mullo_epi16(shi, mhi),
                                               _mm_mullo_epi16(dhi, sse_inv16(mhi))));
        _mm_storeu_si128((__m128i *)(dst + x), _mm_packus_epi16(rlo, rhi));
    }
    return x;
}

static inline __m128i sse_blend_sep2(__m128i s, __m128i d, uint32_t op)
{
    __m128i sa = sse_splat_alpha16(s);
    __m128i da = sse_splat_alpha16(d);
    __m128i inv_sa = sse_inv16(sa);
    __m128i inv_da = sse_inv16(da);
    __m128i val;
    if (op == ROMAN_MULTIPLY) {
        val = _mm_mullo_epi16(s, d);
    } else if (op == ROMAN_DARKEN) {
        val = sse_min_epu16(_mm_mullo_epi16(s, da), _mm_mullo_epi16(d, sa));
    } else if (op == ROMAN_LIGHTEN) {
        val = sse_max_epu16(_mm_mullo_epi16(s, da), _mm_mullo_epi16(d, sa));
    } else if (op == ROMAN_DIFFERENCE) {
        __m128i a = _mm_mullo_epi16(s, da), b = _mm_mullo_epi16(d, sa);
        val = _mm_or_si128(_mm_subs_epu16(a, b), _mm_subs_epu16(b, a));
    } else if (op == ROMAN_EXCLUSION) {
        __m128i pair = _mm_mullo_epi16(s, d);
        val = _mm_add_epi16(_mm_sub_epi16(_mm_mullo_epi16(s, da), pair),
                            _mm_sub_epi16(_mm_mullo_epi16(d, sa), pair));
    } else {
        /* OVERLAY / HARD_LIGHT */
        __m128i pair = _mm_mullo_epi16(s, d);
        __m128i ia = _mm_sub_epi16(sa, s), ib = _mm_sub_epi16(da, d);
        __m128i high = _mm_sub_epi16(_mm_mullo_epi16(sa, da),
                                     _mm_slli_epi16(_mm_mullo_epi16(ia, ib), 1));
        /* s, d, ia, ib are in 0..255 so signed cmpgt is exact */
        __m128i gt = (op == ROMAN_OVERLAY) ? _mm_cmpgt_epi16(d, ib) : _mm_cmpgt_epi16(s, ia);
        __m128i low_v = _mm_slli_epi16(pair, 1);
        val = _mm_or_si128(_mm_and_si128(gt, high), _mm_andnot_si128(gt, low_v));
    }
    __m128i sum = _mm_add_epi16(val, _mm_add_epi16(_mm_mullo_epi16(s, inv_da),
                                                   _mm_mullo_epi16(d, inv_sa)));
    __m128i rgb = sse_div255(sum);
    __m128i out_a = _mm_add_epi16(sa, sse_scale16(da, inv_sa));
    __m128i amask = _mm_set_epi16(-1, 0, 0, 0, -1, 0, 0, 0);
    return _mm_or_si128(_mm_and_si128(amask, out_a), _mm_andnot_si128(amask, rgb));
}

static int blend8(uint32_t *dst, const uint32_t *src, const uint32_t *mask, int n,
                  uint32_t op, uint8_t opacity)
{
    if (op == ROMAN_OVER) return blend_over8(dst, src, mask, n, opacity);
    if (op > ROMAN_LIGHTEN && op != ROMAN_HARD_LIGHT &&
        op != ROMAN_DIFFERENCE && op != ROMAN_EXCLUSION) return 0;
    __m128i zero = _mm_setzero_si128();
    int x = 0;
    if (op == ROMAN_ADD) {
        if (!mask && opacity == 255) {
            for (; x <= n - 16; x += 16) {
                __m128i *dp = (__m128i *)(dst + x);
                const __m128i *sp = (const __m128i *)(src + x);
                _mm_storeu_si128(dp,     _mm_adds_epu8(_mm_loadu_si128(sp),     _mm_loadu_si128(dp)));
                _mm_storeu_si128(dp + 1, _mm_adds_epu8(_mm_loadu_si128(sp + 1), _mm_loadu_si128(dp + 1)));
                _mm_storeu_si128(dp + 2, _mm_adds_epu8(_mm_loadu_si128(sp + 2), _mm_loadu_si128(dp + 2)));
                _mm_storeu_si128(dp + 3, _mm_adds_epu8(_mm_loadu_si128(sp + 3), _mm_loadu_si128(dp + 3)));
            }
            for (; x <= n - 4; x += 4) {
                __m128i sv = _mm_loadu_si128((const __m128i *)(src + x));
                __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
                _mm_storeu_si128((__m128i *)(dst + x), _mm_adds_epu8(sv, dv));
            }
            return x;
        }
        for (; x <= n - 4; x += 4) {
            __m128i slo, shi;
            sse_load_src4(src + x, mask ? mask + x : NULL, opacity, &slo, &shi);
            __m128i s8 = _mm_packus_epi16(slo, shi);
            __m128i d8 = _mm_loadu_si128((const __m128i *)(dst + x));
            _mm_storeu_si128((__m128i *)(dst + x), _mm_adds_epu8(s8, d8));
        }
        return x;
    }
    if (op == ROMAN_SCREEN) {
        for (; x <= n - 4; x += 4) {
            __m128i slo, shi;
            sse_load_src4(src + x, mask ? mask + x : NULL, opacity, &slo, &shi);
            __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
            __m128i dlo = _mm_unpacklo_epi8(dv, zero);
            __m128i dhi = _mm_unpackhi_epi8(dv, zero);
            __m128i rlo = _mm_add_epi16(slo, sse_scale16(dlo, sse_inv16(slo)));
            __m128i rhi = _mm_add_epi16(shi, sse_scale16(dhi, sse_inv16(shi)));
            _mm_storeu_si128((__m128i *)(dst + x), _mm_packus_epi16(rlo, rhi));
        }
        return x;
    }
    if (op == ROMAN_IN || op == ROMAN_OUT) {
        const bool is_in = op == ROMAN_IN;
        for (; x <= n - 4; x += 4) {
            __m128i slo, shi;
            sse_load_src4(src + x, mask ? mask + x : NULL, opacity, &slo, &shi);
            __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
            __m128i dalo = sse_splat_alpha16(_mm_unpacklo_epi8(dv, zero));
            __m128i dahi = sse_splat_alpha16(_mm_unpackhi_epi8(dv, zero));
            if (!is_in) { dalo = sse_inv16(dalo); dahi = sse_inv16(dahi); }
            _mm_storeu_si128((__m128i *)(dst + x),
                             _mm_packus_epi16(sse_scale16(slo, dalo), sse_scale16(shi, dahi)));
        }
        return x;
    }
    if (op == ROMAN_DST_IN || op == ROMAN_DST_OUT) {
        const bool is_in = op == ROMAN_DST_IN;
        for (; x <= n - 4; x += 4) {
            __m128i slo, shi;
            sse_load_src4(src + x, mask ? mask + x : NULL, opacity, &slo, &shi);
            __m128i salo = sse_splat_alpha16(slo);
            __m128i sahi = sse_splat_alpha16(shi);
            if (!is_in) { salo = sse_inv16(salo); sahi = sse_inv16(sahi); }
            __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
            __m128i dlo = _mm_unpacklo_epi8(dv, zero);
            __m128i dhi = _mm_unpackhi_epi8(dv, zero);
            _mm_storeu_si128((__m128i *)(dst + x),
                             _mm_packus_epi16(sse_scale16(dlo, salo), sse_scale16(dhi, sahi)));
        }
        return x;
    }
    if (op == ROMAN_DST_OVER) {
        for (; x <= n - 4; x += 4) {
            __m128i slo, shi;
            sse_load_src4(src + x, mask ? mask + x : NULL, opacity, &slo, &shi);
            __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
            __m128i dlo = _mm_unpacklo_epi8(dv, zero);
            __m128i dhi = _mm_unpackhi_epi8(dv, zero);
            __m128i ilo = sse_inv16(sse_splat_alpha16(dlo));
            __m128i ihi = sse_inv16(sse_splat_alpha16(dhi));
            __m128i rlo = _mm_add_epi16(dlo, sse_scale16(slo, ilo));
            __m128i rhi = _mm_add_epi16(dhi, sse_scale16(shi, ihi));
            _mm_storeu_si128((__m128i *)(dst + x), _mm_packus_epi16(rlo, rhi));
        }
        return x;
    }
    if (op >= ROMAN_MULTIPLY) {
        for (; x <= n - 4; x += 4) {
            __m128i slo, shi;
            sse_load_src4(src + x, mask ? mask + x : NULL, opacity, &slo, &shi);
            __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
            __m128i dlo = _mm_unpacklo_epi8(dv, zero);
            __m128i dhi = _mm_unpackhi_epi8(dv, zero);
            __m128i rlo = sse_blend_sep2(slo, dlo, op);
            __m128i rhi = sse_blend_sep2(shi, dhi, op);
            _mm_storeu_si128((__m128i *)(dst + x), _mm_packus_epi16(rlo, rhi));
        }
        return x;
    }
    __m128i one = _mm_set1_epi16(255);
    for (; x <= n - 4; x += 4) {
        __m128i slo, shi;
        sse_load_src4(src + x, mask ? mask + x : NULL, opacity, &slo, &shi);
        __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
        __m128i dlo = _mm_unpacklo_epi8(dv, zero);
        __m128i dhi = _mm_unpackhi_epi8(dv, zero);
        __m128i salo = sse_splat_alpha16(slo), sahi = sse_splat_alpha16(shi);
        __m128i dalo = sse_splat_alpha16(dlo), dahi = sse_splat_alpha16(dhi);
        __m128i fslo = one, fshi = one, fdlo = zero, fdhi = zero;
        if (op == ROMAN_CLEAR) { fslo = zero; fshi = zero; }
        else if (op == ROMAN_DST) { fslo = zero; fshi = zero; fdlo = one; fdhi = one; }
        else if (op == ROMAN_ATOP) {
            fslo = dalo; fshi = dahi; fdlo = sse_inv16(salo); fdhi = sse_inv16(sahi);
        } else if (op == ROMAN_DST_ATOP) {
            fslo = sse_inv16(dalo); fshi = sse_inv16(dahi); fdlo = salo; fdhi = sahi;
        } else if (op == ROMAN_XOR) {
            fslo = sse_inv16(dalo); fshi = sse_inv16(dahi);
            fdlo = sse_inv16(salo); fdhi = sse_inv16(sahi);
        }
        __m128i rlo = sse_div255(_mm_add_epi16(_mm_mullo_epi16(slo, fslo),
                                               _mm_mullo_epi16(dlo, fdlo)));
        __m128i rhi = sse_div255(_mm_add_epi16(_mm_mullo_epi16(shi, fshi),
                                               _mm_mullo_epi16(dhi, fdhi)));
        _mm_storeu_si128((__m128i *)(dst + x), _mm_packus_epi16(rlo, rhi));
    }
    return x;
}

void roman_ink_row(uint32_t *dst, uint8_t *alpha, uint8_t *mask, int32_t count, uint32_t argb)
{
    uint32_t ink = roman_premultiply(argb);
    uint8_t ia = (uint8_t)(ink >> 24);
    if (!ia || count <= 0) return;
    __m128i zero = _mm_setzero_si128();
    int32_t i = 0;
    if (dst) {
        __m128i ink4 = _mm_set1_epi32((int)ink);
        __m128i ink16 = _mm_unpacklo_epi8(ink4, zero);
        for (; i <= count - 4; i += 4) {
            uint32_t m32;
            __builtin_memcpy(&m32, mask + i, 4);
            if (!m32) continue;
            if (m32 == 0xffffffffu && ia == 255u) {
                _mm_storeu_si128((__m128i *)(dst + i), ink4);
                continue;
            }
            __m128i mv = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)m32), zero);
            /* Broadcast each mask byte into 4 lanes of a 16-bit pixel */
            __m128i mlo = _mm_unpacklo_epi16(mv, mv);
            mlo = _mm_unpacklo_epi32(mlo, mlo); /* m0,m0,m0,m0, m1,m1,m1,m1 */
            __m128i mhi = _mm_unpacklo_epi16(_mm_srli_epi64(mv, 32), _mm_srli_epi64(mv, 32));
            mhi = _mm_unpacklo_epi32(mhi, mhi); /* m2,m2,m2,m2, m3,m3,m3,m3 */
            __m128i slo = sse_scale16(ink16, mlo);
            __m128i shi = sse_scale16(ink16, mhi);
            __m128i ilo = sse_inv16(sse_splat_alpha16(slo));
            __m128i ihi = sse_inv16(sse_splat_alpha16(shi));
            __m128i dv = _mm_loadu_si128((const __m128i *)(dst + i));
            __m128i rlo = _mm_add_epi16(slo, sse_scale16(_mm_unpacklo_epi8(dv, zero), ilo));
            __m128i rhi = _mm_add_epi16(shi, sse_scale16(_mm_unpackhi_epi8(dv, zero), ihi));
            _mm_storeu_si128((__m128i *)(dst + i), _mm_packus_epi16(rlo, rhi));
        }
        if (i < count) roman_scalar_ink_row(dst + i, NULL, mask + i, count - i, argb);
    } else if (alpha) {
        __m128i sa = _mm_set1_epi16((short)ia);
        for (; i <= count - 16; i += 16) {
            __m128i mv = _mm_loadu_si128((const __m128i *)(mask + i));
            if (_mm_movemask_epi8(_mm_cmpeq_epi8(mv, zero)) == 0xffff) continue;
            __m128i dv = _mm_loadu_si128((const __m128i *)(alpha + i));
            __m128i alo = _mm_unpacklo_epi8(mv, zero);
            __m128i ahi = _mm_unpackhi_epi8(mv, zero);
            if (ia < 255) {
                alo = sse_scale16(alo, sa);
                ahi = sse_scale16(ahi, sa);
            }
            __m128i dlo = _mm_unpacklo_epi8(dv, zero);
            __m128i dhi = _mm_unpackhi_epi8(dv, zero);
            __m128i rlo = _mm_add_epi16(alo, sse_scale16(dlo, sse_inv16(alo)));
            __m128i rhi = _mm_add_epi16(ahi, sse_scale16(dhi, sse_inv16(ahi)));
            _mm_storeu_si128((__m128i *)(alpha + i), _mm_packus_epi16(rlo, rhi));
        }
        if (i < count) roman_scalar_ink_row(NULL, alpha + i, mask + i, count - i, argb);
    }
}

void roman_mask_row(uint32_t *row, uint32_t *mask, int32_t count)
{
    __m128i zero = _mm_setzero_si128();
    __m128i all_ff = _mm_set1_epi8((char)-1);
    int32_t i = 0;
    for (; i <= count - 4; i += 4) {
        __m128i mv = _mm_loadu_si128((const __m128i *)(mask + i));
        if ((_mm_movemask_epi8(_mm_cmpeq_epi8(mv, all_ff)) & 0x8888) == 0x8888) continue;
        if ((_mm_movemask_epi8(_mm_cmpeq_epi8(mv, zero)) & 0x8888) == 0x8888) {
            _mm_storeu_si128((__m128i *)(row + i), zero);
            continue;
        }
        __m128i pv = _mm_loadu_si128((const __m128i *)(row + i));
        __m128i plo = _mm_unpacklo_epi8(pv, zero);
        __m128i phi = _mm_unpackhi_epi8(pv, zero);
        __m128i mlo = sse_splat_alpha16(_mm_unpacklo_epi8(mv, zero));
        __m128i mhi = sse_splat_alpha16(_mm_unpackhi_epi8(mv, zero));
        _mm_storeu_si128((__m128i *)(row + i),
                         _mm_packus_epi16(sse_scale16(plo, mlo), sse_scale16(phi, mhi)));
    }
    if (i < count) roman_scalar_mask_row(row + i, mask + i, count - i);
}

void roman_extract_alpha(uint32_t *src, uint8_t *dst, size_t count)
{
    size_t i = 0;
#ifdef __SSSE3__
    __m128i sh0 = _mm_setr_epi8(3, 7, 11, 15, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1);
    for (; i + 16 <= count; i += 16) {
        __m128i a0 = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i *)(src + i)), sh0);
        __m128i a1 = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i *)(src + i + 4)), sh0);
        __m128i a2 = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i *)(src + i + 8)), sh0);
        __m128i a3 = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i *)(src + i + 12)), sh0);
        __m128i lo = _mm_unpacklo_epi32(a0, a1);
        __m128i hi = _mm_unpacklo_epi32(a2, a3);
        _mm_storeu_si128((__m128i *)(dst + i), _mm_unpacklo_epi64(lo, hi));
    }
#endif
    for (; i + 8 <= count; i += 8) {
        __m128i a0 = _mm_srli_epi32(_mm_loadu_si128((const __m128i *)(src + i)), 24);
        __m128i a1 = _mm_srli_epi32(_mm_loadu_si128((const __m128i *)(src + i + 4)), 24);
        __m128i p16 = _mm_packs_epi32(a0, a1);
        _mm_storel_epi64((__m128i *)(dst + i), _mm_packus_epi16(p16, p16));
    }
    for (; i < count; i++) dst[i] = (uint8_t)(src[i] >> 24);
}

void roman_span(uint32_t *row, int32_t begin, int32_t end, uint32_t src, int32_t samples)
{
    if (samples <= 0 || begin >= end) return;
    int32_t n = end - begin;
    if (n < 4) {
        roman_scalar_span(row, begin, end, src, samples);
        return;
    }
    if (samples < 256) {
        uint32_t cov = (uint32_t)((samples * 255 + 128) >> 8);
        src = roman_scale(src, cov);
    }
    if (!src) return;
    uint32_t inv = 255u - (src >> 24);
    uint32_t *p = row + begin;
    int32_t i = 0;
    if (!inv) {
        __m128i v = _mm_set1_epi32((int)src);
        for (; i <= n - 16; i += 16) {
            _mm_storeu_si128((__m128i *)(p + i), v);
            _mm_storeu_si128((__m128i *)(p + i + 4), v);
            _mm_storeu_si128((__m128i *)(p + i + 8), v);
            _mm_storeu_si128((__m128i *)(p + i + 12), v);
        }
        for (; i <= n - 4; i += 4) _mm_storeu_si128((__m128i *)(p + i), v);
        for (; i < n; i++) p[i] = src;
        return;
    }
    __m128i zero = _mm_setzero_si128();
    __m128i src16 = _mm_unpacklo_epi8(_mm_set1_epi32((int)src), zero);
    __m128i inv16 = _mm_set1_epi16((short)inv);
    for (; i <= n - 4; i += 4) {
        __m128i dv = _mm_loadu_si128((const __m128i *)(p + i));
        __m128i rlo = _mm_add_epi16(src16, sse_scale16(_mm_unpacklo_epi8(dv, zero), inv16));
        __m128i rhi = _mm_add_epi16(src16, sse_scale16(_mm_unpackhi_epi8(dv, zero), inv16));
        _mm_storeu_si128((__m128i *)(p + i), _mm_packus_epi16(rlo, rhi));
    }
    if (i < n) roman_scalar_span(p, i, n, src, 256);
}

static inline __m128i sse_rgba_u32(const uint8_t *p)
{
    uint32_t v;
    __builtin_memcpy(&v, p, 4);
    __m128i zero = _mm_setzero_si128();
    return _mm_unpacklo_epi16(_mm_unpacklo_epi8(_mm_cvtsi32_si128((int)v), zero), zero);
}

static inline void sse_store_rgba(uint8_t *p, __m128i v)
{
    __m128i t = _mm_packs_epi32(v, v);
    uint32_t word = (uint32_t)_mm_cvtsi128_si32(_mm_packus_epi16(t, t));
    __builtin_memcpy(p, &word, 4);
}

/* Exact Q32 unsigned multiply-high on 4 uint32 lanes: (sum * inv) >> 32 */
static inline __m128i sse_mulhi_epu32(__m128i sum, __m128i inv)
{
    __m128i p02 = _mm_srli_epi64(_mm_mul_epu32(sum, inv), 32);
    __m128i p13 = _mm_srli_epi64(_mm_mul_epu32(_mm_srli_epi64(sum, 32), inv), 32);
    __m128i lo = _mm_unpacklo_epi32(p02, p13);
    __m128i hi = _mm_unpackhi_epi32(p02, p13);
    return _mm_unpacklo_epi64(lo, hi);
}

static void box_axis(uint8_t *d, const uint8_t *s, size_t lines, size_t n,
                     size_t pitch, size_t step, size_t r)
{
    uint32_t inv_s = (uint32_t)((UINT64_C(0x100000000) + 2 * r) / (2 * r + 1));
    __m128i inv = _mm_set1_epi32((int)inv_s);
    for (size_t l = 0; l < lines; l++) {
        if (l) { s += pitch; d += pitch; }
        __m128i sum = _mm_set1_epi32((int)r);
        for (size_t i = 0; i < r && i < n; i++) sum = _mm_add_epi32(sum, sse_rgba_u32(s + i * step));
        for (size_t i = 0; i < n; i++) {
            if (r < n - i) sum = _mm_add_epi32(sum, sse_rgba_u32(s + (i + r) * step));
            sse_store_rgba(d + i * step, sse_mulhi_epu32(sum, inv));
            if (i >= r) sum = _mm_sub_epi32(sum, sse_rgba_u32(s + (i - r) * step));
        }
    }
}

static void box_axis_clamp(uint8_t *d, const uint8_t *s, size_t lines, size_t n,
                           size_t pitch, size_t step, size_t r)
{
    uint32_t inv_s = (uint32_t)((UINT64_C(0x100000000) + 2 * r) / (2 * r + 1));
    __m128i inv = _mm_set1_epi32((int)inv_s);
    size_t last = n - 1;
    for (size_t l = 0; l < lines; l++) {
        if (l) { s += pitch; d += pitch; }
        __m128i p0 = sse_rgba_u32(s), pn = sse_rgba_u32(s + last * step);
        __m128i rp1 = _mm_set1_epi32((int)(r + 1));
        __m128i m02 = _mm_mul_epu32(p0, rp1);
        __m128i m13 = _mm_mul_epu32(_mm_srli_epi64(p0, 32), rp1);
        __m128i prod = _mm_unpacklo_epi64(_mm_unpacklo_epi32(m02, m13), _mm_unpackhi_epi32(m02, m13));
        __m128i sum = _mm_add_epi32(_mm_set1_epi32((int)r), prod);
        for (size_t k = 1; k <= r; k++)
            sum = _mm_add_epi32(sum, k <= last ? sse_rgba_u32(s + k * step) : pn);
        for (size_t i = 0; i < n; i++) {
            sse_store_rgba(d + i * step, sse_mulhi_epu32(sum, inv));
            __m128i add_v = (i + r + 1 <= last) ? sse_rgba_u32(s + (i + r + 1) * step) : pn;
            __m128i sub_v = (i >= r) ? sse_rgba_u32(s + (i - r) * step) : p0;
            sum = _mm_sub_epi32(_mm_add_epi32(sum, add_v), sub_v);
        }
    }
}

static void gaussian_axis(uint8_t *d, const uint8_t *s, size_t lines, size_t n,
                          size_t pitch, size_t step, size_t r, const uint32_t *weights)
{
    for (size_t l = 0; l < lines; l++) {
        if (l) { s += pitch; d += pitch; }
        for (size_t i = 0; i < n; i++) {
            size_t start = i > r ? i - r : 0, end = r < n - i ? i + r + 1 : n;
            __m128i sum = _mm_set1_epi32(32768);
            for (size_t j = start; j < end; j++) {
                __m128i px = sse_rgba_u32(s + j * step);
                __m128i w = _mm_set1_epi32((int)weights[j + r - i]);
                __m128i p02 = _mm_mul_epu32(px, w);
                __m128i p13 = _mm_mul_epu32(_mm_srli_epi64(px, 32), w);
                __m128i prod = _mm_unpacklo_epi64(_mm_unpacklo_epi32(p02, p13),
                                                  _mm_unpackhi_epi32(p02, p13));
                sum = _mm_add_epi32(sum, prod);
            }
            sse_store_rgba(d + i * step, _mm_srli_epi32(sum, 16));
        }
    }
}

static inline void sse_load4_rgba(const uint8_t *p, __m128i *a, __m128i *b,
                                  __m128i *c, __m128i *d)
{
    __m128i z = _mm_setzero_si128();
    __m128i raw = _mm_loadu_si128((const __m128i *)p);
    __m128i lo = _mm_unpacklo_epi8(raw, z), hi = _mm_unpackhi_epi8(raw, z);
    *a = _mm_unpacklo_epi16(lo, z);
    *b = _mm_unpackhi_epi16(lo, z);
    *c = _mm_unpacklo_epi16(hi, z);
    *d = _mm_unpackhi_epi16(hi, z);
}

static inline void sse_store4_rgba_div(uint8_t *dst, __m128i s0, __m128i s1,
                                       __m128i s2, __m128i s3, __m128i inv)
{
    __m128i q0 = _mm_packs_epi32(sse_mulhi_epu32(s0, inv), sse_mulhi_epu32(s1, inv));
    __m128i q1 = _mm_packs_epi32(sse_mulhi_epu32(s2, inv), sse_mulhi_epu32(s3, inv));
    _mm_storeu_si128((__m128i *)dst, _mm_packus_epi16(q0, q1));
}

static void box_vert4(uint8_t *d, const uint8_t *s, size_t w, size_t h, size_t r)
{
    uint32_t inv_s = (uint32_t)((UINT64_C(0x100000000) + 2 * r) / (2 * r + 1));
    __m128i inv = _mm_set1_epi32((int)inv_s);
    size_t stride = w * 4;
    size_t x = 0;
    for (; x + 4 <= w; x += 4) {
        const uint8_t *sc = s + x * 4;
        uint8_t *dc = d + x * 4;
        __m128i s0 = _mm_set1_epi32((int)r), s1 = s0, s2 = s0, s3 = s0;
        for (size_t i = 0; i < r && i < h; i++) {
            __m128i a, b, c, e;
            sse_load4_rgba(sc + i * stride, &a, &b, &c, &e);
            s0 = _mm_add_epi32(s0, a); s1 = _mm_add_epi32(s1, b);
            s2 = _mm_add_epi32(s2, c); s3 = _mm_add_epi32(s3, e);
        }
        if (h > 2 * r) {
            size_t mid_e = h - r;
            for (size_t i = 0; i < r; i++) {
                __m128i a, b, c, e;
                sse_load4_rgba(sc + (i + r) * stride, &a, &b, &c, &e);
                s0 = _mm_add_epi32(s0, a); s1 = _mm_add_epi32(s1, b);
                s2 = _mm_add_epi32(s2, c); s3 = _mm_add_epi32(s3, e);
                sse_store4_rgba_div(dc + i * stride, s0, s1, s2, s3, inv);
            }
            for (size_t i = r; i < mid_e; i++) {
                __m128i a, b, c, e, u, v, p, q;
                sse_load4_rgba(sc + (i + r) * stride, &a, &b, &c, &e);
                s0 = _mm_add_epi32(s0, a); s1 = _mm_add_epi32(s1, b);
                s2 = _mm_add_epi32(s2, c); s3 = _mm_add_epi32(s3, e);
                sse_store4_rgba_div(dc + i * stride, s0, s1, s2, s3, inv);
                sse_load4_rgba(sc + (i - r) * stride, &u, &v, &p, &q);
                s0 = _mm_sub_epi32(s0, u); s1 = _mm_sub_epi32(s1, v);
                s2 = _mm_sub_epi32(s2, p); s3 = _mm_sub_epi32(s3, q);
            }
            for (size_t i = mid_e; i < h; i++) {
                sse_store4_rgba_div(dc + i * stride, s0, s1, s2, s3, inv);
                __m128i u, v, p, q;
                sse_load4_rgba(sc + (i - r) * stride, &u, &v, &p, &q);
                s0 = _mm_sub_epi32(s0, u); s1 = _mm_sub_epi32(s1, v);
                s2 = _mm_sub_epi32(s2, p); s3 = _mm_sub_epi32(s3, q);
            }
        } else {
            for (size_t i = 0; i < h; i++) {
                if (r < h - i) {
                    __m128i a, b, c, e;
                    sse_load4_rgba(sc + (i + r) * stride, &a, &b, &c, &e);
                    s0 = _mm_add_epi32(s0, a); s1 = _mm_add_epi32(s1, b);
                    s2 = _mm_add_epi32(s2, c); s3 = _mm_add_epi32(s3, e);
                }
                sse_store4_rgba_div(dc + i * stride, s0, s1, s2, s3, inv);
                if (i >= r) {
                    __m128i u, v, p, q;
                    sse_load4_rgba(sc + (i - r) * stride, &u, &v, &p, &q);
                    s0 = _mm_sub_epi32(s0, u); s1 = _mm_sub_epi32(s1, v);
                    s2 = _mm_sub_epi32(s2, p); s3 = _mm_sub_epi32(s3, q);
                }
            }
        }
    }
    if (x < w) box_axis(d + x * 4, s + x * 4, w - x, h, 4, stride, r);
}

static void box_vert_clamp4(uint8_t *d, const uint8_t *s, size_t w, size_t h, size_t r)
{
    uint32_t inv_s = (uint32_t)((UINT64_C(0x100000000) + 2 * r) / (2 * r + 1));
    __m128i inv = _mm_set1_epi32((int)inv_s);
    __m128i vr = _mm_set1_epi32((int)r), rp1 = _mm_set1_epi32((int)(r + 1));
    size_t stride = w * 4, last = h - 1;
    size_t x = 0;
    for (; x + 4 <= w; x += 4) {
        const uint8_t *sc = s + x * 4;
        uint8_t *dc = d + x * 4;
        __m128i p0a, p0b, p0c, p0d, pna, pnb, pnc, pnd;
        sse_load4_rgba(sc, &p0a, &p0b, &p0c, &p0d);
        sse_load4_rgba(sc + last * stride, &pna, &pnb, &pnc, &pnd);
        /* p0 lanes <= 255, rp1 <= 1025 -> product <= 261375: use mullo_epi16? Wait: 255*1025 > 65535, use mul_epu32. */
        __m128i m02, m13;
        m02 = _mm_mul_epu32(p0a, rp1); m13 = _mm_mul_epu32(_mm_srli_epi64(p0a, 32), rp1);
        __m128i s0 = _mm_add_epi32(vr, _mm_unpacklo_epi64(_mm_unpacklo_epi32(m02, m13), _mm_unpackhi_epi32(m02, m13)));
        m02 = _mm_mul_epu32(p0b, rp1); m13 = _mm_mul_epu32(_mm_srli_epi64(p0b, 32), rp1);
        __m128i s1 = _mm_add_epi32(vr, _mm_unpacklo_epi64(_mm_unpacklo_epi32(m02, m13), _mm_unpackhi_epi32(m02, m13)));
        m02 = _mm_mul_epu32(p0c, rp1); m13 = _mm_mul_epu32(_mm_srli_epi64(p0c, 32), rp1);
        __m128i s2 = _mm_add_epi32(vr, _mm_unpacklo_epi64(_mm_unpacklo_epi32(m02, m13), _mm_unpackhi_epi32(m02, m13)));
        m02 = _mm_mul_epu32(p0d, rp1); m13 = _mm_mul_epu32(_mm_srli_epi64(p0d, 32), rp1);
        __m128i s3 = _mm_add_epi32(vr, _mm_unpacklo_epi64(_mm_unpacklo_epi32(m02, m13), _mm_unpackhi_epi32(m02, m13)));
        for (size_t k = 1; k <= r; k++) {
            if (k <= last) {
                __m128i a, b, c, e;
                sse_load4_rgba(sc + k * stride, &a, &b, &c, &e);
                s0 = _mm_add_epi32(s0, a); s1 = _mm_add_epi32(s1, b);
                s2 = _mm_add_epi32(s2, c); s3 = _mm_add_epi32(s3, e);
            } else {
                s0 = _mm_add_epi32(s0, pna); s1 = _mm_add_epi32(s1, pnb);
                s2 = _mm_add_epi32(s2, pnc); s3 = _mm_add_epi32(s3, pnd);
            }
        }
        if (h > 2 * r + 1) {
            size_t mid_e = last - r;
            for (size_t i = 0; i < r; i++) {
                sse_store4_rgba_div(dc + i * stride, s0, s1, s2, s3, inv);
                __m128i a, b, c, e;
                sse_load4_rgba(sc + (i + r + 1) * stride, &a, &b, &c, &e);
                s0 = _mm_sub_epi32(_mm_add_epi32(s0, a), p0a);
                s1 = _mm_sub_epi32(_mm_add_epi32(s1, b), p0b);
                s2 = _mm_sub_epi32(_mm_add_epi32(s2, c), p0c);
                s3 = _mm_sub_epi32(_mm_add_epi32(s3, e), p0d);
            }
            for (size_t i = r; i < mid_e; i++) {
                sse_store4_rgba_div(dc + i * stride, s0, s1, s2, s3, inv);
                __m128i a, b, c, e, u, v, p, q;
                sse_load4_rgba(sc + (i + r + 1) * stride, &a, &b, &c, &e);
                sse_load4_rgba(sc + (i - r) * stride, &u, &v, &p, &q);
                s0 = _mm_sub_epi32(_mm_add_epi32(s0, a), u);
                s1 = _mm_sub_epi32(_mm_add_epi32(s1, b), v);
                s2 = _mm_sub_epi32(_mm_add_epi32(s2, c), p);
                s3 = _mm_sub_epi32(_mm_add_epi32(s3, e), q);
            }
            for (size_t i = mid_e; i < h; i++) {
                sse_store4_rgba_div(dc + i * stride, s0, s1, s2, s3, inv);
                __m128i u, v, p, q;
                sse_load4_rgba(sc + (i - r) * stride, &u, &v, &p, &q);
                s0 = _mm_sub_epi32(_mm_add_epi32(s0, pna), u);
                s1 = _mm_sub_epi32(_mm_add_epi32(s1, pnb), v);
                s2 = _mm_sub_epi32(_mm_add_epi32(s2, pnc), p);
                s3 = _mm_sub_epi32(_mm_add_epi32(s3, pnd), q);
            }
        } else {
            for (size_t i = 0; i < h; i++) {
                sse_store4_rgba_div(dc + i * stride, s0, s1, s2, s3, inv);
                __m128i a = pna, b = pnb, c = pnc, e = pnd;
                if (i + r + 1 <= last) sse_load4_rgba(sc + (i + r + 1) * stride, &a, &b, &c, &e);
                __m128i u = p0a, v = p0b, p = p0c, q = p0d;
                if (i >= r) sse_load4_rgba(sc + (i - r) * stride, &u, &v, &p, &q);
                s0 = _mm_sub_epi32(_mm_add_epi32(s0, a), u);
                s1 = _mm_sub_epi32(_mm_add_epi32(s1, b), v);
                s2 = _mm_sub_epi32(_mm_add_epi32(s2, c), p);
                s3 = _mm_sub_epi32(_mm_add_epi32(s3, e), q);
            }
        }
    }
    if (x < w) box_axis_clamp(d + x * 4, s + x * 4, w - x, h, 4, stride, r);
}

bool roman_filter(uint8_t *p, uint8_t *tmp, size_t w, size_t h,
                  size_t channels, size_t r, uint32_t *weights)
{
    if (channels != 4 || !r) return roman_scalar_filter(p, tmp, w, h, channels, r, weights);
    if (!p || !tmp || p == tmp || !w || !h || w > SIZE_MAX / 4 / h || r > 1024) return false;
    if (weights) {
        uint32_t left = 65536;
        for (size_t i = 0; i <= 2 * r; i++) {
            if (weights[i] > left) return false;
            left -= weights[i];
        }
        if (left) return false;
        gaussian_axis(tmp, p, h, w, w * 4, 4, r, weights);
        gaussian_axis(p, tmp, w, h, 4, w * 4, r, weights);
    } else {
        box_axis(tmp, p, h, w, w * 4, 4, r);
        box_vert4(p, tmp, w, h, r);
    }
    return true;
}

bool roman_filter_clamp(uint8_t *p, uint8_t *tmp, size_t w, size_t h, size_t channels, size_t r)
{
    if (channels != 4 || !r) return roman_scalar_filter_clamp(p, tmp, w, h, channels, r);
    if (!p || !tmp || p == tmp || !w || !h || w > SIZE_MAX / 4 / h || r > 1024) return false;
    box_axis_clamp(tmp, p, h, w, w * 4, 4, r);
    box_vert_clamp4(p, tmp, w, h, r);
    return true;
}

static inline __m128 sse_clamp_ps(__m128 v, __m128 lo, __m128 hi)
{
    return _mm_min_ps(_mm_max_ps(v, lo), hi);
}

void roman_matrix(uint32_t *pixels, size_t count, float *m)
{
    __m128 zero = _mm_setzero_ps(), max255 = _mm_set1_ps(255.0f), half = _mm_set1_ps(0.5f);
    __m128 vinv255 = _mm_set1_ps(1.0f / 255.0f);
    __m128 b0 = _mm_set1_ps(m[4] * 255.0f), b1 = _mm_set1_ps(m[9] * 255.0f);
    __m128 b2 = _mm_set1_ps(m[14] * 255.0f), b3 = _mm_set1_ps(m[19] * 255.0f);
    __m128 m0 = _mm_set1_ps(m[0]),  m1 = _mm_set1_ps(m[1]),  m2 = _mm_set1_ps(m[2]),  m3 = _mm_set1_ps(m[3]);
    __m128 m5 = _mm_set1_ps(m[5]),  m6 = _mm_set1_ps(m[6]),  m7 = _mm_set1_ps(m[7]),  m8 = _mm_set1_ps(m[8]);
    __m128 m10 = _mm_set1_ps(m[10]), m11 = _mm_set1_ps(m[11]), m12 = _mm_set1_ps(m[12]), m13 = _mm_set1_ps(m[13]);
    __m128 m15 = _mm_set1_ps(m[15]), m16 = _mm_set1_ps(m[16]), m17 = _mm_set1_ps(m[17]), m18 = _mm_set1_ps(m[18]);
    __m128i izero = _mm_setzero_si128();
    size_t i = 0;
    for (; i + 4 <= count; i += 4) {
        __m128i pv = _mm_loadu_si128((const __m128i *)(pixels + i));
        __m128i p01 = _mm_unpacklo_epi8(pv, izero);
        __m128i p23 = _mm_unpackhi_epi8(pv, izero);
        __m128 c0 = _mm_cvtepi32_ps(_mm_unpacklo_epi16(p01, izero)); /* [b0,g0,r0,a0] */
        __m128 c1 = _mm_cvtepi32_ps(_mm_unpackhi_epi16(p01, izero));
        __m128 c2 = _mm_cvtepi32_ps(_mm_unpacklo_epi16(p23, izero));
        __m128 c3 = _mm_cvtepi32_ps(_mm_unpackhi_epi16(p23, izero));
        _MM_TRANSPOSE4_PS(c0, c1, c2, c3); /* c0=B, c1=G, c2=R, c3=A */
        __m128 bf = c0, gf = c1, rf = c2, af = c3;
        if (_mm_movemask_ps(_mm_cmpeq_ps(af, max255)) != 0xF) {
            __m128 nz = _mm_cmpgt_ps(af, zero);
            __m128 f = _mm_and_ps(nz, _mm_div_ps(max255, _mm_max_ps(af, _mm_set1_ps(1.0f))));
            rf = _mm_mul_ps(rf, f);
            gf = _mm_mul_ps(gf, f);
            bf = _mm_mul_ps(bf, f);
        }
        __m128 oa = _mm_add_ps(_mm_add_ps(_mm_mul_ps(rf, m15), _mm_mul_ps(gf, m16)),
                               _mm_add_ps(_mm_mul_ps(bf, m17), _mm_add_ps(_mm_mul_ps(af, m18), b3)));
        oa = sse_clamp_ps(oa, zero, max255);
        __m128i ai = _mm_cvttps_epi32(_mm_add_ps(oa, half));
        __m128 cap = _mm_cvtepi32_ps(ai);
        __m128 k = _mm_mul_ps(cap, vinv255);
        __m128 nr = _mm_add_ps(_mm_add_ps(_mm_mul_ps(rf, m0), _mm_mul_ps(gf, m1)),
                               _mm_add_ps(_mm_mul_ps(bf, m2), _mm_add_ps(_mm_mul_ps(af, m3), b0)));
        __m128 ng = _mm_add_ps(_mm_add_ps(_mm_mul_ps(rf, m5), _mm_mul_ps(gf, m6)),
                               _mm_add_ps(_mm_mul_ps(bf, m7), _mm_add_ps(_mm_mul_ps(af, m8), b1)));
        __m128 nb = _mm_add_ps(_mm_add_ps(_mm_mul_ps(rf, m10), _mm_mul_ps(gf, m11)),
                               _mm_add_ps(_mm_mul_ps(bf, m12), _mm_add_ps(_mm_mul_ps(af, m13), b2)));
        __m128i ri = _mm_cvttps_epi32(_mm_add_ps(sse_clamp_ps(_mm_mul_ps(nr, k), zero, cap), half));
        __m128i gi = _mm_cvttps_epi32(_mm_add_ps(sse_clamp_ps(_mm_mul_ps(ng, k), zero, cap), half));
        __m128i bi = _mm_cvttps_epi32(_mm_add_ps(sse_clamp_ps(_mm_mul_ps(nb, k), zero, cap), half));
        __m128i out = _mm_or_si128(_mm_or_si128(bi, _mm_slli_epi32(gi, 8)),
                                   _mm_or_si128(_mm_slli_epi32(ri, 16), _mm_slli_epi32(ai, 24)));
        _mm_storeu_si128((__m128i *)(pixels + i), out);
    }
    if (i < count) roman_scalar_matrix(pixels + i, count - i, m);
}

void roman_argb_to_rgb565(uint16_t *dst, const uint32_t *src, int32_t count,
                          int32_t x, int32_t y, bool swap_bytes, bool dither)
{
    if (count < 8 || !dst || !src) {
        roman_scalar_argb_to_rgb565(dst, src, count, x, y, swap_bytes, dither);
        return;
    }
    __m128i mb = _mm_set1_epi32(0x1F), mg = _mm_set1_epi32(0x3F), mr = _mm_set1_epi32(0x1F);
    __m128i vdith = _mm_setzero_si128();
    if (dither) {
        static const uint8_t bayer[4][4] = {
            {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}
        };
        const uint8_t *brow = bayer[y & 3];
        uint32_t d[4];
        for (int k = 0; k < 4; k++) {
            uint32_t t = brow[(x + k) & 3];
            uint32_t d5 = t >> 1, d6 = t >> 2;
            d[k] = (d5 << 16) | (d6 << 8) | d5;
        }
        vdith = _mm_loadu_si128((const __m128i *)d);
    }
    int32_t i = 0;
    for (; i + 8 <= count; i += 8) {
        __m128i p0 = _mm_loadu_si128((const __m128i *)(src + i));
        __m128i p1 = _mm_loadu_si128((const __m128i *)(src + i + 4));
        if (dither) {
            p0 = _mm_adds_epu8(p0, vdith);
            p1 = _mm_adds_epu8(p1, vdith);
        }
        __m128i b0 = _mm_and_si128(_mm_srli_epi32(p0, 3), mb);
        __m128i g0 = _mm_slli_epi32(_mm_and_si128(_mm_srli_epi32(p0, 10), mg), 5);
        __m128i r0 = _mm_slli_epi32(_mm_and_si128(_mm_srli_epi32(p0, 19), mr), 11);
        __m128i v0 = _mm_or_si128(_mm_or_si128(r0, g0), b0);
        __m128i b1 = _mm_and_si128(_mm_srli_epi32(p1, 3), mb);
        __m128i g1 = _mm_slli_epi32(_mm_and_si128(_mm_srli_epi32(p1, 10), mg), 5);
        __m128i r1 = _mm_slli_epi32(_mm_and_si128(_mm_srli_epi32(p1, 19), mr), 11);
        __m128i v1 = _mm_or_si128(_mm_or_si128(r1, g1), b1);
        v0 = _mm_srai_epi32(_mm_slli_epi32(v0, 16), 16);
        v1 = _mm_srai_epi32(_mm_slli_epi32(v1, 16), 16);
        __m128i out = _mm_packs_epi32(v0, v1);
        if (swap_bytes) {
#ifdef __SSSE3__
            const __m128i bswap = _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
            out = _mm_shuffle_epi8(out, bswap);
#else
            out = _mm_or_si128(_mm_slli_epi16(out, 8), _mm_srli_epi16(out, 8));
#endif
        }
        _mm_storeu_si128((__m128i *)(dst + i), out);
    }
    if (i < count) roman_scalar_argb_to_rgb565(dst + i, src + i, count - i, x + i, y, swap_bytes, dither);
}

static inline __m128i sse_bgra_to_rgba(__m128i p)
{
#ifdef __SSSE3__
    const __m128i shuf = _mm_setr_epi8(2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13, 12, 15);
    return _mm_shuffle_epi8(p, shuf);
#else
    __m128i ag = _mm_and_si128(p, _mm_set1_epi32((int)0xff00ff00u));
    __m128i r = _mm_and_si128(_mm_srli_epi32(p, 16), _mm_set1_epi32(0x000000ff));
    __m128i b = _mm_slli_epi32(_mm_and_si128(p, _mm_set1_epi32(0x000000ff)), 16);
    return _mm_or_si128(ag, _mm_or_si128(r, b));
#endif
}

void roman_rgb565_to_argb(uint32_t *dst, const uint16_t *src, int32_t count, bool swap_bytes)
{
    if (count < 8 || !dst || !src) {
        roman_scalar_rgb565_to_argb(dst, src, count, swap_bytes);
        return;
    }
    __m128i zero = _mm_setzero_si128();
    __m128i m5 = _mm_set1_epi32(31), m6 = _mm_set1_epi32(63);
    __m128i alpha = _mm_set1_epi32((int)0xff000000u);
    int32_t i = 0;
    for (; i + 8 <= count; i += 8) {
        __m128i v = _mm_loadu_si128((const __m128i *)(src + i));
        if (swap_bytes) {
#ifdef __SSSE3__
            const __m128i bswap = _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
            v = _mm_shuffle_epi8(v, bswap);
#else
            v = _mm_or_si128(_mm_slli_epi16(v, 8), _mm_srli_epi16(v, 8));
#endif
        }
        __m128i v0 = _mm_unpacklo_epi16(v, zero);
        __m128i v1 = _mm_unpackhi_epi16(v, zero);
        __m128i r5 = _mm_srli_epi32(v0, 11);
        __m128i g6 = _mm_and_si128(_mm_srli_epi32(v0, 5), m6);
        __m128i b5 = _mm_and_si128(v0, m5);
        __m128i r = _mm_slli_epi32(_mm_or_si128(_mm_slli_epi32(r5, 3), _mm_srli_epi32(r5, 2)), 16);
        __m128i g = _mm_slli_epi32(_mm_or_si128(_mm_slli_epi32(g6, 2), _mm_srli_epi32(g6, 4)), 8);
        __m128i b = _mm_or_si128(_mm_slli_epi32(b5, 3), _mm_srli_epi32(b5, 2));
        _mm_storeu_si128((__m128i *)(dst + i), _mm_or_si128(_mm_or_si128(alpha, r), _mm_or_si128(g, b)));

        r5 = _mm_srli_epi32(v1, 11);
        g6 = _mm_and_si128(_mm_srli_epi32(v1, 5), m6);
        b5 = _mm_and_si128(v1, m5);
        r = _mm_slli_epi32(_mm_or_si128(_mm_slli_epi32(r5, 3), _mm_srli_epi32(r5, 2)), 16);
        g = _mm_slli_epi32(_mm_or_si128(_mm_slli_epi32(g6, 2), _mm_srli_epi32(g6, 4)), 8);
        b = _mm_or_si128(_mm_slli_epi32(b5, 3), _mm_srli_epi32(b5, 2));
        _mm_storeu_si128((__m128i *)(dst + i + 4), _mm_or_si128(_mm_or_si128(alpha, r), _mm_or_si128(g, b)));
    }
    if (i < count) roman_scalar_rgb565_to_argb(dst + i, src + i, count - i, swap_bytes);
}

void roman_argb_to_rgba8888(uint8_t *dst, const uint32_t *src, int32_t count, bool unpremultiply)
{
    if (count < 4 || !dst || !src) {
        roman_scalar_argb_to_rgba8888(dst, src, count, unpremultiply);
        return;
    }
    int32_t i = 0;
    if (!unpremultiply) {
        for (; i + 4 <= count; i += 4) {
            __m128i p = _mm_loadu_si128((const __m128i *)(src + i));
            _mm_storeu_si128((__m128i *)(dst + (size_t)i * 4), sse_bgra_to_rgba(p));
        }
    } else {
        __m128i all_ff = _mm_set1_epi8((char)-1);
        __m128i zero = _mm_setzero_si128();
        for (; i + 4 <= count; i += 4) {
            __m128i p = _mm_loadu_si128((const __m128i *)(src + i));
            if ((_mm_movemask_epi8(_mm_cmpeq_epi8(p, all_ff)) & 0x8888) == 0x8888) {
                _mm_storeu_si128((__m128i *)(dst + (size_t)i * 4), sse_bgra_to_rgba(p));
            } else if ((_mm_movemask_epi8(_mm_cmpeq_epi8(p, zero)) & 0x8888) == 0x8888) {
                _mm_storeu_si128((__m128i *)(dst + (size_t)i * 4), zero);
            } else {
                roman_scalar_argb_to_rgba8888(dst + (size_t)i * 4, src + i, 4, true);
            }
        }
    }
    if (i < count) roman_scalar_argb_to_rgba8888(dst + (size_t)i * 4, src + i, count - i, unpremultiply);
}

void roman_over_row(uint32_t *dst, const uint32_t *src, int32_t count, uint32_t opacity)
{
    if (!opacity || count <= 0) return;
    int32_t x = 0;
    if (opacity == 255u && count >= 4) {
        __m128i zero = _mm_setzero_si128();
        __m128i all_ff = _mm_set1_epi8((char)-1);
        for (; x <= count - 4; x += 4) {
            __m128i sv = _mm_loadu_si128((const __m128i *)(src + x));
            if ((_mm_movemask_epi8(_mm_cmpeq_epi8(sv, all_ff)) & 0x8888) == 0x8888) {
                _mm_storeu_si128((__m128i *)(dst + x), sv);
                continue;
            }
            if (_mm_movemask_epi8(_mm_cmpeq_epi8(sv, zero)) == 0xffff) continue;
            __m128i dv = _mm_loadu_si128((const __m128i *)(dst + x));
            __m128i slo = _mm_unpacklo_epi8(sv, zero), shi = _mm_unpackhi_epi8(sv, zero);
            __m128i dlo = _mm_unpacklo_epi8(dv, zero), dhi = _mm_unpackhi_epi8(dv, zero);
            __m128i ilo = sse_inv16(sse_splat_alpha16(slo));
            __m128i ihi = sse_inv16(sse_splat_alpha16(shi));
            __m128i rlo = _mm_add_epi16(slo, sse_scale16(dlo, ilo));
            __m128i rhi = _mm_add_epi16(shi, sse_scale16(dhi, ihi));
            _mm_storeu_si128((__m128i *)(dst + x), _mm_packus_epi16(rlo, rhi));
        }
    } else if (count >= 4) {
        x = blend_over8(dst, src, NULL, count, (uint8_t)opacity);
    }
    if (x < count) roman_scalar_over_row(dst + x, src + x, count - x, opacity);
}

void roman_tint_row(uint32_t *dst, int32_t count, uint8_t *mask, size_t stride,
                    uint32_t fx, uint32_t fy, bool inverse, bool behind, uint32_t argb)
{
    if (count < 4 || !dst || !mask) {
        roman_scalar_tint_row(dst, count, mask, stride, fx, fy, inverse, behind, argb);
        return;
    }
    uint32_t ink = roman_premultiply(argb);
    __m128i zero = _mm_setzero_si128();
    __m128i ink16 = _mm_unpacklo_epi8(_mm_set1_epi32((int)ink), zero);
    bool interp = (fx != 0u || fy != 0u);
    size_t dx = fx ? 1 : 0, dy = fy ? stride : 0;
    __m128i vfx = _mm_set1_epi16((short)fx), vifx = _mm_set1_epi16((short)(128u - fx));
    __m128i vfy = _mm_set1_epi32((int)fy), vify = _mm_set1_epi32((int)(128u - fy));
    __m128i all_ff = _mm_set1_epi8((char)-1);
    int32_t i = 0;
    for (; i <= count - 4; i += 4) {
        __m128i dv = zero;
        if (behind) {
            dv = _mm_loadu_si128((const __m128i *)(dst + i));
            if ((_mm_movemask_epi8(_mm_cmpeq_epi8(dv, all_ff)) & 0x8888) == 0x8888) continue;
        }
        __m128i mv;
        if (!interp) {
            uint32_t m32;
            __builtin_memcpy(&m32, mask + i, 4);
            if (behind && !inverse && m32 == 0u) continue;
            mv = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)m32), zero); /* [m0,m1,m2,m3,0,0,0,0] */
        } else {
            uint32_t b00, b01, b10, b11;
            __builtin_memcpy(&b00, mask + i, 4);
            __builtin_memcpy(&b01, mask + i + dx, 4);
            __builtin_memcpy(&b10, mask + i + dy, 4);
            __builtin_memcpy(&b11, mask + i + dy + dx, 4);
            __m128i m00 = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)b00), zero);
            __m128i m01 = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)b01), zero);
            __m128i m10 = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)b10), zero);
            __m128i m11 = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)b11), zero);
            __m128i top = _mm_unpacklo_epi16(_mm_add_epi16(_mm_mullo_epi16(m00, vifx), _mm_mullo_epi16(m01, vfx)), zero);
            __m128i bot = _mm_unpacklo_epi16(_mm_add_epi16(_mm_mullo_epi16(m10, vifx), _mm_mullo_epi16(m11, vfx)), zero);
            __m128i p02 = _mm_srli_epi64(_mm_add_epi64(_mm_mul_epu32(top, vify), _mm_mul_epu32(bot, vfy)), 14);
            __m128i p13 = _mm_srli_epi64(_mm_add_epi64(_mm_mul_epu32(_mm_srli_epi64(top, 32), vify),
                                                       _mm_mul_epu32(_mm_srli_epi64(bot, 32), vfy)), 14);
            __m128i m32 = _mm_unpacklo_epi64(_mm_unpacklo_epi32(p02, p13), _mm_unpackhi_epi32(p02, p13));
            mv = _mm_packs_epi32(m32, zero);
        }
        if (inverse) mv = sse_inv16(mv);
        __m128i mlo = _mm_unpacklo_epi16(mv, mv);
        mlo = _mm_unpacklo_epi32(mlo, mlo);
        __m128i mhi = _mm_unpacklo_epi16(_mm_srli_epi64(mv, 32), _mm_srli_epi64(mv, 32));
        mhi = _mm_unpacklo_epi32(mhi, mhi);
        __m128i slo = sse_scale16(ink16, mlo);
        __m128i shi = sse_scale16(ink16, mhi);
        if (!behind) {
            _mm_storeu_si128((__m128i *)(dst + i), _mm_packus_epi16(slo, shi));
        } else {
            __m128i dlo = _mm_unpacklo_epi8(dv, zero), dhi = _mm_unpackhi_epi8(dv, zero);
            __m128i ilo = sse_inv16(sse_splat_alpha16(dlo));
            __m128i ihi = sse_inv16(sse_splat_alpha16(dhi));
            __m128i rlo = _mm_add_epi16(dlo, sse_scale16(slo, ilo));
            __m128i rhi = _mm_add_epi16(dhi, sse_scale16(shi, ihi));
            _mm_storeu_si128((__m128i *)(dst + i), _mm_packus_epi16(rlo, rhi));
        }
    }
    if (i < count) roman_scalar_tint_row(dst + i, count - i, mask + i, stride, fx, fy, inverse, behind, argb);
}

static void sse2_sample_radial_d2_row(uint32_t *row, const uint32_t *d2_lut,
                                      float u0, float du, float v0, float dv,
                                      float r0_sq, float inv_dr2, int32_t count)
{
    float sc = 1024.0f * inv_dr2;
    float bs = 0.5f - r0_sq * sc;
    __m128 vscale = _mm_set1_ps(sc), vbias = _mm_set1_ps(bs);
    __m128 vhalf = _mm_set1_ps(0.5f), vmax = _mm_set1_ps(1024.5f);
    __m128 vu = _mm_setr_ps(u0, u0 + du, u0 + 2 * du, u0 + 3 * du), vdu4 = _mm_set1_ps(4.0f * du);
    __m128 vv = _mm_setr_ps(v0, v0 + dv, v0 + 2 * dv, v0 + 3 * dv), vdv4 = _mm_set1_ps(4.0f * dv);
    int32_t i = 0;
    for (; i + 4 <= count; i += 4) {
        __m128 d2 = _mm_add_ps(_mm_mul_ps(vu, vu), _mm_mul_ps(vv, vv));
        __m128 t = _mm_min_ps(_mm_max_ps(_mm_add_ps(_mm_mul_ps(d2, vscale), vbias), vhalf), vmax);
        __m128i idx = _mm_cvttps_epi32(t);
        row[i  ] = d2_lut[_mm_cvtsi128_si32(idx)];
        row[i+1] = d2_lut[_mm_cvtsi128_si32(_mm_srli_si128(idx, 4))];
        row[i+2] = d2_lut[_mm_cvtsi128_si32(_mm_srli_si128(idx, 8))];
        row[i+3] = d2_lut[_mm_cvtsi128_si32(_mm_srli_si128(idx, 12))];
        vu = _mm_add_ps(vu, vdu4);
        vv = _mm_add_ps(vv, vdv4);
    }
    for (; i < count; i++) {
        float u = u0 + du * (float)i, v = v0 + dv * (float)i;
        float t = (u * u + v * v) * sc + bs;
        int32_t idx = t <= 0.5f ? 0 : (t >= 1024.5f ? 1024 : (int32_t)t);
        row[i] = d2_lut[idx];
    }
}

static void sse2_over_radial_d2_row(uint32_t *dst, const uint32_t *d2_lut,
                                    float u0, float du, float v0, float dv,
                                    float r0_sq, float inv_dr2, int32_t count)
{
    uint32_t buf[256];
    int32_t pos = 0;
    while (pos < count) {
        int32_t n = count - pos;
        if (n > 256) n = 256;
        sse2_sample_radial_d2_row(buf, d2_lut, u0 + du * (float)pos, du,
                                  v0 + dv * (float)pos, dv, r0_sq, inv_dr2, n);
        roman_over_row(dst + pos, buf, n, 255u);
        pos += n;
    }
}

void roman_sample_strip_ramp(const RomanInk *ink, uint32_t *ramp, uint32_t *row,
                             int32_t x, int32_t y, int32_t count)
{
    if (count <= 0) return;
    if (ink->texture.width > 0 || ink->stop_count == 0 || ink->conic || ink->dither) {
        roman_scalar_sample_strip_ramp(ink, ramp, row, x, y, count);
        return;
    }
    if (ink->radial && ramp && ink->spread == 0 && count >= 4) {
        float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
        float u0 = ink->a * fx + ink->c * fy + ink->e - ink->fx;
        float v0 = ink->b * fx + ink->d * fy + ink->f - ink->fy;
        float du = ink->a, dv = ink->b;
        __m128 vzero = _mm_setzero_ps(), vone = _mm_set1_ps(1.0f);
        __m128 v512 = _mm_set1_ps(512.0f), vhalf = _mm_set1_ps(0.5f);
        __m128 vu = _mm_setr_ps(u0, u0 + du, u0 + 2 * du, u0 + 3 * du), vdu4 = _mm_set1_ps(4.0f * du);
        __m128 vv = _mm_setr_ps(v0, v0 + dv, v0 + 2 * dv, v0 + 3 * dv), vdv4 = _mm_set1_ps(4.0f * dv);
        if (ink->fx == 0.0f && ink->fy == 0.0f && ink->fr >= 0.0f && ink->fr < 1.0f) {
            int32_t i = 0;
            __m128 vu2 = _mm_add_ps(vu, vdu4), vv2 = _mm_add_ps(vv, vdv4);
            __m128 vdu8 = _mm_set1_ps(8.0f * du), vdv8 = _mm_set1_ps(8.0f * dv);
            if (ink->fr == 0.0f) {
                for (; i + 8 <= count; i += 8) {
                    __m128 d2a = _mm_add_ps(_mm_mul_ps(vu, vu), _mm_mul_ps(vv, vv));
                    __m128 d2b = _mm_add_ps(_mm_mul_ps(vu2, vu2), _mm_mul_ps(vv2, vv2));
                    __m128 ra = _mm_sqrt_ps(_mm_min_ps(d2a, vone));
                    __m128 rb = _mm_sqrt_ps(_mm_min_ps(d2b, vone));
                    __m128i ia = _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(ra, v512), vhalf));
                    __m128i ib = _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(rb, v512), vhalf));
                    row[i  ] = ramp[_mm_cvtsi128_si32(ia)];
                    row[i+1] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ia, 4))];
                    row[i+2] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ia, 8))];
                    row[i+3] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ia, 12))];
                    row[i+4] = ramp[_mm_cvtsi128_si32(ib)];
                    row[i+5] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ib, 4))];
                    row[i+6] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ib, 8))];
                    row[i+7] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ib, 12))];
                    vu = _mm_add_ps(vu, vdu8); vv = _mm_add_ps(vv, vdv8);
                    vu2 = _mm_add_ps(vu2, vdu8); vv2 = _mm_add_ps(vv2, vdv8);
                }
                for (; i + 4 <= count; i += 4) {
                    __m128 d2 = _mm_add_ps(_mm_mul_ps(vu, vu), _mm_mul_ps(vv, vv));
                    __m128 r = _mm_sqrt_ps(_mm_min_ps(d2, vone));
                    __m128i idx = _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(r, v512), vhalf));
                    row[i  ] = ramp[_mm_cvtsi128_si32(idx)];
                    row[i+1] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 4))];
                    row[i+2] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 8))];
                    row[i+3] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 12))];
                    vu = _mm_add_ps(vu, vdu4); vv = _mm_add_ps(vv, vdv4);
                }
            } else {
                float sc = 512.0f / (1.0f - ink->fr);
                __m128 vscale = _mm_set1_ps(sc), vbias = _mm_set1_ps(0.5f - ink->fr * sc), vmax512 = _mm_set1_ps(512.5f);
                for (; i + 8 <= count; i += 8) {
                    __m128 d2a = _mm_add_ps(_mm_mul_ps(vu, vu), _mm_mul_ps(vv, vv));
                    __m128 d2b = _mm_add_ps(_mm_mul_ps(vu2, vu2), _mm_mul_ps(vv2, vv2));
                    __m128 ra = _mm_sqrt_ps(_mm_min_ps(d2a, vone));
                    __m128 rb = _mm_sqrt_ps(_mm_min_ps(d2b, vone));
                    __m128 ta = _mm_min_ps(_mm_max_ps(_mm_add_ps(_mm_mul_ps(ra, vscale), vbias), vhalf), vmax512);
                    __m128 tb = _mm_min_ps(_mm_max_ps(_mm_add_ps(_mm_mul_ps(rb, vscale), vbias), vhalf), vmax512);
                    __m128i ia = _mm_cvttps_epi32(ta), ib = _mm_cvttps_epi32(tb);
                    row[i  ] = ramp[_mm_cvtsi128_si32(ia)];
                    row[i+1] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ia, 4))];
                    row[i+2] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ia, 8))];
                    row[i+3] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ia, 12))];
                    row[i+4] = ramp[_mm_cvtsi128_si32(ib)];
                    row[i+5] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ib, 4))];
                    row[i+6] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ib, 8))];
                    row[i+7] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(ib, 12))];
                    vu = _mm_add_ps(vu, vdu8); vv = _mm_add_ps(vv, vdv8);
                    vu2 = _mm_add_ps(vu2, vdu8); vv2 = _mm_add_ps(vv2, vdv8);
                }
                for (; i + 4 <= count; i += 4) {
                    __m128 d2 = _mm_add_ps(_mm_mul_ps(vu, vu), _mm_mul_ps(vv, vv));
                    __m128 r = _mm_sqrt_ps(_mm_min_ps(d2, vone));
                    __m128 t = _mm_min_ps(_mm_max_ps(_mm_add_ps(_mm_mul_ps(r, vscale), vbias), vhalf), vmax512);
                    __m128i idx = _mm_cvttps_epi32(t);
                    row[i  ] = ramp[_mm_cvtsi128_si32(idx)];
                    row[i+1] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 4))];
                    row[i+2] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 8))];
                    row[i+3] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 12))];
                    vu = _mm_add_ps(vu, vdu4); vv = _mm_add_ps(vv, vdv4);
                }
            }
            if (i < count) roman_scalar_sample_strip_ramp(ink, ramp, row + i, x + i, y, count - i);
            return;
        }
        float dr = 1.0f - ink->fr;
        float a = ink->fx * ink->fx + ink->fy * ink->fy - dr * dr;
        if (ink->fr >= 0.0f && ink->fr < 1.0f && a < -0.00001f) {
            float inv_a = 1.0f / a, fr2 = ink->fr * ink->fr;
            float b0 = u0 * ink->fx + v0 * ink->fy - ink->fr * dr;
            float db = du * ink->fx + dv * ink->fy;
            __m128 vb = _mm_setr_ps(b0, b0 + db, b0 + 2 * db, b0 + 3 * db), vdb4 = _mm_set1_ps(4.0f * db);
            __m128 va = _mm_set1_ps(a), vinva = _mm_set1_ps(inv_a), vfr2 = _mm_set1_ps(fr2);
            int32_t i = 0;
            for (; i + 4 <= count; i += 4) {
                __m128 vc = _mm_sub_ps(_mm_add_ps(_mm_mul_ps(vu, vu), _mm_mul_ps(vv, vv)), vfr2);
                __m128 vdet = _mm_max_ps(_mm_sub_ps(_mm_mul_ps(vb, vb), _mm_mul_ps(va, vc)), vzero);
                __m128 vt = _mm_mul_ps(_mm_sub_ps(vzero, _mm_add_ps(vb, _mm_sqrt_ps(vdet))), vinva);
                vt = _mm_min_ps(_mm_max_ps(vt, vzero), vone);
                __m128i idx = _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(vt, v512), vhalf));
                row[i  ] = ramp[_mm_cvtsi128_si32(idx)];
                row[i+1] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 4))];
                row[i+2] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 8))];
                row[i+3] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 12))];
                vu = _mm_add_ps(vu, vdu4);
                vv = _mm_add_ps(vv, vdv4);
                vb = _mm_add_ps(vb, vdb4);
            }
            if (i < count) roman_scalar_sample_strip_ramp(ink, ramp, row + i, x + i, y, count - i);
            return;
        }
    }
    if (!ink->radial && ink->spread == 0 && ramp && count >= 4) {
        float t0 = ink->a * ((float)x + 0.5f) + ink->c * ((float)y + 0.5f) + ink->e;
        float dt = ink->a;
        if (dt == 0.0f) {
            float tc = t0 < 0.0f ? 0.0f : (t0 > 1.0f ? 1.0f : t0);
            uint32_t col = ramp[(int32_t)(tc * 512.0f + 0.5f)];
            __m128i vc = _mm_set1_epi32((int)col);
            int32_t i = 0;
            for (; i + 4 <= count; i += 4) _mm_storeu_si128((__m128i *)(row + i), vc);
            for (; i < count; i++) row[i] = col;
            return;
        }
        float s0 = t0 * 512.0f + 0.5f, ds = dt * 512.0f;
        __m128 vs = _mm_setr_ps(s0, s0 + ds, s0 + 2 * ds, s0 + 3 * ds), vds4 = _mm_set1_ps(4.0f * ds);
        __m128 vhalf = _mm_set1_ps(0.5f), vmax512 = _mm_set1_ps(512.5f);
        int32_t i = 0;
        for (; i + 4 <= count; i += 4) {
            __m128i idx = _mm_cvttps_epi32(_mm_min_ps(_mm_max_ps(vs, vhalf), vmax512));
            row[i  ] = ramp[_mm_cvtsi128_si32(idx)];
            row[i+1] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 4))];
            row[i+2] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 8))];
            row[i+3] = ramp[_mm_cvtsi128_si32(_mm_srli_si128(idx, 12))];
            vs = _mm_add_ps(vs, vds4);
        }
        if (i < count) roman_scalar_sample_strip_ramp(ink, ramp, row + i, x + i, y, count - i);
        return;
    }
    if (!ink->radial && !ramp && ink->spread == 0 && ink->stop_count == 2 &&
        ink->stops[0].offset == 0.0f && ink->stops[1].offset == 1.0f && count >= 4) {
        uint32_t ca = ink->stops[0].color, cb = ink->stops[1].color;
        if ((ca >> 24) == 255u && (cb >> 24) == 255u) {
            float t0 = ink->a * ((float)x + 0.5f) + ink->c * ((float)y + 0.5f) + ink->e;
            float dt = ink->a;
            if (dt >= -1.0f && dt <= 1.0f && count <= 256 &&
                t0 >= -64.0f && t0 <= 64.0f && t0 + dt * (float)count >= -64.0f && t0 + dt * (float)count <= 64.0f) {
                int32_t tq = (int32_t)(t0 * 16777216.0f + (t0 >= 0.0f ? 0.5f : -0.5f));
                int32_t dtq = (int32_t)(dt * 16777216.0f + (dt >= 0.0f ? 0.5f : -0.5f));
                int32_t i = 0;
                if (dtq > 0) { while (i < count && tq <= 0) { row[i] = ca; tq += dtq; i++; } }
                else if (dtq < 0) { while (i < count && tq >= 16777216) { row[i] = cb; tq += dtq; i++; } }
                int32_t mid_end = i;
                if (dtq > 0 && i < count && tq < 16777216) {
                    int32_t steps = (16777215 - tq) / dtq + 1;
                    mid_end = i + steps < count ? i + steps : count;
                } else if (dtq < 0 && i < count && tq > 0) {
                    int32_t steps = (tq - 1) / (-dtq) + 1;
                    mid_end = i + steps < count ? i + steps : count;
                } else if (dtq == 0 && tq > 0 && tq < 16777216) {
                    mid_end = count;
                }
                if (i < mid_end) {
                    int32_t r0 = (int32_t)((ca >> 16) & 255u), g0 = (int32_t)((ca >> 8) & 255u), b0 = (int32_t)(ca & 255u);
                    int32_t dr = (int32_t)((cb >> 16) & 255u) - r0, dg = (int32_t)((cb >> 8) & 255u) - g0, db = (int32_t)(cb & 255u) - b0;
                    float t_start = t0 + dt * (float)i;
                    float dr_f = (float)dr * dt * 1048576.0f, dg_f = (float)dg * dt * 1048576.0f, db_f = (float)db * dt * 1048576.0f;
                    int32_t drq = (int32_t)(dr_f + (dr_f >= 0.0f ? 0.5f : -0.5f));
                    int32_t dgq = (int32_t)(dg_f + (dg_f >= 0.0f ? 0.5f : -0.5f));
                    int32_t dbq = (int32_t)(db_f + (db_f >= 0.0f ? 0.5f : -0.5f));
                    float dr0_f = (float)dr * t_start * 1048576.0f, dg0_f = (float)dg * t_start * 1048576.0f, db0_f = (float)db * t_start * 1048576.0f;
                    int32_t rq = (r0 << 20) + 524288 + (int32_t)(dr0_f + (dr0_f >= 0.0f ? 0.5f : -0.5f));
                    int32_t gq = (g0 << 20) + 524288 + (int32_t)(dg0_f + (dg0_f >= 0.0f ? 0.5f : -0.5f));
                    int32_t bq = (b0 << 20) + 524288 + (int32_t)(db0_f + (db0_f >= 0.0f ? 0.5f : -0.5f));
                    __m128i vr = _mm_setr_epi32(rq, rq + drq, rq + 2 * drq, rq + 3 * drq), vdr4 = _mm_set1_epi32(4 * drq);
                    __m128i vg = _mm_setr_epi32(gq, gq + dgq, gq + 2 * dgq, gq + 3 * dgq), vdg4 = _mm_set1_epi32(4 * dgq);
                    __m128i vb = _mm_setr_epi32(bq, bq + dbq, bq + 2 * dbq, bq + 3 * dbq), vdb4 = _mm_set1_epi32(4 * dbq);
                    __m128i alpha = _mm_set1_epi32((int)0xff000000u);
                    for (; i + 4 <= mid_end; i += 4) {
                        __m128i rr = _mm_slli_epi32(_mm_srai_epi32(vr, 20), 16);
                        __m128i gg = _mm_slli_epi32(_mm_srai_epi32(vg, 20), 8);
                        __m128i bb = _mm_srai_epi32(vb, 20);
                        _mm_storeu_si128((__m128i *)(row + i), _mm_or_si128(_mm_or_si128(alpha, rr), _mm_or_si128(gg, bb)));
                        vr = _mm_add_epi32(vr, vdr4); vg = _mm_add_epi32(vg, vdg4); vb = _mm_add_epi32(vb, vdb4);
                    }
                    rq = _mm_cvtsi128_si32(vr); gq = _mm_cvtsi128_si32(vg); bq = _mm_cvtsi128_si32(vb);
                    for (; i < mid_end; i++) {
                        row[i] = 0xff000000u | ((uint32_t)(rq >> 20) << 16) | ((uint32_t)(gq >> 20) << 8) | (uint32_t)(bq >> 20);
                        rq += drq; gq += dgq; bq += dbq;
                    }
                }
                uint32_t tail_col = (dtq > 0 || (dtq == 0 && tq >= 16777216)) ? cb : ca;
                while (i < count) { row[i] = tail_col; i++; }
                return;
            }
        }
    }
    roman_scalar_sample_strip_ramp(ink, ramp, row, x, y, count);
}

static inline uint32_t sse_proj_blend(uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                                      uint32_t wa, uint32_t wb, uint32_t wc, uint32_t wd)
{
    uint32_t m = 0x00ff00ffu;
    uint32_t lo = (((a & m) * wa + (b & m) * wb + (c & m) * wc + (d & m) * wd + 0x00800080u) >> 8) & m;
    uint32_t hi = ((((a >> 8) & m) * wa + ((b >> 8) & m) * wb + ((c >> 8) & m) * wc + ((d >> 8) & m) * wd + 0x00800080u) >> 8) & m;
    return lo | (hi << 8);
}

void roman_project_row(uint32_t *row, int32_t count, uint32_t *source, int32_t width, int32_t height,
                       size_t pitch, double *inverse, int32_t x, int32_t y)
{
    if (count < 4 || !row || !source || !inverse) {
        roman_scalar_project_row(row, count, source, width, height, pitch, inverse, x, y);
        return;
    }
    double cy = (double)y + 0.5, cx0 = (double)x + 0.5;
    float un0 = (float)(inverse[0] * cx0 + inverse[1] * cy + inverse[2]);
    float vn0 = (float)(inverse[3] * cx0 + inverse[4] * cy + inverse[5]);
    float w0  = (float)(inverse[6] * cx0 + inverse[7] * cy + inverse[8]);
    float du = (float)inverse[0], dv = (float)inverse[3], dw = (float)inverse[6];
    float max_u = (float)width * 256.0f + 256.0f, max_v = (float)height * 256.0f + 256.0f;
    __m128 vfi = _mm_setr_ps(0.0f, 1.0f, 2.0f, 3.0f), vstep4 = _mm_set1_ps(4.0f);
    __m128 vun0 = _mm_set1_ps(un0), vdu = _mm_set1_ps(du);
    __m128 vvn0 = _mm_set1_ps(vn0), vdv = _mm_set1_ps(dv);
    __m128 vw0  = _mm_set1_ps(w0),  vdw = _mm_set1_ps(dw);
    __m128 v256 = _mm_set1_ps(256.0f), v128 = _mm_set1_ps(128.0f), vhalf = _mm_set1_ps(0.5f);
    __m128 vzero = _mm_setzero_ps(), vmaxu = _mm_set1_ps(max_u), vmaxv = _mm_set1_ps(max_v);
    int32_t i = 0;
    for (; i + 4 <= count; i += 4) {
        __m128 vun = _mm_add_ps(vun0, _mm_mul_ps(vfi, vdu));
        __m128 vvn = _mm_add_ps(vvn0, _mm_mul_ps(vfi, vdv));
        __m128 vw  = _mm_add_ps(vw0,  _mm_mul_ps(vfi, vdw));
        __m128 wpos = _mm_cmpgt_ps(vw, vzero);
        __m128 safe_w = _mm_or_ps(_mm_and_ps(wpos, vw), _mm_andnot_ps(wpos, v256));
        __m128 scale = _mm_div_ps(v256, safe_w);
        __m128 vu = _mm_add_ps(_mm_mul_ps(vun, scale), v128);
        __m128 vv = _mm_add_ps(_mm_mul_ps(vvn, scale), v128);
        __m128 ok = _mm_and_ps(wpos, _mm_and_ps(
            _mm_and_ps(_mm_cmpge_ps(vu, vzero), _mm_cmplt_ps(vu, vmaxu)),
            _mm_and_ps(_mm_cmpge_ps(vv, vzero), _mm_cmplt_ps(vv, vmaxv))));
        int mask = _mm_movemask_ps(ok);
        __m128i vix = _mm_cvttps_epi32(_mm_add_ps(vu, vhalf));
        __m128i viy = _mm_cvttps_epi32(_mm_add_ps(vv, vhalf));
        uint32_t ix_a[4] = {
            (uint32_t)_mm_cvtsi128_si32(vix),
            (uint32_t)_mm_cvtsi128_si32(_mm_srli_si128(vix, 4)),
            (uint32_t)_mm_cvtsi128_si32(_mm_srli_si128(vix, 8)),
            (uint32_t)_mm_cvtsi128_si32(_mm_srli_si128(vix, 12))
        };
        uint32_t iy_a[4] = {
            (uint32_t)_mm_cvtsi128_si32(viy),
            (uint32_t)_mm_cvtsi128_si32(_mm_srli_si128(viy, 4)),
            (uint32_t)_mm_cvtsi128_si32(_mm_srli_si128(viy, 8)),
            (uint32_t)_mm_cvtsi128_si32(_mm_srli_si128(viy, 12))
        };
        for (int k = 0; k < 4; k++) {
            if (!((mask >> k) & 1)) { row[i + k] = 0u; continue; }
            int32_t l = (int32_t)(ix_a[k] >> 8) - 1, t = (int32_t)(iy_a[k] >> 8) - 1;
            if (l >= width || t >= height) { row[i + k] = 0u; continue; }
            uint32_t fx = ix_a[k] & 255u, fy = iy_a[k] & 255u;
            uint32_t wa = ((256u - fx) * (256u - fy)) >> 8;
            uint32_t wb = (fx * (256u - fy)) >> 8;
            uint32_t wc = ((256u - fx) * fy) >> 8;
            uint32_t wd = 256u - wa - wb - wc;
            if (l >= 0 && l + 1 < width && t >= 0 && t + 1 < height) {
                size_t p = (size_t)t * pitch + (size_t)l;
                size_t q = p + pitch;
                row[i + k] = sse_proj_blend(source[p], source[p + 1], source[q], source[q + 1], wa, wb, wc, wd);
            } else {
                uint32_t a = 0, b = 0, c = 0, d = 0;
                if (t >= 0) {
                    size_t p = (size_t)t * pitch;
                    if (l >= 0) a = source[p + (size_t)l];
                    if (l + 1 < width) b = source[p + (size_t)(l + 1)];
                }
                if (t + 1 < height) {
                    size_t q = (size_t)(t + 1) * pitch;
                    if (l >= 0) c = source[q + (size_t)l];
                    if (l + 1 < width) d = source[q + (size_t)(l + 1)];
                }
                row[i + k] = sse_proj_blend(a, b, c, d, wa, wb, wc, wd);
            }
        }
        vfi = _mm_add_ps(vfi, vstep4);
    }
    if (i < count) roman_scalar_project_row(row + i, count - i, source, width, height, pitch, inverse, x + i, y);
}

static inline __m128i sse_bilerp1(const uint32_t *r0, const uint32_t *r1,
                                  uint16_t fx, __m128i v_fy, __m128i v_ify)
{
    __m128i zero = _mm_setzero_si128();
    __m128i a0 = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)r0), zero); /* [p0, p1] */
    __m128i a1 = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)r1), zero);
    __m128i v = _mm_add_epi16(_mm_mullo_epi16(a0, v_ify), _mm_mullo_epi16(a1, v_fy));
    __m128i lo = _mm_unpacklo_epi16(v, zero);
    __m128i hi = _mm_unpackhi_epi16(v, zero);
    __m128i vfx = _mm_set1_epi32((int)fx);
    __m128i v_ifx = _mm_set1_epi32((int)(128u - fx));
    /* lo, hi <= 255*128 = 32640; *128 <= 4177920: use mul_epu32 or shift */
    __m128i p02 = _mm_add_epi64(_mm_mul_epu32(lo, v_ifx), _mm_mul_epu32(hi, vfx));
    __m128i p13 = _mm_add_epi64(_mm_mul_epu32(_mm_srli_epi64(lo, 32), v_ifx),
                                _mm_mul_epu32(_mm_srli_epi64(hi, 32), vfx));
    __m128i r02 = _mm_srli_epi64(p02, 14);
    __m128i r13 = _mm_srli_epi64(p13, 14);
    __m128i r32 = _mm_unpacklo_epi64(_mm_unpacklo_epi32(r02, r13), _mm_unpackhi_epi32(r02, r13));
    return _mm_packs_epi32(r32, r32); /* low 64 bits = 4x u16 */
}

static inline __m128i sse_bilerp_h1(const uint32_t *r0, uint16_t fx)
{
    __m128i zero = _mm_setzero_si128();
    __m128i a0 = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)r0), zero);
    __m128i lo = a0;
    __m128i hi = _mm_srli_si128(a0, 8);
    __m128i res = _mm_add_epi16(_mm_mullo_epi16(lo, _mm_set1_epi16((short)(128u - fx))),
                                _mm_mullo_epi16(hi, _mm_set1_epi16((short)fx)));
    return _mm_srli_epi16(res, 7); /* low 64 bits = 4x u16 */
}

static void sse2_blend_scaled_row(uint32_t *dst, const uint32_t *src, int32_t sw, int32_t sh,
                                  size_t sstride, int32_t count, int64_t uq, int64_t duq, int64_t vq,
                                  uint8_t opacity)
{
    int64_t max_u = ((int64_t)(sw - 1)) << 24;
    int64_t max_v = ((int64_t)(sh - 1)) << 24;
    int64_t cv = vq < 0 ? 0 : (vq > max_v ? max_v : vq);
    size_t iy = (size_t)(cv >> 24);
    uint16_t fy = (uint16_t)((cv >> 17) & 127);
    const uint32_t *row0 = src + iy * sstride;
    const uint32_t *row1 = src + (fy ? iy + 1 : iy) * sstride;
    __m128i v_fy = _mm_set1_epi16((short)fy);
    __m128i v_ify = _mm_set1_epi16((short)(128u - fy));
    __m128i zero = _mm_setzero_si128();
    __m128i op16 = _mm_set1_epi16((short)opacity);
    int32_t i = 0;
    if (duq > 0) {
        while (i < count && uq < 0) {
            uint32_t p = fy ? roman_bilinear(row0[0], row0[0], row1[0], row1[0], 0, fy) : row0[0];
            if (opacity < 255u) p = roman_scale(p, opacity);
            if (p) {
                uint32_t inv = 255u - (p >> 24);
                dst[i] = inv ? p + roman_scale(dst[i], inv) : p;
            }
            i++;
            uq += duq;
        }
        int64_t limit = max_u - 3 * duq;
        while (i + 4 <= count && uq >= 0 && uq < limit) {
            size_t x0 = (size_t)(uq >> 24); uint16_t f0 = (uint16_t)((uq >> 17) & 127); uq += duq;
            size_t x1 = (size_t)(uq >> 24); uint16_t f1 = (uint16_t)((uq >> 17) & 127); uq += duq;
            size_t x2 = (size_t)(uq >> 24); uint16_t f2 = (uint16_t)((uq >> 17) & 127); uq += duq;
            size_t x3 = (size_t)(uq >> 24); uint16_t f3 = (uint16_t)((uq >> 17) & 127); uq += duq;
            __m128i p0 = fy ? sse_bilerp1(row0 + x0, row1 + x0, f0, v_fy, v_ify) : sse_bilerp_h1(row0 + x0, f0);
            __m128i p1 = fy ? sse_bilerp1(row0 + x1, row1 + x1, f1, v_fy, v_ify) : sse_bilerp_h1(row0 + x1, f1);
            __m128i p2 = fy ? sse_bilerp1(row0 + x2, row1 + x2, f2, v_fy, v_ify) : sse_bilerp_h1(row0 + x2, f2);
            __m128i p3 = fy ? sse_bilerp1(row0 + x3, row1 + x3, f3, v_fy, v_ify) : sse_bilerp_h1(row0 + x3, f3);
            __m128i slo = _mm_unpacklo_epi64(p0, p1);
            __m128i shi = _mm_unpacklo_epi64(p2, p3);
            if (opacity < 255u) {
                slo = sse_scale16(slo, op16);
                shi = sse_scale16(shi, op16);
            }
            __m128i ilo = sse_inv16(sse_splat_alpha16(slo));
            __m128i ihi = sse_inv16(sse_splat_alpha16(shi));
            __m128i dv = _mm_loadu_si128((const __m128i *)(dst + i));
            __m128i rlo = _mm_add_epi16(slo, sse_scale16(_mm_unpacklo_epi8(dv, zero), ilo));
            __m128i rhi = _mm_add_epi16(shi, sse_scale16(_mm_unpackhi_epi8(dv, zero), ihi));
            _mm_storeu_si128((__m128i *)(dst + i), _mm_packus_epi16(rlo, rhi));
            i += 4;
        }
    }
    for (; i < count; i++) {
        int64_t cu = uq < 0 ? 0 : (uq > max_u ? max_u : uq);
        size_t ix = (size_t)(cu >> 24);
        uint32_t fx = (uint32_t)((cu >> 17) & 127);
        size_t ix1 = fx ? ix + 1 : ix;
        uint32_t p = (fx || fy) ? roman_bilinear(row0[ix], row0[ix1], row1[ix], row1[ix1], fx, fy) : row0[ix];
        if (opacity < 255u) p = roman_scale(p, opacity);
        if (p) {
            uint32_t inv = 255u - (p >> 24);
            dst[i] = inv ? p + roman_scale(dst[i], inv) : p;
        }
        uq += duq;
    }
}
