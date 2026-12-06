// bwt_sse_emul.hpp - BWT-1 (2.8.0): scalar definitions of the 15 SSE2 / SSSE3 intrinsics entropy_qf.cpp uses, for hosts
// without them (ARM, macOS arm64) or when AX_BWT_SCALAR is defined (the judge's byte-identity check of this path). Each is the
// operation of Intel's definition on 8 x int16 / 16 x uint8 lanes, little-endian, so the model computes the same numbers and the
// coded bytes are the same as with the SSE path (verify/fixtures/bwt, claim head_bwt_frames).
#ifndef AX_BWT_SSE_EMUL_HPP
#define AX_BWT_SSE_EMUL_HPP
#include <cstdint>
#include <cstring>
// Inside the codec's namespace: unqualified lookup in entropy_qf.cpp finds these before a global __m128i / _mm_* that another
// part of a unity build (aceapex_main.cpp includes the real SSE headers) may have declared.
namespace crown2h23 {
struct __m128i { std::uint8_t b[16]; };
static inline std::int16_t ax_w(const __m128i& v, int i) { std::int16_t w; std::memcpy(&w, v.b + 2 * i, 2); return w; }
static inline void ax_sw(__m128i& v, int i, std::int16_t w) { std::memcpy(v.b + 2 * i, &w, 2); }
static inline __m128i _mm_load_si128(const __m128i* p) { __m128i r; std::memcpy(&r, p, 16); return r; }
static inline __m128i _mm_loadu_si128(const __m128i* p) { __m128i r; std::memcpy(&r, p, 16); return r; }
static inline void _mm_store_si128(__m128i* p, __m128i v) { std::memcpy(p, &v, 16); }
static inline void _mm_storeu_si128(__m128i* p, __m128i v) { std::memcpy(p, &v, 16); }
static inline __m128i _mm_set1_epi16(short w) { __m128i r; for (int i = 0; i < 8; i++) ax_sw(r, i, w); return r; }
static inline __m128i _mm_setr_epi16(short a, short b, short c, short d, short e, short f, short g, short h) {
    const short w[8] = {a, b, c, d, e, f, g, h}; __m128i r; for (int i = 0; i < 8; i++) ax_sw(r, i, w[i]); return r; }
static inline __m128i _mm_add_epi16(__m128i a, __m128i b) { __m128i r; for (int i = 0; i < 8; i++) ax_sw(r, i, (std::int16_t)(std::uint16_t)((std::uint16_t)ax_w(a, i) + (std::uint16_t)ax_w(b, i))); return r; }
static inline __m128i _mm_sub_epi16(__m128i a, __m128i b) { __m128i r; for (int i = 0; i < 8; i++) ax_sw(r, i, (std::int16_t)(std::uint16_t)((std::uint16_t)ax_w(a, i) - (std::uint16_t)ax_w(b, i))); return r; }
static inline __m128i _mm_srai_epi16(__m128i a, int k) { __m128i r; if (k > 15) k = 15; for (int i = 0; i < 8; i++) { const std::int16_t w = ax_w(a, i);
    ax_sw(r, i, (std::int16_t)(w < 0 ? ~((~w) >> k) : (w >> k))); } return r; }   // arithmetic shift, defined for negatives
static inline __m128i _mm_cmpgt_epi16(__m128i a, __m128i b) { __m128i r; for (int i = 0; i < 8; i++) ax_sw(r, i, ax_w(a, i) > ax_w(b, i) ? (std::int16_t)-1 : (std::int16_t)0); return r; }
static inline __m128i _mm_and_si128(__m128i a, __m128i b) { __m128i r; for (int i = 0; i < 16; i++) r.b[i] = a.b[i] & b.b[i]; return r; }
static inline __m128i _mm_andnot_si128(__m128i a, __m128i b) { __m128i r; for (int i = 0; i < 16; i++) r.b[i] = (std::uint8_t)(~a.b[i] & b.b[i]); return r; }
static inline int _mm_movemask_epi8(__m128i a) { int m = 0; for (int i = 0; i < 16; i++) m |= (a.b[i] >> 7) << i; return m; }
static inline __m128i _mm_shuffle_epi8(__m128i a, __m128i idx) { __m128i r; for (int i = 0; i < 16; i++) r.b[i] = (idx.b[i] & 0x80) ? 0 : a.b[idx.b[i] & 15]; return r; }
} // namespace crown2h23
#endif
