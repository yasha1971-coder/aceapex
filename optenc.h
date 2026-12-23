// optenc.h - DENSEL-PATH-1: priced dynamic-programming parse for the unchanged DENSE-L frame. Own code, research only.
// Differs from the product's encoder: (1) prices are bits after Huffman (literals by value, offset bytes per class, commands on average),
// updated from what was emitted - the product prices raw bytes; (2) literals and matches are relaxed separately and cut into table commands
// afterwards by the cover table of fastenc.h - about 40 relaxations a position instead of about 200; (3) candidates: bucketed hash tables
// (every position), optionally the two suffix-order neighbours (sa=1) instead of chains of depth 64. Segments of 64 KiB.
#pragma once
#if defined(__x86_64__)
#include <immintrin.h>
#include <x86intrin.h>
#else
static inline unsigned long long __rdtsc() { return 0; }   // phase shares are printed on x86 only
#endif
#include "fastenc.h"
namespace axdo {
using namespace axdl; using axdf::P; using axdf::Tabs; using axdf::Cov; using axdf::MM; using axdf::LM; using axdf::mlenf;
struct Q { uint32_t sa = 0, nice = 96, tp = 0, b1 = 17, w1 = 4, b2 = 17, w2 = 2, hs = 4, adapt = 1, tkp = 1, lb = 90, eb = 256; };
constexpr uint32_t SEG = 1u << 16; static uint64_t TSA = 0, TFI = 0, TDP = 0, TEM = 0;
inline int32_t bits16(uint64_t part, uint64_t tot) {   // -16*log2(part/tot), 16..176
    const double x = -16.0 * __builtin_log2((double)(part + 0.5) / (double)(tot + 1)); return x < 16 ? 16 : x > 176 ? 176 : (int32_t)(x + 0.5); }
#if defined(__AVX2__)
constexpr uint32_t VL = 32;
inline uint32_t vlen(const uint8_t* a, const uint8_t* b) { const uint32_t m = ~(uint32_t)_mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i*)a), _mm256_loadu_si256((const __m256i*)b))); return m ? (uint32_t)__builtin_ctz(m) : 32; }
#elif defined(__aarch64__)
constexpr uint32_t VL = 16;
inline uint32_t vlen(const uint8_t* a, const uint8_t* b) { const uint64_t m = ~vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(vceqq_u8(vld1q_u8(a), vld1q_u8(b))), 4)), 0); return m ? (uint32_t)__builtin_ctzll(m) >> 2 : 16; }
#else
constexpr uint32_t VL = 8;
inline uint32_t vlen(const uint8_t* a, const uint8_t* b) { const uint64_t x = ld64(a) ^ ld64(b); return x ? (uint32_t)__builtin_ctzll(x) >> 3 : 8; }
#endif
// one segment's candidates: the longest match per distance class (S, N, F) of every position. In its own function: the loop needs the registers.
struct Fnd { const uint8_t* B; uint32_t* T1; uint32_t* T2; const int32_t* A; uint64_t K1, K2; uint32_t W1, W2, S1, S2, nice; };
__attribute__((noinline)) static void find_seg(const Fnd& f, uint32_t c0, uint32_t m, uint16_t* const l0, uint16_t* const l1, uint16_t* const l2, uint32_t* const d0, uint32_t* const d1, uint32_t* const d2) {
    const uint8_t* const B = f.B; const uint64_t K1 = f.K1, K2 = f.K2; const uint32_t W1 = f.W1, W2 = f.W2, S1 = f.S1, S2 = f.S2; uint32_t skip_to = 0; uint32_t pc[4] = {~0u, ~0u, ~0u, ~0u}, pl[4] = {0, 0, 0, 0};   // the last position's candidate of each source and its match length (0 = unknown)
    for (uint32_t i = 0; i < m; i++) { const uint32_t p = c0 + i; const uint64_t v = ld64(B + p); uint32_t bl[4] = {0, 0, 0, 0}, bd[4] = {0, 0, 0, 0};
        uint32_t* const r = f.T1 + (size_t)W1 * ((v * K1) >> S1); uint32_t* const z = W2 ? f.T2 + (size_t)W2 * ((v * K2) >> S2) : nullptr;
        if (i >= skip_to) { const uint32_t cap = std::min<uint32_t>(MM, m - i);
            auto tryc = [&](uint32_t c, uint32_t q) __attribute__((always_inline)) { uint32_t d = p - c; if (c == pc[q] + 1 && pl[q] > 1 && d >= MIND) {   // the same distance as at p - 1: the match is one shorter, nothing to read
                    const uint32_t l = pl[q] - 1, k = (d > MIND + 255) + (d > MIND + 65535); pc[q] = c; pl[q] = l; if (l >= 4 && l > bl[k]) { bl[k] = l; bd[k] = d; } return; }
                pc[q] = c; pl[q] = 0; if (__builtin_expect(d < MIND, 0)) { if (!d) return; d *= (MIND + d - 1) / d; if (d > p) return; }
                const uint8_t* const s = B + p - d; const uint32_t k = (d > MIND + 255) + (d > MIND + 65535); uint32_t l = vlen(B + p, s); if (l == VL && cap > VL) l += mlenf(B + p + VL, s + VL, cap - VL);
                pl[q] = l < cap && s == B + c ? l : 0; l = std::min(l, cap); const bool g = (l > bl[k]) & (l >= 4); bl[k] = g ? l : bl[k]; bd[k] = g ? d : bd[k]; };
            for (uint32_t x = 0; x < W1; x++) if (r[x] != 0xFFFFFFFFu) tryc(r[x], x & 1);
            for (uint32_t x = 0; x < W2; x++) if (z[x] != 0xFFFFFFFFu) tryc(z[x], x & 1);
            if (f.A) { const int32_t* const a = f.A + 2 * (size_t)p; __builtin_prefetch(B + (uint32_t)a[48]); __builtin_prefetch(B + (uint32_t)a[49]); if (a[0] >= 0) tryc((uint32_t)a[0], 2); if (a[1] >= 0) tryc((uint32_t)a[1], 3); }
            const uint32_t bm = std::max(bl[0], std::max(bl[1], bl[2])); if (bm >= f.nice) { skip_to = i + bm - 1; pl[0] = pl[1] = pl[2] = pl[3] = 0; } }
        if (W1 == 2) r[1] = r[0]; else for (uint32_t x = W1; --x > 0;) r[x] = r[x - 1];
        r[0] = p; if (W2) { for (uint32_t x = W2; --x > 0;) z[x] = z[x - 1]; z[0] = p; }
        l0[i] = (uint16_t)bl[0]; l1[i] = (uint16_t)bl[1]; l2[i] = (uint16_t)bl[2]; d0[i] = bd[0]; d1[i] = bd[1]; d2[i] = bd[2]; } }
// the same for the suffix-neighbour setting (W2 = 0, W1 = 1 or 2 fixed at compile time): the same candidates in the same order, the same result
template <uint32_t W> __attribute__((noinline)) static void find_sa(const Fnd& f, uint32_t c0, uint32_t m, uint16_t* const l0, uint16_t* const l1, uint16_t* const l2, uint32_t* const d0, uint32_t* const d1, uint32_t* const d2) {
    const uint8_t* const B = f.B + c0; const uint64_t K1 = f.K1; const uint32_t S1 = f.S1; uint32_t* const T1 = f.T1; const int32_t* const A = f.A + 2 * (size_t)c0; uint32_t i = 0, dp[2] = {0, 0}, lp[2] = {0, 0};
    while (i < m) { const uint32_t p = c0 + i, cap = std::min<uint32_t>(MM, m - i); const uint8_t* const P = B + i; uint32_t* const r = T1 + (size_t)W * ((ld64(P) * K1) >> S1);
        uint32_t L[3] = {0, 0, 0}, D[3] = {0, 0, 0};
        auto lift = [&](uint32_t d) { return d == 0 ? 0u : d * ((MIND + d - 1) / d); };
        auto cmp = [&](uint32_t d) __attribute__((always_inline)) { const uint8_t* const s = P - d; uint32_t l = vlen(P, s); if (__builtin_expect(l == VL, 0) && cap > VL) l += mlenf(P + VL, s + VL, cap - VL); return l; };
        auto put = [&](uint32_t l, uint32_t d) __attribute__((always_inline)) { const uint32_t k = (d > MIND + 255) + (d > MIND + 65535), o = L[k], q = D[k]; l = std::min(l, cap); const bool g = (l > o) & (l >= 4); L[k] = g ? l : o; D[k] = g ? d : q; };
        for (uint32_t x = 0; x < W; x++) if (r[x] != 0xFFFFFFFFu) { uint32_t d = p - r[x]; if (__builtin_expect(d < MIND, 0)) { d = lift(d); if (!d || d > p) continue; } put(cmp(d), d); }
        __builtin_prefetch(f.B + (uint32_t)A[2 * i + 48]); __builtin_prefetch(f.B + (uint32_t)A[2 * i + 49]);
        for (uint32_t x = 0; x < 2; x++) { const int32_t c = A[2 * i + x]; if (c < 0) { lp[x] = 0; continue; } uint32_t d = p - (uint32_t)c, l;
            if (d == dp[x] && lp[x] > 1) l = lp[x] - 1; else { const uint32_t raw = d; dp[x] = d; if (__builtin_expect(d < MIND, 0)) { d = lift(d); if (d > p) { lp[x] = 0; continue; } } l = cmp(d); if (l >= cap || raw != d) { lp[x] = 0; put(l, d); continue; } }
            lp[x] = l; put(l, d); }
        if (W == 2) r[1] = r[0]; r[0] = p;
        l0[i] = (uint16_t)L[0]; l1[i] = (uint16_t)L[1]; l2[i] = (uint16_t)L[2]; d0[i] = D[0]; d1[i] = D[1]; d2[i] = D[2]; i++;
        const uint32_t bm = std::max(L[0], std::max(L[1], L[2]));
        if (__builtin_expect(bm >= f.nice, 0)) { for (const uint32_t e = std::min(m, i + bm - 2); i < e; i++) { uint32_t* const q = T1 + (size_t)W * ((ld64(B + i) * K1) >> S1); if (W == 2) q[1] = q[0]; q[0] = c0 + i; l0[i] = l1[i] = l2[i] = 0; } lp[0] = lp[1] = 0; } } }
// one segment's parse. Node i: C cost, R the repeat distance there (after a match: its distance), I = length | kind << 16 | literal run << 20
typedef int32_t v8i __attribute__((vector_size(32))); typedef int16_t v8s __attribute__((vector_size(16)));
struct Dp { const uint8_t* B; const Cov* cv; const int32_t* lc; const int32_t* ob; const int32_t* hi2; const int32_t* lr; int32_t tb, tp; uint32_t nice; const uint8_t* NT; };
__attribute__((noinline)) static void dp_seg(const Dp& q, uint32_t c0, uint32_t m, int32_t* const C, uint32_t* const R, uint32_t* const I, const uint16_t* const len[3], const uint32_t* const dst[3]) {
    const uint8_t* const B = q.B; const int32_t* const lc = q.lc; const int32_t* const lr = q.lr; const int16_t* const TC[4] = {q.cv->tc[KR].data(), q.cv->tc[KS].data(), q.cv->tc[KN].data(), q.cv->tc[KF].data()};
    for (uint32_t i = 0; i < m; i++) { const int32_t c = C[i]; const uint32_t u = I[i] >> 20, r = R[i], p = c0 + i;
        { const uint32_t u2 = u + (u < 63); const int32_t v = c + lc[B[p]] + lr[u2] - lr[u]; if (v < C[i + 1]) { C[i + 1] = v; R[i + 1] = r; I[i + 1] = 1 | (uint32_t)KL << 16 | u2 << 20; } }
        const uint32_t row = std::min(u, LM) * 128; const int32_t cb = c - lr[u] + q.tp;
        auto one = [&](uint32_t L, int32_t v, uint32_t k, uint32_t d) { if (v < C[i + L]) { C[i + L] = v; R[i + L] = d; I[i + L] = L | k << 16; } };
        auto many = [&](uint32_t lo, uint32_t M, int32_t o, const int16_t* y, uint32_t k, uint32_t d) __attribute__((always_inline)) {   // lengths lo..M (<= 96), 8 at a time; the last group by its mask
            const v8i seq = {0, 1, 2, 3, 4, 5, 6, 7}; const v8i vd = seq * 0 + (int32_t)d;
            for (uint32_t L = lo; L <= M; L += 8) { v8s y8; memcpy(&y8, y + L, 16); v8i cc, rr, ii; memcpy(&cc, C + i + L, 32); const v8i v = __builtin_convertvector(y8, v8i) + o, Ls = seq + (int32_t)L; const v8i g = (v < cc) & (Ls <= (int32_t)M);
                memcpy(&rr, R + i + L, 32); memcpy(&ii, I + i + L, 32); cc = (cc & ~g) | (v & g); rr = (rr & ~g) | (vd & g); ii = (ii & ~g) | ((Ls | (int32_t)(k << 16)) & g); memcpy(C + i + L, &cc, 32); memcpy(R + i + L, &rr, 32); memcpy(I + i + L, &ii, 32); } };
        if (r && u && r <= p && B[p] == B[p - r] && B[p + 1] == B[p + 1 - r]) { const uint32_t M = mlenf(B + p, B + p - r, std::min<uint32_t>(MM, m - i)); if (M > 96) one(M, cb + q.tb * q.NT[M], KR, r); else if (M >= 2) many(2, M, cb, TC[0] + row, KR, r); }
        uint32_t lo = 4; for (uint32_t k = 0; k < 3; k++) { const uint32_t M = len[k][i]; if (M < lo) continue; const uint32_t d = dst[k][i]; const int32_t o = cb + q.ob[KS + k] + (k == 2 ? q.hi2[(uint8_t)((d - MIND) >> 16)] : 0);
            if (M >= q.nice || M > 96) one(M, o + q.tb * q.NT[M], KS + k, d); else many(lo, M, o, TC[1 + k] + row, KS + k, d); lo = M + 1; } } }
// a cover table whose command prices are the commands' own code lengths in the blocks before (matches under 128 bytes; longer ones keep the fixed table)
struct ByKind { std::vector<uint8_t> kl, mid[5], byl[5][33]; };
inline const ByKind& bykind() { static const ByKind K = [] { ByKind k; for (int e = 0; e < 256; e++) { const Ent& t = TAB[e]; if (t.kind == KL) k.kl.push_back((uint8_t)e); else k.byl[t.kind][t.lit].push_back((uint8_t)e); }
        for (int q : {(int)KR, (int)KS, (int)KN, (int)KF}) for (int e = 0; e < 256; e++) { const Ent& t = TAB[e]; if (t.len && t.lit + t.len < 128 && (t.kind == KR || (t.kind == q && !t.lit))) k.mid[q].push_back((uint8_t)e); } return k; }(); return K; }
inline void recover(Cov& c, const int32_t* tk, const int32_t* ob, int32_t lb) {
    const ByKind& K = bykind(); static thread_local std::vector<int32_t> g((LM + 1) * 128); int32_t f[128];
    for (int k : {(int)KR, (int)KS, (int)KN, (int)KF}) { const int32_t o0 = ob[k] + (k == KF ? 80 : 0);
        for (uint32_t m = 0; m < 128; m++) { int32_t b = (int32_t)m * lb + (m ? 40 : 0); uint8_t be = 0, bk = 0; for (const uint8_t e : K.mid[k]) { const Ent& t = TAB[e]; const uint32_t u = t.lit + t.len; if (u > m) continue; const int32_t v = tk[e] + (t.kind == KR ? t.lit * lb : o0) + f[m - u]; if (v < b) { b = v; be = e; bk = 1; } } f[m] = b; c.aft[k][m] = be; c.afk[k][m] = bk; }
        for (uint32_t l = 0; l <= LM; l++) { int32_t* const G = g.data() + l * 128; uint8_t* const F = c.first[k].data() + l * (MM + 1);
            for (uint32_t m = 0; m < 128; m++) G[m] = INT32_MAX / 4;
            for (const uint8_t e : K.kl) if (TAB[e].lit <= l) { const int32_t* const H = g.data() + (l - TAB[e].lit) * 128; for (uint32_t m = 1; m < 128; m++) if (tk[e] + H[m] < G[m]) { G[m] = tk[e] + H[m]; F[m] = e; } }
            for (const uint8_t e : K.byl[k][l]) { const uint32_t L = TAB[e].len; for (uint32_t m = L; m < 128; m++) if (tk[e] + f[m - L] < G[m]) { G[m] = tk[e] + f[m - L]; F[m] = e; } }
            int16_t* const y = c.tc[k].data() + l * 128; for (uint32_t m = 1; m < 128; m++) y[m] = (int16_t)std::min(G[m], 30000); } } }
inline bool encode_opt(const uint8_t* src, uint32_t n, std::vector<uint8_t>& out, uint64_t& need, const Q& q, Tabs& T, uint64_t* ntok = nullptr, uint64_t* nlit = nullptr) {
    static thread_local Cov CV; CV = axdf::cover(); std::vector<uint8_t> b(src, src + n), fl; int32_t tk[256]; for (int i = 0; i < 256; i++) tk[i] = 100;
    for (uint32_t o = 0; o < n || (n == 0 && o == 0); o += CHUNK) { const uint32_t k = std::min(n - o, CHUNK); const uint8_t f = n ? probe(b.data() + o, k) : 0; fl.push_back(f);
        if (f == 1) e8_fwd(b.data() + o, k); else if (f >= 2) d_fwd(b.data() + o, k, f - 1u); if (n == 0) break; }
    b.resize((size_t)n + 16, 0); out.clear(); out.reserve(n / 2 + 1024);
    out.push_back(FRAME_VERSION); for (int i = 0; i < 7; ++i) out.push_back((uint8_t)((uint64_t)n >> (8 * i)));
    out.push_back(0x80 | 0x40 | 0x20 | TABLE_ID); uint8_t h4[4]; wr32(h4, (uint32_t)fl.size()); out.insert(out.end(), h4, h4 + 4); out.insert(out.end(), fl.begin(), fl.end()); out.push_back((uint8_t)FRAME_LOG);
    const uint32_t lim = n > SUF ? n - SUF : 0; const uint8_t* const B = b.data();
    static thread_local std::vector<int32_t> s1a, s2a; const uint64_t t0_ = __rdtsc(); if (q.sa && n > 1) { s1a.assign((size_t)n * 2 + 64, -1); s2a.resize(n);   // PSV and NSV of the suffix array in one stack pass
        if (libsais(B, s2a.data(), (int32_t)n, 0, nullptr) != 0) return false; int32_t* const A = s1a.data(); static thread_local std::vector<int32_t> stk; stk.resize(n); int32_t* const S = stk.data(); int32_t h = -1; const int32_t* const sa = s2a.data();
        for (uint32_t k = 0; k < n; ++k) { const int32_t x = sa[k]; if (k + 24 < n) __builtin_prefetch(A + 2 * (size_t)sa[k + 24], 1); while (h >= 0 && S[h] > x) { A[2 * (size_t)S[h] + 1] = x; --h; } if (h >= 0) A[2 * (size_t)x] = S[h]; S[++h] = x; } } TSA += __rdtsc() - t0_;
    const uint32_t W1 = q.w1, W2 = q.w2, S1 = 64 - q.b1, S2 = 64 - q.b2; T.t1.assign((size_t)W1 << q.b1, 0xFFFFFFFFu); T.t2.assign(W2 ? (size_t)W2 << q.b2 : 1, 0xFFFFFFFFu); uint32_t* const T1 = T.t1.data(); uint32_t* const T2 = T.t2.data();
    const uint64_t K1 = q.hs == 4 ? 0x9E3779B185EBCA87ull << 32 : q.hs == 3 ? 0x9E3779B185EBCA87ull << 40 : 0x9E3779B185EBCA87ull << 24, K2 = 0xCF1BBCDCB7A56463ull;
    std::vector<uint8_t> sc, sl, s0, s1, s2; for (auto* v : {&sc, &sl, &s0, &s1, &s2}) v->reserve(1u << 19); need = 0; uint32_t rep = 0, anc = 0, blk = 0;
    // prices, 1/16 bit. TOKS: commands for a match of length L beyond the offset (from the fixed-price cover, rescaled); LR: extra for a literal run
    int32_t lc[256], ob[5] = {0, 0, 112, 232, 328}, tb = 100, hi2[256]; for (int i = 0; i < 256; i++) hi2[i] = 80;
    { uint64_t h[256] = {0}; const uint32_t k = std::min<uint32_t>(n, 1u << 18); for (uint32_t i = 0; i < k; i++) h[B[i]]++; for (int i = 0; i < 256; i++) lc[i] = std::min(128, bits16(h[i], k)); }
    static const std::vector<uint8_t> NT = [&] { std::vector<uint8_t> v(MM + 1); for (uint32_t m = 0; m <= MM; m++) { uint32_t r = m, t = 0; while (r >= 4 || !t) { uint32_t x = 0; for (int e = 0; e < 256; e++) if (TAB[e].kind == KN && !TAB[e].lit && TAB[e].len <= r && TAB[e].len > x) x = TAB[e].len; t++; if (!x) break; r -= x; if (t > 1 || r >= 64) { while (r >= 64) { uint32_t y = 64; while (y * 2 <= r && y < 1024) y *= 2; r -= y; t++; } } } v[m] = (uint8_t)std::min(t, 250u); } return v; }();
    auto flush = [&](uint32_t tr) { if (tr) { sl.insert(sl.end(), B + anc, B + anc + tr); anc += tr; blk += tr; }
        put24(out, blk); put24(out, (uint32_t)sc.size()); put24(out, (uint32_t)sl.size()); put24(out, (uint32_t)s0.size()); put24(out, (uint32_t)s1.size()); put24(out, (uint32_t)s2.size());
        need = std::max(need, scratch_need((uint32_t)sc.size(), (uint32_t)sl.size(), (uint32_t)s0.size(), (uint32_t)s1.size(), (uint32_t)s2.size()));
        if (ntok) *ntok += sc.size(); if (nlit) *nlit += sl.size();
        if (q.adapt && sc.size() > 2000) { uint64_t h[256]; auto ent = [&](const std::vector<uint8_t>& s) { memset(h, 0, sizeof h); for (uint8_t x : s) h[x]++; double e = 0; for (int i = 0; i < 256; i++) if (h[i]) e -= (double)h[i] * __builtin_log2((double)h[i] / (double)s.size()); return s.empty() ? 0.0 : 16 * e / (double)s.size(); };
            tb = (int32_t)ent(sc); const int32_t e0 = (int32_t)ent(s0), e1 = (int32_t)ent(s1); if (s2.size() > 200) { ent(s2); for (int i = 0; i < 256; i++) hi2[i] = std::min(128, bits16(h[i], s2.size())); }
            ob[KS] = std::max(48, e0 - 8); ob[KN] = e0 + std::max(64, e1); ob[KF] = e0 + 126;                       // + hi2[top byte]
            if (q.tkp) { memset(h, 0, sizeof h); for (uint8_t x : sc) h[x]++; for (int i = 0; i < 256; i++) { const int32_t w = std::min(176, std::max(32, (int32_t)(-16.0 * __builtin_log2(((double)h[i] + 0.3) / ((double)sc.size() + 77)) + 0.5))) + (int32_t)q.tp; tk[i] = (tk[i] + w) / 2; } recover(CV, tk, ob, (int32_t)q.lb); }
            if (sl.size() > 4000) { ent(sl); for (int i = 0; i < 256; i++) lc[i] = (lc[i] + std::min(160, bits16(h[i], sl.size()))) / 2; } }
        axdf::put_stream2(out, sc); axdf::put_stream2(out, sl); axdf::put_stream2(out, s0); axdf::put_stream2(out, s1); axdf::put_stream2(out, s2); blk = 0; sc.clear(); sl.clear(); s0.clear(); s1.clear(); s2.clear(); };
    auto emit = [&](uint32_t e, uint32_t d) { const Ent& t = TAB[e]; sc.push_back((uint8_t)e); if (t.lit) { const size_t z = sl.size(); sl.resize(z + t.lit); memcpy(sl.data() + z, B + anc, t.lit); }
        if (t.kind >= KS) { const uint32_t v = d - MIND; s0.push_back((uint8_t)v); if (t.kind >= KN) s1.push_back((uint8_t)(v >> 8)); if (t.kind == KF) s2.push_back((uint8_t)(v >> 16)); rep = d; }
        anc += t.lit + t.len; blk += t.lit + t.len; if (blk >= q.eb << 10) flush(0); };
    std::vector<uint16_t> len[3]; std::vector<uint32_t> dst[3], ra(SEG + 16), inf(SEG + 16); std::vector<int32_t> cs(SEG + 16); const Fnd fd_{B, T1, T2, q.sa && n > 1 ? s1a.data() : nullptr, K1, K2, W1, W2, S1, S2, q.nice}; for (int k = 0; k < 3; k++) { len[k].resize(SEG); dst[k].resize(SEG); }
    struct St { uint32_t p, d; uint16_t l; uint8_t k; }; std::vector<St> path;
    for (uint32_t c0 = 0; c0 < lim; c0 += SEG) {
        const uint32_t m = std::min(SEG, lim - c0); const uint64_t t1_ = __rdtsc();
        (fd_.A && !W2 && W1 <= 2 ? W1 == 2 ? find_sa<2> : find_sa<1> : find_seg)(fd_, c0, m, len[0].data(), len[1].data(), len[2].data(), dst[0].data(), dst[1].data(), dst[2].data());
        const uint64_t t2_ = __rdtsc(); TFI += t2_ - t1_;         int32_t lr[64]; lr[0] = 0; for (uint32_t x = 1; x < 64; x++) lr[x] = x <= 3 ? 10 * (int32_t)x : x < 8 ? 60 : tb; 
        std::fill(cs.begin(), cs.begin() + m + 1, INT32_MAX / 2); cs[0] = 0; ra[0] = rep; inf[0] = std::min(63u, c0 - anc) << 20;
        { const Dp q_{B, &CV, lc, ob, hi2, lr, tb, q.tkp ? 0 : (int32_t)q.tp, q.nice, NT.data()}; const uint16_t* const L3[3] = {len[0].data(), len[1].data(), len[2].data()}; const uint32_t* const D3[3] = {dst[0].data(), dst[1].data(), dst[2].data()}; dp_seg(q_, c0, m, cs.data(), ra.data(), inf.data(), L3, D3); }
        const uint64_t t3_ = __rdtsc(); TDP += t3_ - t2_; path.clear(); for (uint32_t i = m; i > 0;) { const uint32_t L = inf[i] & 0xFFFF, k = (inf[i] >> 16) & 15; if (k != KL) path.push_back({c0 + i - L, ra[i], (uint16_t)L, (uint8_t)k}); i -= L; }
        for (size_t t = path.size(); t-- > 0;) { St x = path[t]; uint32_t p = x.p, l = x.l; int k = x.k; if (p < anc) continue;
            while (p - anc > LM) { uint32_t y = 128; while (y > p - anc) y >>= 1; emit(CV.kl[y], 0); }
            uint32_t ll = p - anc; if (k == KR && (x.d != rep || !ll)) k = x.d <= MIND + 255 ? KS : x.d <= MIND + 65535 ? KN : KF; if (k != KR && l < 4) continue;
            if (k != KR && x.d == rep && ll) k = KR;
            for (;;) { const uint32_t e = CV.first[k][ll * (MM + 1) + l]; const Ent& y = TAB[e]; emit(e, x.d); if (y.kind == KL) { ll -= y.lit; continue; } l -= y.len; break; }
            while (l && CV.afk[k][l]) { const uint32_t e = CV.aft[k][l]; emit(e, x.d); l -= TAB[e].lit + TAB[e].len; } } TEM += __rdtsc() - t3_; }
    while (lim > anc && lim - anc >= 128) emit(CV.kl[128], 0);
    flush(n - anc); return true; }
}   // namespace axdo
