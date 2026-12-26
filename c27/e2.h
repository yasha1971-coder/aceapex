// src/dense/dense_enc.h - the frame encoder of level 27 (header version 9, docs/FORMAT_DENSE.md; DENSEL-PATH-1 / -LEVEL-1). It writes the
// frames of FORMAT_DENSE (frame version 1, table df1) that src/dense/dense_codec.h decodes. axdl::encode_frame there is the slower first
// encoder; level 22's block method 2 keeps it, and with it its bytes. Own code.
//   candidates  the two suffix-order neighbours of a position (libsais; PSV / NSV in one stack pass) and a 2-way hash table of 4-byte keys
//   parse       dynamic programming over 64 KiB segments, 8 (AVX2) or 4 lengths at a time. Prices are 1/16 bits after Huffman: literals by value, offset
//               bytes by class, commands by their own frequency in the blocks before
//   cover       a match and the literals before it are written with the cheapest sequence of table commands, from a table rebuilt per E block
//   E blocks    512 KiB of output; a stream that Huffman would shorten by less than 140/1024 is stored raw - the decoder copies it
// Integer arithmetic only: the same bytes on every host and compiler (claim head_dense_fixtures).
#pragma once
#include "dense_codec.h"
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

#ifndef AXDE_T
#define AXDE_T(k)
#endif
#ifndef P_WAYS
#define P_WAYS 2
#endif
#ifndef P_NICE
#define P_NICE 96
#endif
#ifndef P_HB
#define P_HB 17
#endif
#ifndef P_RAWT
#define P_RAWT 140
#endif
#ifndef P_TP
#define P_TP 24
#endif
#ifndef P_LPT
#define P_LPT 1
#endif
#ifndef P_HPF
#define P_HPF 0
#endif
#ifndef P_DOM
#define P_DOM 0
#endif
#ifndef P_INS
#define P_INS 1
#endif
namespace axde {
using namespace axdl;
constexpr uint32_t LM = 32, MM = 1024, TM = 128, SEG = 1u << 16, HB1 = P_HB, WAYS = P_WAYS, NICE = P_NICE, EB = 512u << 10, RAWT = P_RAWT;
constexpr int32_t LB = 90, TP = P_TP;   // a literal's price inside a cover (5.6 bits); what a command costs beyond its bits (it costs the decoder time)

// 16 * log2(b / a), rounded, for 1 <= a <= b
inline int32_t bits16(uint32_t a, uint32_t b) { return (int32_t)((log2q(b) - log2q(a) + (1u << 27)) >> 28); }
inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

// ---- the cover table: first command of (kind, literals l <= 32, match m) and the commands after it ----
struct Cover { std::vector<uint8_t> first[5], aft[5], more[5]; std::vector<int16_t> tc[5]; uint8_t kl[129]; };   // tc: the price without the literals' and the first offset's bits
struct Kinds { std::vector<uint8_t> kl, mid[5], byl[5][LM + 1]; };
inline const Kinds& kinds() {
    static const Kinds K = [] { Kinds k; for (int e = 0; e < 256; e++) { const Ent& t = TAB[e]; if (t.kind == KL) k.kl.push_back((uint8_t)e); else k.byl[t.kind][t.lit].push_back((uint8_t)e); }
        for (int q = KR; q <= KF; q++) for (int e = 0; e < 256; e++) { const Ent& t = TAB[e]; if (t.len && (t.kind == KR || (t.kind == q && !t.lit))) k.mid[q].push_back((uint8_t)e); } return k; }();
    return K; }
// matches up to `top`, command prices tk, offset prices ob. A rest that no command fits goes back to the parser as literals.
inline void cover(Cover& c, uint32_t top, const int32_t* tk, const int32_t* ob) {
    const Kinds& K = kinds(); std::vector<int32_t> g((size_t)(LM + 1) * (top + 1)), f(top + 1);
    for (int k = KR; k <= KF; k++) {
        for (uint32_t m = 0; m <= top; m++) { int32_t b = (int32_t)m * LB + (m ? 40 : 0); uint8_t be = 0, bm = 0;
            for (const uint8_t e : K.mid[k]) { const Ent& t = TAB[e]; const uint32_t u = (uint32_t)t.lit + t.len; if (u > m) continue; const int32_t v = tk[e] + (t.kind == KR ? t.lit * LB : ob[k]) + f[m - u]; if (v < b) { b = v; be = e; bm = 1; } }
            f[m] = b; c.aft[k][m] = be; c.more[k][m] = bm; }
        for (uint32_t l = 0; l <= LM; l++) { int32_t* const G = g.data() + (size_t)l * (top + 1); uint8_t* const F = c.first[k].data() + (size_t)l * (MM + 1);
            for (uint32_t m = 0; m <= top; m++) G[m] = INT32_MAX / 4;
            for (const uint8_t e : K.kl) if (TAB[e].lit <= l) { const int32_t* const H = g.data() + (size_t)(l - TAB[e].lit) * (top + 1); for (uint32_t m = 1; m <= top; m++) if (tk[e] + H[m] < G[m]) { G[m] = tk[e] + H[m]; F[m] = e; } }
            for (const uint8_t e : K.byl[k][l]) { const uint32_t L = TAB[e].len; for (uint32_t m = L; m <= top; m++) if (tk[e] + f[m - L] < G[m]) { G[m] = tk[e] + f[m - L]; F[m] = e; } }
            int16_t* const y = c.tc[k].data() + (size_t)l * TM; for (uint32_t m = 1; m < TM && m <= top; m++) y[m] = (int16_t)std::min(G[m], 30000); } } }

// ---- match candidates ----
#if defined(__AVX2__)
constexpr uint32_t VL = 32;
inline uint32_t vlen(const uint8_t* a, const uint8_t* b) { const uint32_t m = ~(uint32_t)_mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i*)a), _mm256_loadu_si256((const __m256i*)b))); return m ? (uint32_t)__builtin_ctz(m) : 32; }
#elif defined(__aarch64__)
constexpr uint32_t VL = 16;
inline uint32_t vlen(const uint8_t* a, const uint8_t* b) { const uint64_t m = ~vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(vceqq_u8(vld1q_u8(a), vld1q_u8(b))), 4)), 0); return m ? (uint32_t)__builtin_ctzll(m) >> 2 : 16; }
#elif defined(__SSE2__)
constexpr uint32_t VL = 16;
inline uint32_t vlen(const uint8_t* a, const uint8_t* b) { const uint32_t m = (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)a), _mm_loadu_si128((const __m128i*)b))) ^ 0xFFFFu; return m ? (uint32_t)__builtin_ctz(m) : 16; }
#else
constexpr uint32_t VL = 8;
inline uint32_t vlen(const uint8_t* a, const uint8_t* b) { const uint64_t x = ld64(a) ^ ld64(b); return x ? (uint32_t)__builtin_ctzll(x) >> 3 : 8; }
#endif
inline uint32_t mlen2(const uint8_t* a, const uint8_t* b, uint32_t lim) { uint32_t l = 0; while (l + 8 <= lim) { const uint64_t x = ld64(a + l) ^ ld64(b + l); if (x) return l + ((uint32_t)__builtin_ctzll(x) >> 3); l += 8; }
    while (l < lim && a[l] == b[l]) ++l;
    return l; }
// the suffix array of b in sa; nb[2p], nb[2p + 1] = the nearest earlier positions before and after p in suffix order (-1: none). The stack lies
// in sa's part that is already read.
inline bool neighbours(const uint8_t* b, uint32_t n, std::vector<int32_t>& sav, std::vector<int32_t>& nbv) {
    sav.resize(n); nbv.resize((size_t)n * 2 + 64); int32_t* const A = nbv.data(); int32_t* const S = sav.data(); for (uint32_t i = 0; i < 64; i++) A[(size_t)n * 2 + i] = 0;
    if (n < 2) { for (uint32_t i = 0; i < 2 * n; i++) A[i] = -1; return true; }
    if (libsais(b, S, (int32_t)n, 0, nullptr) != 0) return false;
    AXDE_T(1);
    int64_t h = -1;
    for (uint32_t k = 0; k < n; ++k) { const int32_t x = S[k]; if (k + 24 < n) __builtin_prefetch(A + 2 * (size_t)S[k + 24], 1);
        while (h >= 0 && S[h] > x) { A[2 * (size_t)S[h] + 1] = x; --h; }
        A[2 * (size_t)x] = h >= 0 ? S[h] : -1; S[++h] = x; }
    for (; h >= 0; --h) A[2 * (size_t)S[h] + 1] = -1;
    return true; }
// a segment's candidates: for every position the longest match (>= 4) of each distance class - S, N, F - at distances >= 33
struct Cand { uint16_t len[3][SEG]; uint32_t dist[3][SEG]; };
__attribute__((noinline)) inline void find_seg(const uint8_t* const base, const int32_t* const nb, uint32_t* const T, uint32_t c0, uint32_t m, Cand& o) {
    const uint8_t* const B = base + c0; const int32_t* const A = nb + 2 * (size_t)c0; const uint64_t K = 0x9E3779B185EBCA87ull << 32; uint32_t i = 0, dp[2] = {0, 0}, lp[2] = {0, 0};   // dp, lp: the last position's distance and length per neighbour
    while (i < m) { const uint32_t p = c0 + i, cap = std::min<uint32_t>(MM, m - i); const uint8_t* const P = B + i; uint32_t* const r = T + (size_t)WAYS * ((ld64(P) * K) >> (64 - HB1));
        uint32_t L[3] = {0, 0, 0}, D[3] = {0, 0, 0};
        auto lift = [](uint32_t d) { return d * ((MIND + d - 1) / d); };   // d < 33: its first multiple >= 33
        auto cmp = [&](uint32_t d) __attribute__((always_inline)) { const uint8_t* const s = P - d; uint32_t l = vlen(P, s); if (__builtin_expect(l == VL, 0) && cap > VL) l += mlen2(P + VL, s + VL, cap - VL); return l; };
        auto put = [&](uint32_t l, uint32_t d) __attribute__((always_inline)) { const uint32_t k = (uint32_t)(d > MIND + 255) + (uint32_t)(d > MIND + 65535), ol = L[k], od = D[k]; l = std::min(l, cap); const bool g = (l > ol) & (l >= 4); L[k] = g ? l : ol; D[k] = g ? d : od; };
        for (uint32_t x = 0; x < WAYS; x++) if (r[x] != 0xFFFFFFFFu) { uint32_t d = p - r[x]; if (__builtin_expect(d < MIND, 0)) { if (!d) continue; d = lift(d); if (d > p) continue; } put(cmp(d), d); }
        __builtin_prefetch(base + (A[2 * (size_t)i + 48] & (int32_t)(FRAME_MAX - 1))); __builtin_prefetch(base + (A[2 * (size_t)i + 49] & (int32_t)(FRAME_MAX - 1)));
#if P_HPF
        { const uint32_t y = T[(size_t)WAYS * ((ld64(P + P_HPF) * K) >> (64 - HB1))]; __builtin_prefetch(base + (y & (FRAME_MAX - 1))); }
#endif
        for (uint32_t x = 0; x < 2; x++) { const int32_t c = A[2 * (size_t)i + x]; if (c < 0) { lp[x] = 0; continue; } uint32_t d = p - (uint32_t)c, l;
            if (lp[x] > P_LPT && d == dp[x]) l = lp[x] - 1;   // the match of the position before, one shorter: nothing to read
            else { dp[x] = d; const uint32_t raw = d; if (__builtin_expect(d < MIND, 0)) { d = lift(d); if (d > p) { lp[x] = 0; continue; } } l = cmp(d); if (l >= cap || raw != d) { lp[x] = 0; put(l, d); continue; } }
            lp[x] = l; put(l, d); }
        for (uint32_t x = WAYS; --x > 0;) r[x] = r[x - 1];
        r[0] = p;
        for (int k = 0; k < 3; k++) { o.len[k][i] = (uint16_t)L[k]; o.dist[k][i] = D[k]; }
        i++; const uint32_t bm = std::max(L[0], std::max(L[1], L[2]));
        if (__builtin_expect(bm >= NICE, 0)) {            // a long match is taken: its positions enter the table and are not searched
            for (const uint32_t e = std::min(m, i + bm - 1); i < e; i++) { uint32_t* const q = T + (size_t)WAYS * ((ld64(B + i) * K) >> (64 - HB1)); for (uint32_t x = WAYS; --x > 0;) q[x] = q[x - 1]; q[0] = c0 + i; for (int k = 0; k < 3; k++) o.len[k][i] = 0; }
            lp[0] = lp[1] = 0; } } }

// The parse is compiled twice where the build is a baseline x86-64 one (the release package): without AVX2 GCC turns the 8-lane relaxation
// into scalar code, five times slower. The same integers, the same choices, the same bytes. The condition is ax_fast.h's AXF_CLONES.
#if defined(__x86_64__) && defined(__linux__) && defined(__GLIBC__) && ((defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 6) || (defined(__clang__) && __clang_major__ >= 14)) && !defined(AXF_NO_CLONES)
#define AXDE_CLONES __attribute__((target_clones("avx2", "default")))
#else
#define AXDE_CLONES __attribute__((noinline))   // (clang refuses noinline beside target_clones; a cloned function is not inlined anyway)
#endif
// ---- parse. Node i: C cost, R the repeat distance there (after a match: its distance), I = length | kind << 16 | literal run << 20 ----
// LANES: lengths relaxed at a time - the width the target compares in one instruction (8 = AVX2, 4 = NEON; a wider vector is split into scalars)
#if !defined(AXDE_LANES) && defined(__aarch64__)
#define AXDE_LANES 4
#elif !defined(AXDE_LANES)
#define AXDE_LANES 8
#endif
constexpr uint32_t LANES = AXDE_LANES;
typedef int32_t vni __attribute__((vector_size(4 * AXDE_LANES))); typedef int16_t vns __attribute__((vector_size(2 * AXDE_LANES)));
struct Prices { int32_t lc[256], ob[5], hi2[256], tk[256], tb, lr[64]; };
struct Nodes { int32_t C[SEG + 16]; uint32_t R[SEG + 16], I[SEG + 16]; };
AXDE_CLONES static void parse_seg(const uint8_t* const B, const Cover& cv, const Prices& q, const uint8_t* const NT, uint32_t c0, uint32_t m, const Cand& cd, Nodes& nd) {
    int32_t* const C = nd.C; uint32_t* const R = nd.R; uint32_t* const I = nd.I;
    for (uint32_t i = 0; i < m; i++) { const int32_t c = C[i]; const uint32_t u = I[i] >> 20, r = R[i], p = c0 + i;
        { const uint32_t u2 = u + (u < 63); const int32_t v = c + q.lc[B[p]] + q.lr[u2] - q.lr[u]; if (v < C[i + 1]) { C[i + 1] = v; R[i + 1] = r; I[i + 1] = 1 | (uint32_t)KL << 16 | u2 << 20; } }
        const uint32_t row = std::min(u, LM) * TM; const int32_t cb = c - q.lr[u];   // the literal run's estimate gives way to the exact price of its commands
        auto one = [&](uint32_t L, int32_t v, uint32_t k, uint32_t d) { if (v < C[i + L]) { C[i + L] = v; R[i + L] = d; I[i + L] = L | k << 16; } };
        auto many = [&](uint32_t lo, uint32_t M, int32_t o, const int16_t* y, uint32_t k, uint32_t d) __attribute__((always_inline)) {   // lengths lo..M (<= 96), the last group by its mask
            vni seq; for (uint32_t x = 0; x < LANES; x++) seq[x] = (int32_t)x;
            const vni vd = seq * 0 + (int32_t)d;
            for (uint32_t L = lo; L <= M; L += LANES) { vns y0; memcpy(&y0, y + L, sizeof y0); vni cc, rr, ii; memcpy(&cc, C + i + L, sizeof cc); const vni v = __builtin_convertvector(y0, vni) + o, Ls = seq + (int32_t)L, g = (v < cc) & (Ls <= (int32_t)M);
                memcpy(&rr, R + i + L, sizeof rr); memcpy(&ii, I + i + L, sizeof ii); cc = (cc & ~g) | (v & g); rr = (rr & ~g) | (vd & g); ii = (ii & ~g) | ((Ls | (int32_t)(k << 16)) & g); memcpy(C + i + L, &cc, sizeof cc); memcpy(R + i + L, &rr, sizeof rr); memcpy(I + i + L, &ii, sizeof ii); } };
        if (r && u && r <= p && B[p] == B[p - r] && B[p + 1] == B[p + 1 - r]) { const uint32_t M = mlen2(B + p, B + p - r, std::min<uint32_t>(MM, m - i)); if (M > NICE) one(M, cb + q.tb * NT[M], KR, r); else if (M >= 2) many(2, M, cb, cv.tc[KR].data() + row, KR, r); }
        uint32_t lo = 4; for (uint32_t k = 0; k < 3; k++) { const uint32_t M = cd.len[k][i]; if (M < lo) continue; const uint32_t d = cd.dist[k][i]; const int32_t o = cb + q.ob[KS + k] + (k == 2 ? q.hi2[(uint8_t)((d - MIND) >> 16)] : 0);
            if (M >= NICE) one(M, o + q.tb * NT[M], KS + k, d); else many(lo, M, o, cv.tc[KS + k].data() + row, KS + k, d); lo = M + 1; } } }

// find + parse of one segment in one pass
AXDE_CLONES static void search_parse(const uint8_t* const base, const int32_t* const nb, uint32_t* const T, const Cover& cv, const Prices& q, const uint8_t* const NT, uint32_t c0, uint32_t m, Nodes& nd) {
    int32_t* const C = nd.C; uint32_t* const R = nd.R; uint32_t* const I = nd.I; const uint8_t* const B = base + c0; const int32_t* const A = nb + 2 * (size_t)c0; const uint64_t K = 0x9E3779B185EBCA87ull << 32;
    uint32_t dp[2] = {0, 0}, lp[2] = {0, 0}, ns = 0, bj = 0; int32_t bc = 0;   // ns: no search below it (inside a long match); bj, bc: the cheapest node ahead
    for (uint32_t i = 0; i < m; i++) { const int32_t c = C[i]; const uint32_t u = I[i] >> 20, r = R[i], p = c0 + i, cap = std::min<uint32_t>(MM, m - i); const uint8_t* const P = B + i;
        { const uint32_t u2 = u + (u < 63); const int32_t v = c + q.lc[*P] + q.lr[u2] - q.lr[u]; if (v < C[i + 1]) { C[i + 1] = v; R[i + 1] = r; I[i + 1] = 1 | (uint32_t)KL << 16 | u2 << 20; } }
        uint32_t* const h = T + (size_t)WAYS * ((ld64(P) * K) >> (64 - HB1));
        __builtin_prefetch(base + (A[2 * (size_t)i + 48] & (int32_t)(FRAME_MAX - 1))); __builtin_prefetch(base + (A[2 * (size_t)i + 49] & (int32_t)(FRAME_MAX - 1)));
#if P_HPF
        { const uint32_t y = T[(size_t)WAYS * ((ld64(P + P_HPF) * K) >> (64 - HB1))]; __builtin_prefetch(base + (y & (FRAME_MAX - 1))); }
#endif
        if (bj > i && c + P_DOM >= bc) {
            if (P_INS) { for (uint32_t x = WAYS; --x > 0;) h[x] = h[x - 1]; h[0] = p; }
            lp[0] = lp[1] = 0; continue; }
        const uint32_t row = std::min(u, LM) * TM; const int32_t cb = c - q.lr[u];
        auto ahead = [&](uint32_t j) __attribute__((always_inline)) { if (bj <= i || C[j] <= bc) { bc = C[j]; bj = j; } };
        auto one = [&](uint32_t L, int32_t v, uint32_t k, uint32_t d) { if (v < C[i + L]) { C[i + L] = v; R[i + L] = d; I[i + L] = L | k << 16; } ahead(i + L); };
        auto many = [&](uint32_t lo, uint32_t M, int32_t o, const int16_t* y, uint32_t k, uint32_t d) __attribute__((always_inline)) {
            vni seq; for (uint32_t x = 0; x < LANES; x++) seq[x] = (int32_t)x;
            const vni vd = seq * 0 + (int32_t)d;
            for (uint32_t L = lo; L <= M; L += LANES) { vns y0; memcpy(&y0, y + L, sizeof y0); vni cc, rr, ii; memcpy(&cc, C + i + L, sizeof cc); const vni v = __builtin_convertvector(y0, vni) + o, Ls = seq + (int32_t)L, g = (v < cc) & (Ls <= (int32_t)M);
                memcpy(&rr, R + i + L, sizeof rr); memcpy(&ii, I + i + L, sizeof ii); cc = (cc & ~g) | (v & g); rr = (rr & ~g) | (vd & g); ii = (ii & ~g) | ((Ls | (int32_t)(k << 16)) & g); memcpy(C + i + L, &cc, sizeof cc); memcpy(R + i + L, &rr, sizeof rr); memcpy(I + i + L, &ii, sizeof ii); }
            ahead(i + M); };
        if (r && u && r <= p && *P == P[-(ptrdiff_t)r] && P[1] == P[1 - (ptrdiff_t)r]) { const uint32_t M = mlen2(P, P - r, cap); if (M > NICE) one(M, cb + q.tb * NT[M], KR, r); else if (M >= 2) many(2, M, cb, cv.tc[KR].data() + row, KR, r); }
        if (i < ns) { for (uint32_t x = WAYS; --x > 0;) h[x] = h[x - 1]; h[0] = p; continue; }
        uint32_t L[3] = {0, 0, 0}, D[3] = {0, 0, 0};
        auto lift = [](uint32_t d) { return d * ((MIND + d - 1) / d); };
        auto cmp = [&](uint32_t d) __attribute__((always_inline)) { const uint8_t* const s = P - d; uint32_t l = vlen(P, s); if (__builtin_expect(l == VL, 0) && cap > VL) l += mlen2(P + VL, s + VL, cap - VL); return l; };
        auto put = [&](uint32_t l, uint32_t d) __attribute__((always_inline)) { const uint32_t k = (uint32_t)(d > MIND + 255) + (uint32_t)(d > MIND + 65535), ol = L[k], od = D[k]; l = std::min(l, cap); const bool g = (l > ol) & (l >= 4); L[k] = g ? l : ol; D[k] = g ? d : od; };
        for (uint32_t x = 0; x < WAYS; x++) if (h[x] != 0xFFFFFFFFu) { uint32_t d = p - h[x]; if (__builtin_expect(d < MIND, 0)) { if (!d) continue; d = lift(d); if (d > p) continue; } put(cmp(d), d); }
        for (uint32_t x = 0; x < 2; x++) { const int32_t a = A[2 * (size_t)i + x]; if (a < 0) { lp[x] = 0; continue; } uint32_t d = p - (uint32_t)a, l;
            if (lp[x] > P_LPT && d == dp[x]) l = lp[x] - 1;
            else { dp[x] = d; const uint32_t raw = d; if (__builtin_expect(d < MIND, 0)) { d = lift(d); if (d > p) { lp[x] = 0; continue; } } l = cmp(d); if (l >= cap || raw != d) { lp[x] = 0; put(l, d); continue; } }
            lp[x] = l; put(l, d); }
        for (uint32_t x = WAYS; --x > 0;) h[x] = h[x - 1];
        h[0] = p;
        uint32_t lo = 4; for (uint32_t k = 0; k < 3; k++) { const uint32_t M = L[k]; if (M < lo) continue; const uint32_t d = D[k]; const int32_t o = cb + q.ob[KS + k] + (k == 2 ? q.hi2[(uint8_t)((d - MIND) >> 16)] : 0);
            if (M >= NICE) one(M, o + q.tb * NT[M], KS + k, d); else many(lo, M, o, cv.tc[KS + k].data() + row, KS + k, d); lo = M + 1; }
        const uint32_t bm = std::max(L[0], std::max(L[1], L[2])); if (__builtin_expect(bm >= NICE, 0)) { ns = i + bm; lp[0] = lp[1] = 0; } } }

// ---- streams ----
// the bytes of axdl::huff_enc, written with whole-word stores; raw when Huffman saves less than RAWT / 1024
inline void put_stream2(std::vector<uint8_t>& o, const std::vector<uint8_t>& sv) {
    const uint32_t n = (uint32_t)sv.size(); const uint8_t* s = sv.data(); if (!n) { o.push_back(0); put24(o, 0); return; }
    uint32_t h[4][256] = {{0}}; uint32_t i = 0; for (; i + 4 <= n; i += 4) { h[0][s[i]]++; h[1][s[i + 1]]++; h[2][s[i + 2]]++; h[3][s[i + 3]]++; } for (; i < n; i++) h[0][s[i]]++;
    uint64_t f[256]; for (int a = 0; a < 256; a++) f[a] = (uint64_t)h[0][a] + h[1][a] + h[2][a] + h[3][a];
    int L[256]; huff_len(f, L, HL); uint32_t C[256] = {0}; huff_codes(L, C); uint32_t e[256]; for (int a = 0; a < 256; a++) e[a] = C[a] | (uint32_t)L[a] << 16;
    const size_t base = o.size(); o.resize(base + 4 + 137 + (size_t)n * HL / 8 + 128); uint8_t* const H = o.data() + base + 4; memset(H, 0, 137);
    for (int a = 0; a < 256; ++a) H[a >> 1] |= (uint8_t)(L[a] << ((a & 1) * 4));
    uint8_t* w = H + 137; const uint32_t q = (n + 3) / 4; uint32_t ss[4];
    for (uint32_t j = 0; j < 4; ++j) { const uint32_t lo = std::min(n, j * q), hi = std::min(n, lo + q); uint8_t* const w0 = w; uint64_t acc = 0; uint32_t k = 0, x = lo;
        auto put = [&](uint8_t c) { const uint32_t v = e[c]; acc |= (uint64_t)(v & 0xFFFF) << k; k += v >> 16; };
        auto out = [&] { memcpy(w, &acc, 8); w += k >> 3; acc >>= k & ~7u; k &= 7; };
        for (; x + 4 <= hi; x += 4) { put(s[x]); put(s[x + 1]); put(s[x + 2]); put(s[x + 3]); out(); }
        for (; x < hi; ++x) { put(s[x]); out(); }
        if (k) *w++ = (uint8_t)acc;
        memset(w, 0, 8); w += 8; ss[j] = (uint32_t)(w - w0); }
    for (int j = 0; j < 3; ++j) { H[128 + 3 * j] = (uint8_t)ss[j]; H[129 + 3 * j] = (uint8_t)(ss[j] >> 8); H[130 + 3 * j] = (uint8_t)(ss[j] >> 16); }
    uint32_t sz = (uint32_t)(w - H); uint8_t m = 1; if ((uint64_t)sz * 1024 > (uint64_t)n * (1024 - RAWT)) { m = 0; sz = n; memcpy(H, s, n); }
    o[base] = m; o[base + 1] = (uint8_t)sz; o[base + 2] = (uint8_t)(sz >> 8); o[base + 3] = (uint8_t)(sz >> 16); o.resize(base + 4 + sz); }

// what one encoding thread keeps over the frames it writes: about 210 MiB for frames of 16 MiB
struct Work { std::vector<int32_t> sa, nb; std::vector<uint32_t> tab; Cand cand; Nodes nodes; Cover cov, cov0; Prices p0; uint8_t nt[MM + 1]; bool ready = false; };
inline void prepare(Work& w) {
    if (w.ready) return;
    for (int k = 0; k < 5; k++) { w.cov0.first[k].assign((size_t)(LM + 1) * (MM + 1), 0); w.cov0.aft[k].assign(MM + 1, 0); w.cov0.more[k].assign(MM + 1, 0); w.cov0.tc[k].assign((size_t)(LM + 1) * TM + 16, 30000); }
    memset(w.cov0.kl, 0, sizeof w.cov0.kl); for (int e = 0; e < 256; e++) if (TAB[e].kind == KL) w.cov0.kl[TAB[e].lit] = (uint8_t)e;
    Prices& p = w.p0; for (int i = 0; i < 256; i++) { p.tk[i] = 100; p.hi2[i] = 80; p.lc[i] = 90; } p.tb = 100; p.ob[KL] = p.ob[KR] = 0; p.ob[KS] = 112; p.ob[KN] = 232; p.ob[KF] = 248;
    int32_t ob[5]; memcpy(ob, p.ob, sizeof ob); ob[KF] += 80; cover(w.cov0, MM, p.tk, ob);
    for (uint32_t m = 1; m <= MM; m++) { uint32_t c = 1, r = m - std::min<uint32_t>(m, TAB[w.cov0.first[KN][m]].len); while (r && w.cov0.more[KN][r]) { const Ent& t = TAB[w.cov0.aft[KN][r]]; r -= (uint32_t)t.lit + t.len; c++; } w.nt[m] = (uint8_t)c; }   // commands of a long match
    w.ready = true; }

// one frame of n <= 16 MiB bytes -> out. need: the largest E block's decoder scratch. dig: FORMAT_DENSE 2.1 - the XXH3-64 of the list of the
// E blocks' XXH3-64 (their output before the inverse filters) and the filter bytes. false: libsais failed
template <class H> inline bool encode_frame(const uint8_t* src, uint32_t n, std::vector<uint8_t>& out, uint64_t& need, uint64_t& dig, Work& w, H xxh) {
    prepare(w); Cover& cv = w.cov; cv = w.cov0; Prices q = w.p0; std::vector<uint8_t> b(src, src + n), fl, hl;
    for (uint32_t o = 0; o < n || (n == 0 && o == 0); o += CHUNK) { const uint32_t k = std::min(n - o, CHUNK); const uint8_t f = n ? probe(b.data() + o, k) : 0; fl.push_back(f);
        if (f == 1) e8_fwd(b.data() + o, k); else if (f >= 2) d_fwd(b.data() + o, k, f - 1u);
        if (n == 0) break; }
    b.resize((size_t)n + 32, 0); const uint8_t* const B = b.data();
    out.clear(); out.reserve(n / 2 + 1024); out.push_back(FRAME_VERSION); for (int i = 0; i < 7; ++i) out.push_back((uint8_t)((uint64_t)n >> (8 * i)));
    out.push_back(0x80 | 0x40 | 0x20 | TABLE_ID); uint8_t h4[4]; wr32(h4, (uint32_t)fl.size()); out.insert(out.end(), h4, h4 + 4); out.insert(out.end(), fl.begin(), fl.end()); out.push_back((uint8_t)FRAME_LOG);
    const uint32_t lim = n > SUF ? n - SUF : 0;                             // commands end <= n - 32
    AXDE_T(0); if (lim && !neighbours(B, n, w.sa, w.nb)) return false;
    AXDE_T(2);
    w.tab.assign((size_t)WAYS << HB1, 0xFFFFFFFFu);
    { uint32_t h[256] = {0}; const uint32_t k = std::min<uint32_t>(n, 1u << 18); for (uint32_t i = 0; i < k; i++) h[B[i]]++; for (int i = 0; i < 256; i++) q.lc[i] = clampi(bits16(2 * h[i] + 1, 2 * k + 2), 16, 128); }
    std::vector<uint8_t> sc, sl, s[3]; sc.reserve(EB / 4); sl.reserve(EB / 2); need = 0; uint32_t rep = 0, anc = 0, blk = 0;   // anc: bytes written as commands so far
    auto entropy = [&](const std::vector<uint8_t>& v, uint32_t* h) { memset(h, 0, 1024); for (uint8_t x : v) h[x]++; uint64_t S = 0; for (int i = 0; i < 256; i++) if (h[i]) S += (uint64_t)h[i] * (log2q((uint32_t)v.size()) - log2q(h[i])); return v.empty() ? 0 : (int32_t)((S / v.size()) >> 28); };   // 1/16 bit a symbol
    auto flush = [&](uint32_t tr) { if (tr) { sl.insert(sl.end(), B + anc, B + anc + tr); anc += tr; blk += tr; }
        put24(out, blk); put24(out, (uint32_t)sc.size()); put24(out, (uint32_t)sl.size()); for (auto& v : s) put24(out, (uint32_t)v.size());
        need = std::max(need, scratch_need((uint32_t)sc.size(), (uint32_t)sl.size(), (uint32_t)s[0].size(), (uint32_t)s[1].size(), (uint32_t)s[2].size()));
        const uint64_t hh = xxh(B + anc - blk, blk); for (int i = 0; i < 8; i++) hl.push_back((uint8_t)(hh >> (8 * i)));
        if (sc.size() > 2000 && anc < lim) { uint32_t h[256];               // the next blocks' prices
            q.tb = entropy(sc, h); const uint32_t N = (uint32_t)sc.size(); for (int i = 0; i < 256; i++) q.tk[i] = (q.tk[i] + clampi(bits16(10 * h[i] + 3, 10 * N + 770), 32, 176) + TP) / 2;
            const int32_t e0 = entropy(s[0], h), e1 = entropy(s[1], h); if (s[2].size() > 200) { entropy(s[2], h); for (int i = 0; i < 256; i++) q.hi2[i] = clampi(bits16(2 * h[i] + 1, 2 * (uint32_t)s[2].size() + 2), 16, 128); }
            q.ob[KS] = std::max(48, e0 - 8); q.ob[KN] = e0 + std::max(64, e1); q.ob[KF] = e0 + 126;   // + hi2[top byte]
            int32_t ob[5]; memcpy(ob, q.ob, sizeof ob); ob[KF] += 80; cover(cv, TM - 1, q.tk, ob);
            if (sl.size() > 4000) { entropy(sl, h); for (int i = 0; i < 256; i++) q.lc[i] = (q.lc[i] + clampi(bits16(2 * h[i] + 1, 2 * (uint32_t)sl.size() + 2), 16, 160)) / 2; } }
        put_stream2(out, sc); put_stream2(out, sl); for (auto& v : s) put_stream2(out, v);
        blk = 0; sc.clear(); sl.clear(); for (auto& v : s) v.clear(); };
    auto emit = [&](uint32_t e, uint32_t d) { const Ent& t = TAB[e]; sc.push_back((uint8_t)e); sl.insert(sl.end(), B + anc, B + anc + t.lit);
        if (t.kind >= KS) { const uint32_t v = d - MIND; s[0].push_back((uint8_t)v); if (t.kind >= KN) s[1].push_back((uint8_t)(v >> 8)); if (t.kind == KF) s[2].push_back((uint8_t)(v >> 16)); rep = d; }
        anc += (uint32_t)t.lit + t.len; blk += (uint32_t)t.lit + t.len; if (blk >= EB) flush(0); };
    struct Step { uint32_t p, d; uint16_t l; uint8_t k; }; std::vector<Step> path;
    for (uint32_t c0 = 0; c0 < lim; c0 += SEG) { const uint32_t m = std::min(SEG, lim - c0);
        q.lr[0] = 0; for (int32_t x = 1; x < 64; x++) q.lr[x] = x <= 3 ? 10 * x : x < 8 ? 60 : q.tb;
        Nodes& nd = w.nodes; std::fill(nd.C, nd.C + m + 1, INT32_MAX / 2); nd.C[0] = 0; nd.R[0] = rep; nd.I[0] = std::min(63u, c0 - anc) << 20;
        search_parse(B, w.nb.data(), w.tab.data(), cv, q, w.nt, c0, m, nd); AXDE_T(4);
        path.clear(); for (uint32_t i = m; i > 0; ) { const uint32_t L = nd.I[i] & 0xFFFF, k = (nd.I[i] >> 16) & 15; if (k != KL) path.push_back({c0 + i - L, nd.R[i], (uint16_t)L, (uint8_t)k}); i -= L; }
        for (size_t t = path.size(); t-- > 0; ) { const Step x = path[t]; uint32_t l = x.l; int k = x.k; if (x.p < anc) continue;
            while (x.p - anc > LM) { uint32_t y = 128; while (y > x.p - anc) y >>= 1; emit(cv.kl[y], 0); }
            uint32_t ll = x.p - anc; const bool rp = x.d == rep && (ll || l >= 64);   // the repeat distance needs a literal before it or 64 bytes to copy
            if (k == KR && !rp) k = x.d <= MIND + 255 ? KS : x.d <= MIND + 65535 ? KN : KF;
            if (k != KR && l < 4) continue;
            if (rp) k = KR;
            for (;;) { const uint32_t e = cv.first[k][(size_t)ll * (MM + 1) + l]; const Ent& y = TAB[e]; emit(e, x.d); if (y.kind == KL) { ll -= y.lit; continue; } l -= y.len; break; }
            while (l && cv.more[k][l]) { const uint32_t e = cv.aft[k][l]; emit(e, x.d); l -= (uint32_t)TAB[e].lit + TAB[e].len; } }
        AXDE_T(5); }
    while (lim > anc && lim - anc >= 128) emit(cv.kl[128], 0);
    flush(n - anc); hl.insert(hl.end(), fl.begin(), fl.end()); dig = xxh(hl.data(), hl.size()); return true; }
}   // namespace axde
