// The VU operations of the translated microprograms' fast form (tools/kuon_vu1_gen.py): each VF register is a local
// __m128 the compiler keeps in the processor's registers, not a place in the context. Every operation gives the same
// bits as its form in kuon_vu1.h or bozo/ops_vu0.h (KUON_VU1_CHECK=1 runs both and compares: runtime/kuon_vu1.cpp).
#pragma once
#include "kuon_vu1.h"

#include <bit>
#include <smmintrin.h>

#define KUON_VU_INLINE inline __attribute__((always_inline))

namespace kuon::vu1::regs
{
    struct Vec
    {
        __m128 m = _mm_setzero_ps();
    };
    namespace exact = bozo::vu0;

    KUON_VU_INLINE __m128i bits(const Vec &v) { return _mm_castps_si128(v.m); }
    KUON_VU_INLINE Vec fromBits(__m128i b) { return Vec{_mm_castsi128_ps(b)}; }
    KUON_VU_INLINE Vec load(const exact::Vec &v) { return Vec{fastLoad(v)}; }
    KUON_VU_INLINE void store(exact::Vec &d, const Vec &v) { _mm_storeu_ps(reinterpret_cast<float *>(d.u), v.m); }
    KUON_VU_INLINE exact::Vec plain(const Vec &v)
    {
        exact::Vec out;
        store(out, v);
        return out;
    }
    template <int K>
    KUON_VU_INLINE uint32_t lane(const Vec &v)
    {
        return static_cast<uint32_t>(_mm_extract_epi32(bits(v), K));
    }

    // d with r's fields where dest has them (dest bit 3 = x = lane 0). dest is a constant at every call.
    KUON_VU_INLINE __m128 merge(__m128 d, __m128 r, uint32_t dest)
    {
        switch (dest & 15u)
        {
        case 0: return d;
        case 1: return _mm_blend_ps(d, r, 8);
        case 2: return _mm_blend_ps(d, r, 4);
        case 3: return _mm_blend_ps(d, r, 12);
        case 4: return _mm_blend_ps(d, r, 2);
        case 5: return _mm_blend_ps(d, r, 10);
        case 6: return _mm_blend_ps(d, r, 6);
        case 7: return _mm_blend_ps(d, r, 14);
        case 8: return _mm_blend_ps(d, r, 1);
        case 9: return _mm_blend_ps(d, r, 9);
        case 10: return _mm_blend_ps(d, r, 5);
        case 11: return _mm_blend_ps(d, r, 13);
        case 12: return _mm_blend_ps(d, r, 3);
        case 13: return _mm_blend_ps(d, r, 11);
        case 14: return _mm_blend_ps(d, r, 7);
        default: return r;
        }
    }
    KUON_VU_INLINE Vec bc(const Vec &v, int k)
    {
        switch (k)
        {
        case 0: return Vec{_mm_shuffle_ps(v.m, v.m, 0x00)};
        case 1: return Vec{_mm_shuffle_ps(v.m, v.m, 0x55)};
        case 2: return Vec{_mm_shuffle_ps(v.m, v.m, 0xAA)};
        default: return Vec{_mm_shuffle_ps(v.m, v.m, 0xFF)};
        }
    }
    KUON_VU_INLINE Vec broadcast(uint32_t b) { return fromBits(_mm_set1_epi32(static_cast<int32_t>(b))); }
    KUON_VU_INLINE void setFields(Vec &d, uint32_t b, uint32_t dest) { d.m = merge(d.m, broadcast(b).m, dest); }

    // VU1's data memory.
    KUON_VU_INLINE uint8_t *quadAt(uint8_t *mem, uint32_t index) { return mem + ((index & 0x3FFu) << 4); }
    KUON_VU_INLINE void vu1Lq(uint8_t *mem, Vec &d, uint32_t index, uint32_t dest)
    {
        d.m = merge(d.m, _mm_loadu_ps(reinterpret_cast<const float *>(quadAt(mem, index))), dest);
    }
    KUON_VU_INLINE void vu1Sq(uint8_t *mem, const Vec &v, uint32_t index, uint32_t dest)
    {
        float *d = reinterpret_cast<float *>(quadAt(mem, index));
        _mm_storeu_ps(d, dest == 15 ? v.m : merge(_mm_loadu_ps(d), v.m, dest));
    }
    KUON_VU_INLINE uint32_t vu1Ilw(uint8_t *mem, uint32_t index, uint32_t dest)
    {
        if (!dest)
            return 0;
        uint16_t w;
        std::memcpy(&w, quadAt(mem, index) + (dest & 8 ? 0 : dest & 4 ? 4 : dest & 2 ? 8 : 12), 2);
        return w;
    }
    KUON_VU_INLINE void vu1Isw(uint8_t *mem, uint32_t value, uint32_t index, uint32_t dest)
    {
        vu1Sq(mem, broadcast(value & 0xFFFFu), index, dest);
    }

    // The flag-free arithmetic (kuon_vu1.h's fast_*).
    KUON_VU_INLINE void fast_add(Vec &d, Vec s, Vec t, uint32_t dest) { d.m = merge(d.m, fastRange(_mm_add_ps(s.m, t.m)), dest); }
    KUON_VU_INLINE void fast_sub(Vec &d, Vec s, Vec t, uint32_t dest) { d.m = merge(d.m, fastRange(_mm_sub_ps(s.m, t.m)), dest); }
    KUON_VU_INLINE void fast_mul(Vec &d, Vec s, Vec t, uint32_t dest) { d.m = merge(d.m, fastRange(_mm_mul_ps(s.m, t.m)), dest); }
    KUON_VU_INLINE void fast_madd(Vec &d, Vec a, Vec s, Vec t, uint32_t dest)
    {
        d.m = merge(d.m, fastRange(_mm_add_ps(a.m, fastRange(_mm_mul_ps(s.m, t.m)))), dest);
    }
    KUON_VU_INLINE void fast_msub(Vec &d, Vec a, Vec s, Vec t, uint32_t dest)
    {
        d.m = merge(d.m, fastRange(_mm_sub_ps(a.m, fastRange(_mm_mul_ps(s.m, t.m)))), dest);
    }
    KUON_VU_INLINE void fast_itof(Vec &d, Vec s, uint32_t dest, int frac)
    {
        d.m = merge(d.m, _mm_mul_ps(_mm_cvtepi32_ps(bits(s)), _mm_set1_ps(1.0f / static_cast<float>(1u << frac))), dest);
    }
    KUON_VU_INLINE void fast_ftoi(Vec &d, Vec s, uint32_t dest, int frac)
    {
        const __m128 f = _mm_mul_ps(s.m, _mm_set1_ps(static_cast<float>(1u << frac)));
        const __m128 over = _mm_cmpge_ps(f, _mm_set1_ps(2147483648.0f));
        const __m128 i = _mm_castsi128_ps(_mm_cvttps_epi32(f)); // 0x80000000 for anything out of range
        d.m = merge(d.m, _mm_blendv_ps(i, _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF)), over), dest);
    }

    // The outer products where no flag read sees them: the engine's four fields at once, its field-by-field path for
    // the values that one leaves.
    KUON_VU_INLINE __m128i yzx(const Vec &v) { return _mm_shuffle_epi32(bits(v), _MM_SHUFFLE(3, 0, 2, 1)); }
    KUON_VU_INLINE __m128i zxy(const Vec &v) { return _mm_shuffle_epi32(bits(v), _MM_SHUFFLE(3, 1, 0, 2)); }
    KUON_VU_INLINE void fast_opmula(R5900Context *ctx, Vec &a, Vec s, Vec t)
    {
        __m128i bad = _mm_setzero_si128();
        const __m128i r = exact::simd::mul(yzx(s), zxy(t), bad);
        if (__builtin_expect(_mm_movemask_epi8(bad) & 0xFFF, 0))
        {
            exact::Vec e = plain(a);
            exact::opmula(ctx, e, plain(s), plain(t));
            a = load(e);
            return;
        }
        a.m = merge(a.m, _mm_castsi128_ps(r), 14);
    }
    KUON_VU_INLINE void fast_opmsub(R5900Context *ctx, Vec &d, Vec a, Vec s, Vec t)
    {
        __m128i bad = _mm_setzero_si128();
        const __m128i p = exact::simd::mul(yzx(s), zxy(t), bad);
        const __m128i r = exact::simd::add(bits(a), _mm_xor_si128(p, exact::simd::signBits()), bad);
        if (__builtin_expect(_mm_movemask_epi8(bad) & 0xFFF, 0))
        {
            exact::Vec e = plain(d);
            exact::opmsub(ctx, e, plain(a), plain(s), plain(t));
            d = load(e);
            return;
        }
        d.m = merge(d.m, _mm_castsi128_ps(r), 14);
    }

    // Those whose flags are read: the engine's.
#define KUON_VU_EXACT(name)                                                                                            \
    KUON_VU_INLINE void name(R5900Context *ctx, Vec &d, Vec s, Vec t, uint32_t dest)                                    \
    {                                                                                                                  \
        exact::Vec e = plain(d);                                                                                       \
        exact::name(ctx, e, plain(s), plain(t), dest);                                                                 \
        d = load(e);                                                                                                   \
    }
    KUON_VU_EXACT(add)
    KUON_VU_EXACT(sub)
    KUON_VU_EXACT(mul)
#undef KUON_VU_EXACT
#define KUON_VU_EXACT(name)                                                                                            \
    KUON_VU_INLINE void name(R5900Context *ctx, Vec &d, Vec a, Vec s, Vec t, uint32_t dest)                             \
    {                                                                                                                  \
        exact::Vec e = plain(d);                                                                                       \
        exact::name(ctx, e, plain(a), plain(s), plain(t), dest);                                                       \
        d = load(e);                                                                                                   \
    }
    KUON_VU_EXACT(madd)
    KUON_VU_EXACT(msub)
#undef KUON_VU_EXACT
    KUON_VU_INLINE void opmula(R5900Context *ctx, Vec &a, Vec s, Vec t)
    {
        exact::Vec e = plain(a);
        exact::opmula(ctx, e, plain(s), plain(t));
        a = load(e);
    }
    KUON_VU_INLINE void opmsub(R5900Context *ctx, Vec &d, Vec a, Vec s, Vec t)
    {
        exact::Vec e = plain(d);
        exact::opmsub(ctx, e, plain(a), plain(s), plain(t));
        d = load(e);
    }

    // The PS2's order of values as integers (ps2f::orderKey): zeros and denormals equal, no infinity or NaN.
    KUON_VU_INLINE __m128i order(__m128i x)
    {
        const __m128i sign = _mm_srai_epi32(x, 31);
        const __m128i magnitude = _mm_andnot_si128(exact::simd::zero(x), _mm_and_si128(x, _mm_set1_epi32(0x7FFFFFFF)));
        return _mm_sub_epi32(_mm_xor_si128(magnitude, sign), sign);
    }
    KUON_VU_INLINE void max(Vec &d, Vec s, Vec t, uint32_t dest)
    {
        const __m128i less = _mm_cmpgt_epi32(order(bits(t)), order(bits(s)));
        d.m = merge(d.m, _mm_blendv_ps(s.m, t.m, _mm_castsi128_ps(less)), dest);
    }
    KUON_VU_INLINE void mini(Vec &d, Vec s, Vec t, uint32_t dest)
    {
        const __m128i more = _mm_cmpgt_epi32(order(bits(s)), order(bits(t)));
        d.m = merge(d.m, _mm_blendv_ps(s.m, t.m, _mm_castsi128_ps(more)), dest);
    }
    KUON_VU_INLINE void abs(Vec &d, Vec s, uint32_t dest)
    {
        d.m = merge(d.m, _mm_and_ps(s.m, _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF))), dest);
    }
    KUON_VU_INLINE void move(Vec &d, Vec s, uint32_t dest) { d.m = merge(d.m, s.m, dest); }
    KUON_VU_INLINE void mr32(Vec &d, Vec s, uint32_t dest)
    {
        d.m = merge(d.m, _mm_shuffle_ps(s.m, s.m, _MM_SHUFFLE(0, 3, 2, 1)), dest);
    }

    // CLIP's six judgements (+x -x +y -y +z -z) of fs.xyz against |ft.w|.
    KUON_VU_INLINE uint32_t clip(uint32_t flags, Vec s, Vec t)
    {
        const __m128i w = _mm_and_si128(_mm_shuffle_epi32(bits(t), 0xFF), _mm_set1_epi32(0x7FFFFFFF));
        const __m128i v = order(bits(s)), k = order(w);
        const int over = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(v, k)));
        const int under = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(_mm_sub_epi32(_mm_setzero_si128(), k), v)));
        const uint32_t c = (over & 1) | (under & 1) << 1 | (over & 2) << 1 | (under & 2) << 2 | (over & 4) << 2 | (under & 4) << 3;
        return ((flags << 6) | c) & 0xFFFFFFu;
    }

    // The divider: normal operands and a normal result in the host's arithmetic (both round to the nearest even), the
    // rest and its flags in the engine's.
    KUON_VU_INLINE bool normal(uint32_t x) { return ((x >> 23) & 0xFFu) - 1u < 254u; }
    KUON_VU_INLINE bool plainResult(uint32_t x) { return ((x >> 23) & 0xFFu) - 2u < 253u; }
    KUON_VU_INLINE void noDivFlags(R5900Context *ctx) { ctx->vu0_status &= ~0x30u; }
    KUON_VU_INLINE uint32_t div(R5900Context *ctx, uint32_t a, uint32_t b)
    {
        if (normal(a) && normal(b))
        {
            const uint32_t r = std::bit_cast<uint32_t>(std::bit_cast<float>(a) / std::bit_cast<float>(b));
            if (plainResult(r))
            {
                noDivFlags(ctx);
                return r;
            }
        }
        return exact::div(ctx, a, b);
    }
    KUON_VU_INLINE uint32_t root(uint32_t b)
    {
        return static_cast<uint32_t>(_mm_cvtsi128_si32(_mm_castps_si128(_mm_sqrt_ss(_mm_castsi128_ps(_mm_cvtsi32_si128(static_cast<int>(b)))))));
    }
    KUON_VU_INLINE uint32_t sqrt(R5900Context *ctx, uint32_t b)
    {
        if (normal(b) && !(b >> 31))
        {
            noDivFlags(ctx);
            return root(b);
        }
        return exact::sqrt(ctx, b);
    }
    KUON_VU_INLINE uint32_t rsqrt(R5900Context *ctx, uint32_t a, uint32_t b)
    {
        if (normal(a) && normal(b) && !(b >> 31))
        {
            const uint32_t r = std::bit_cast<uint32_t>(std::bit_cast<float>(a) / std::bit_cast<float>(root(b)));
            if (plainResult(r))
            {
                noDivFlags(ctx);
                return r;
            }
        }
        return exact::rsqrt(ctx, a, b);
    }
} // namespace kuon::vu1::regs
