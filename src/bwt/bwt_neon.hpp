// bwt_neon.hpp - BWT-ARM-1 (TRINITY): the 15 SSE2 / SSSE3 intrinsics entropy_qf.cpp uses, defined with AArch64 NEON - the same
// operations on the same 8 x int16 / 16 x uint8 lanes as Intel's definitions and bwt_sse_emul.hpp (the scalar path, still used with
// AX_BWT_SCALAR and on other hosts), so the model computes the same numbers and the coded bytes are the same (claim head_bwt_frames
// builds both paths). Replaces the scalar stand-ins on aarch64, where they cost about half the decode time of QFCdf.
#ifndef AX_BWT_NEON_HPP
#define AX_BWT_NEON_HPP
#include <arm_neon.h>
#include <cstdint>
namespace crown2h23 {
struct __m128i { uint8x16_t v; };
static inline __m128i ax_u8(uint8x16_t x) { __m128i r; r.v = x; return r; }
static inline __m128i ax_s16(int16x8_t x) { return ax_u8(vreinterpretq_u8_s16(x)); }
static inline int16x8_t ax_16(__m128i a) { return vreinterpretq_s16_u8(a.v); }
static inline __m128i _mm_load_si128(const __m128i* p) { return ax_u8(vld1q_u8(reinterpret_cast<const uint8_t*>(p))); }
static inline __m128i _mm_loadu_si128(const __m128i* p) { return ax_u8(vld1q_u8(reinterpret_cast<const uint8_t*>(p))); }
static inline void _mm_store_si128(__m128i* p, __m128i v) { vst1q_u8(reinterpret_cast<uint8_t*>(p), v.v); }
static inline void _mm_storeu_si128(__m128i* p, __m128i v) { vst1q_u8(reinterpret_cast<uint8_t*>(p), v.v); }
static inline __m128i _mm_set1_epi16(short w) { return ax_s16(vdupq_n_s16(w)); }
static inline __m128i _mm_setr_epi16(short a, short b, short c, short d, short e, short f, short g, short h) {
    const int16_t w[8] = {a, b, c, d, e, f, g, h}; return ax_s16(vld1q_s16(w)); }
static inline __m128i _mm_add_epi16(__m128i a, __m128i b) { return ax_s16(vaddq_s16(ax_16(a), ax_16(b))); }   // wraps, as SSE2
static inline __m128i _mm_sub_epi16(__m128i a, __m128i b) { return ax_s16(vsubq_s16(ax_16(a), ax_16(b))); }
static inline __m128i _mm_srai_epi16(__m128i a, int k) { if (k > 15) k = 15; return ax_s16(vshlq_s16(ax_16(a), vdupq_n_s16((int16_t)-k))); }   // arithmetic
static inline __m128i _mm_cmpgt_epi16(__m128i a, __m128i b) { return ax_u8(vreinterpretq_u8_u16(vcgtq_s16(ax_16(a), ax_16(b)))); }
static inline __m128i _mm_and_si128(__m128i a, __m128i b) { return ax_u8(vandq_u8(a.v, b.v)); }
static inline __m128i _mm_andnot_si128(__m128i a, __m128i b) { return ax_u8(vbicq_u8(b.v, a.v)); }   // ~a & b
static inline int _mm_movemask_epi8(__m128i a) {   // bit i = the top bit of byte i
    static const int8_t sh[16] = {0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7};
    const uint8x16_t bits = vshlq_u8(vshrq_n_u8(a.v, 7), vld1q_s8(sh));
    return (int)vaddv_u8(vget_low_u8(bits)) | ((int)vaddv_u8(vget_high_u8(bits)) << 8); }
static inline __m128i _mm_shuffle_epi8(__m128i a, __m128i idx) {   // index bit 7 -> 0, else a[index & 15]; vqtbl1q gives 0 for >= 16
    return ax_u8(vqtbl1q_u8(a.v, vandq_u8(idx.v, vdupq_n_u8(0x8F)))); }
} // namespace crown2h23
#endif
