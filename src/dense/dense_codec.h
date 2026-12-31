// src/dense/dense_codec.h - the DENSE-L frame codec (docs/FORMAT_DENSE.md, frame version 1). Own code (TRINITY-DENSEL-2, -EMBED-1;
// research tools xqbpb dense1/dh.cpp, dfilt.cpp, dhe.cpp - this is their library form, same bytes). No misa77 code.
// A frame is the compressed form of at most 16 MiB, independent of every other frame:
//   filters per 1 MiB chunk (none / x86 E8-E9 / byte delta 1..4, chosen by a probe on integer entropies - the same choice on every host),
//   tokens from a table-edge optimal parse (table df1, 256 entries) over hash-chain and suffix-array (libsais, PSV / NSV) candidates,
//   then per E block of about 256 KiB of output five Huffman-coded (or raw) streams.
// The decoder checks every size before the write or read it guards and writes exactly n bytes (32-byte copies stay inside them).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <queue>
#include <utility>
#include <vector>
#include "libsais.h"
#include "../ax_rv_copy.h"   // RISC-V only: AX_RV_COPY
#if defined(__AVX__)
#include <immintrin.h>
#elif defined(__SSSE3__)
#include <tmmintrin.h>
#elif defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace axdl {
enum { KL = 0, KR = 1, KS = 2, KN = 3, KF = 4 };
constexpr uint32_t MIND = 33, SUF = 32, MAXLEN = 1024, CHUNK = 1u << 20, EBLK = 256u << 10, FRAME_LOG = 24, FRAME_MAX = 1u << FRAME_LOG, HL = 11, HB = 22, CHAIN = 64;
constexpr uint8_t FRAME_VERSION = 1, TABLE_ID = 1;
struct Ent { uint8_t kind; uint16_t lit, len; };
// table df1 (xqbpb dense1/table_dev2.txt, frozen on DEV-2): command byte c -> entry c
static const Ent TAB[256] = {
    {KL,1,0}, {KL,2,0}, {KL,4,0}, {KL,8,0}, {KL,16,0}, {KL,32,0}, {KL,64,0}, {KL,128,0}, {KR,0,64}, {KR,0,128}, {KR,0,256}, {KR,0,512}, {KR,0,1024},
    {KN,0,4}, {KN,0,5}, {KN,0,6}, {KN,0,7}, {KN,0,8}, {KF,0,4}, {KF,0,5}, {KN,0,9}, {KF,0,7}, {KF,0,6}, {KS,0,4}, {KF,0,8}, {KF,0,9}, {KN,0,10},
    {KN,1,4}, {KF,0,10}, {KF,1,4}, {KN,0,11}, {KF,0,11}, {KR,1,1}, {KS,0,5}, {KN,0,12}, {KF,0,12}, {KN,2,4}, {KF,1,5}, {KF,2,4}, {KN,1,5}, {KS,0,6},
    {KF,0,13}, {KN,0,13}, {KR,1,3}, {KR,2,1}, {KS,0,7}, {KF,1,6}, {KF,3,4}, {KR,1,2}, {KF,0,14}, {KR,2,2}, {KN,0,14}, {KF,2,5}, {KN,1,6}, {KN,2,5},
    {KN,3,4}, {KS,1,4}, {KN,1,7}, {KN,0,15}, {KR,3,1}, {KS,0,8}, {KF,0,15}, {KR,1,4}, {KN,0,16}, {KF,1,7}, {KN,0,17}, {KF,4,4}, {KF,3,5}, {KS,0,9},
    {KN,2,6}, {KN,2,7}, {KF,0,16}, {KF,1,8}, {KR,2,3}, {KF,2,6}, {KN,0,18}, {KR,1,7}, {KN,1,8}, {KN,3,5}, {KF,1,9}, {KF,0,17}, {KS,1,5}, {KR,2,5},
    {KS,0,10}, {KN,4,4}, {KF,5,4}, {KN,0,19}, {KR,1,5}, {KS,2,4}, {KF,0,18}, {KR,1,6}, {KR,2,6}, {KN,1,9}, {KS,0,11}, {KF,3,6}, {KS,1,6}, {KS,1,7},
    {KF,0,19}, {KN,0,20}, {KF,6,4}, {KF,1,10}, {KS,2,6}, {KR,3,5}, {KS,0,12}, {KF,2,7}, {KR,2,4}, {KF,0,20}, {KN,0,21}, {KN,2,8}, {KN,3,6}, {KN,5,4},
    {KR,1,9}, {KR,3,2}, {KF,7,4}, {KN,1,10}, {KF,4,5}, {KS,0,13}, {KF,1,11}, {KF,0,21}, {KS,0,14}, {KS,2,5}, {KN,0,22}, {KF,2,8}, {KF,8,4}, {KN,2,9},
    {KS,0,15}, {KN,4,5}, {KN,1,11}, {KF,1,12}, {KF,0,22}, {KF,2,9}, {KR,2,8}, {KN,6,4}, {KN,0,23}, {KF,3,7}, {KR,4,1}, {KN,0,56}, {KF,31,4},
    {KF,9,5}, {KS,3,4}, {KS,0,17}, {KN,1,12}, {KN,2,14}, {KN,1,16}, {KN,0,24}, {KS,1,8}, {KN,4,8}, {KF,0,23}, {KF,5,5}, {KF,1,13}, {KN,1,14},
    {KN,2,10}, {KR,2,7}, {KS,2,12}, {KS,1,9}, {KN,7,4}, {KF,1,15}, {KR,3,3}, {KF,1,14}, {KN,0,25}, {KF,4,6}, {KN,3,7}, {KN,12,4}, {KS,0,61},
    {KF,0,40}, {KN,1,13}, {KF,2,10}, {KN,1,15}, {KN,0,26}, {KF,3,8}, {KR,2,9}, {KF,12,4}, {KN,1,17}, {KR,3,4}, {KR,1,11}, {KN,2,11}, {KS,0,19},
    {KS,2,7}, {KF,0,36}, {KN,8,4}, {KN,0,27}, {KS,3,5}, {KF,0,26}, {KN,0,28}, {KN,31,4}, {KS,6,4}, {KN,5,5}, {KN,0,64}, {KN,0,45}, {KF,0,34},
    {KN,3,8}, {KN,3,10}, {KF,3,9}, {KN,9,5}, {KS,1,10}, {KS,2,8}, {KF,2,11}, {KF,5,7}, {KN,14,4}, {KN,4,6}, {KN,5,6}, {KN,2,13}, {KF,0,42}, {KN,9,4},
    {KS,3,6}, {KN,2,12}, {KN,13,4}, {KS,0,21}, {KN,2,18}, {KN,0,37}, {KN,0,54}, {KF,1,22}, {KF,5,6}, {KN,0,31}, {KF,1,16}, {KS,5,4}, {KR,1,21},
    {KR,1,22}, {KS,4,4}, {KF,4,8}, {KF,4,7}, {KF,0,58}, {KN,0,59}, {KN,10,4}, {KF,16,4}, {KF,2,14}, {KN,3,9}, {KR,1,24}, {KR,1,15}, {KS,0,42},
    {KF,2,12}, {KN,3,11}, {KF,3,10}, {KN,0,33}, {KF,0,44}, {KF,20,4}, {KF,2,13}, {KN,7,5}, {KS,0,64}, {KN,6,5}, {KN,2,16}, {KN,11,4}, {KS,0,37},
    {KR,1,19}, {KN,0,66}, {KF,0,59}, {KF,22,4}, {KN,15,4}, {KN,0,65}, {KN,4,23}, {KS,4,5}, {KF,0,70}, {KR,2,12}, {KS,0,29}, {KF,1,20}, {KN,4,7}
};
inline int offb(int k) { return k == KS ? 1 : k == KN ? 2 : k == KF ? 3 : 0; }
inline uint32_t dmax(int k) { return k == KS ? MIND + 255 : k == KN ? MIND + 65535 : 0xFFFFFFFFu; }
inline uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
inline void wr32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
inline uint32_t get24(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16; }
inline void put24(std::vector<uint8_t>& a, uint32_t v) { a.push_back((uint8_t)v); a.push_back((uint8_t)(v >> 8)); a.push_back((uint8_t)(v >> 16)); }
inline uint64_t ld64(const uint8_t* p) { uint64_t v; memcpy(&v, p, 8); return v; }   // little-endian hosts only (the container checks)
#if defined(__riscv_misaligned_fast)
inline uint64_t ldw(const uint8_t* p, const uint8_t*, const uint8_t*) { return ld64(p); }
#elif defined(__riscv) || defined(AX_RV_COPY_TEST)
// RV27-2: the 8 bytes at p from two aligned words when both lie in [s, e): with -march=rv64gc an unaligned memcpy(8) is 8 byte loads. No byte outside [s, e)
inline uint64_t ldw(const uint8_t* p, const uint8_t* s, const uint8_t* e) {
    const uintptr_t a = (uintptr_t)p & ~(uintptr_t)7;
    if (a < (uintptr_t)s || a + 16 > (uintptr_t)e) return ld64(p);
    const uint8_t* const w = p - ((uintptr_t)p & 7); uint64_t lo, hi; memcpy(&lo, __builtin_assume_aligned(w, 8), 8); memcpy(&hi, __builtin_assume_aligned(w + 8, 8), 8);
    const unsigned sh = (unsigned)((uintptr_t)p & 7) * 8; return sh ? (lo >> sh) | (hi << (64 - sh)) : lo; }
#endif
inline uint64_t ld64s(const uint8_t* p, const uint8_t* ae) { if (ae - p >= 8) return ld64(p); uint64_t v = 0; for (int k = 0; k < 8 && p + k < ae; ++k) v |= (uint64_t)p[k] << (8 * k); return v; }
#if defined(__AVX__)
inline void cp32(uint8_t* d, const uint8_t* s) { _mm256_storeu_si256((__m256i*)d, _mm256_loadu_si256((const __m256i*)s)); }   // GCC 11 and 12 split memcpy(32) in two (V3COPY-1)
#else
inline void cp32(uint8_t* d, const uint8_t* s) { memcpy(d, s, 32); }
#endif

// ---- filters (encoder side; the inverse is in decode) ----
inline uint64_t log2q(uint32_t f) {   // log2(f) in 32.32 fixed point, integer arithmetic only (f >= 1)
    int k = 31; while (!(f >> k)) --k;
    uint64_t y = ((uint64_t)f << 31) >> k, r = (uint64_t)k << 32;   // y = f / 2^k in [1, 2) as Q31
    for (int i = 31; i >= 0; --i) { y = (y * y) >> 31; if (y >> 32) { y >>= 1; r |= 1ull << i; } }
    return r; }
inline uint64_t hbits(const uint8_t* b, uint32_t n, uint32_t s) {   // n * order-0 entropy of the chunk delta-coded with stride s (0 = raw), Q32 bits
    uint32_t f[256] = {0}; for (uint32_t i = 0; i < n; ++i) f[(uint8_t)(s && i >= s ? b[i] - b[i - s] : b[i])]++;
    uint64_t S = 0; for (int a = 0; a < 256; ++a) if (f[a]) S += (uint64_t)f[a] * log2q(f[a]);
    return (uint64_t)n * log2q(n) - S; }
inline uint8_t probe(const uint8_t* b, uint32_t n) {   // 1 = E8/E9 (>= 400 near calls / jumps per MiB), 2..5 = delta 1..4 (entropy >= 7 bits/byte, gain >= 0.5), 0 none
    uint32_t calls = 0; for (uint32_t i = 0; i + 5 <= n; ++i) if ((b[i] & 0xFE) == 0xE8) { const int32_t r = (int32_t)rd32(b + i + 1); if (r > -(1 << 20) && r < (1 << 20)) ++calls; }
    if ((uint64_t)calls * CHUNK >= 400ull * n) return 1;
    const uint64_t hr = hbits(b, n, 0); if (hr < ((uint64_t)7 * n << 32)) return 0;
    uint64_t best = hr; uint8_t f = 0; for (uint32_t s = 1; s <= 4; ++s) { const uint64_t hd = hbits(b, n, s); if (hd < best) { best = hd; f = (uint8_t)(1 + s); } }
    return hr - best >= ((uint64_t)n << 31) ? f : 0; }
inline void e8_fwd(uint8_t* b, uint32_t n) { for (uint32_t i = 0; i + 5 <= n;) { if ((b[i] & 0xFE) == 0xE8) { wr32(b + i + 1, rd32(b + i + 1) + (i + 5)); i += 5; } else ++i; } }
inline void d_fwd(uint8_t* b, uint32_t n, uint32_t s) { for (uint32_t i = n; i-- > s;) b[i] = (uint8_t)(b[i] - b[i - s]); }

// ---- match finder: hash chains (depth 64) and the two nearest earlier suffix-order neighbours of every position ----
inline uint32_t mlen(const uint8_t* b, uint32_t i, uint32_t j, uint32_t lim) {
    uint32_t l = 0; while (l + 8 <= lim) { const uint64_t u = ld64(b + i + l), v = ld64(b + j + l); if (u != v) return l + (uint32_t)(__builtin_ctzll(u ^ v) >> 3); l += 8; }
    while (l < lim && b[i + l] == b[j + l]) ++l; return l; }
struct Finder {
    const uint8_t* b; uint32_t n; std::vector<int32_t> head, prv, sc1, sc2; uint32_t ins = 0;
    Finder(const uint8_t* b_, uint32_t n_) : b(b_), n(n_), head(1u << HB, -1), prv(n_ ? n_ : 1, -1), sc1(n_, -1), sc2(n_, -1) {}
    bool sa() {
        if (n < 2) return true;
        std::vector<int32_t> s(n); if (libsais(b, s.data(), (int32_t)n, 0, nullptr) != 0) return false;
        std::vector<int32_t> st; st.reserve(4096);
        for (uint32_t k = 0; k < n; ++k) { while (!st.empty() && s[st.back()] > s[k]) st.pop_back(); if (!st.empty()) sc1[s[k]] = s[st.back()]; st.push_back((int32_t)k); }
        st.clear();
        for (uint32_t k = n; k-- > 0;) { while (!st.empty() && s[st.back()] > s[k]) st.pop_back(); if (!st.empty()) sc2[s[k]] = s[st.back()]; st.push_back((int32_t)k); }
        return true; }
    uint32_t h(uint32_t i) const { uint32_t v; memcpy(&v, b + i, 4); return (v * 2654435761u) >> (32 - HB); }
    // len[k][p - c0], dist[k][p - c0] for k = S, N, F and p in [c0, c1): the longest match per distance class, lengths not past c1
    void run(uint32_t c0, uint32_t c1, std::vector<uint16_t>* len, std::vector<uint32_t>* dist) {
        for (int k = 0; k < 3; ++k) { len[k].assign(c1 - c0, 0); dist[k].assign(c1 - c0, 0); }
        for (uint32_t p = c0; p < c1; ++p) {
            while (ins < p) { if (ins + 4 <= n) { const uint32_t hh = h(ins); prv[ins] = head[hh]; head[hh] = (int32_t)ins; } ++ins; }
            if (p + 4 > c1) continue;
            const uint32_t lim = std::min<uint32_t>(MAXLEN, c1 - p); uint32_t bl[3] = {0, 0, 0}, bd[3] = {0, 0, 0};
            int32_t j = head[h(p)]; uint32_t steps = 0;
            while (j >= 0 && steps++ < CHAIN) { const uint32_t d = p - (uint32_t)j;
                if (d >= MIND) {
                    // BWTENC-2: a candidate can change bl only with l >= need (the smallest bl + 1 of the classes its distance fits), and
                    // ends the chain only with l == lim >= need: one byte at need - 1 decides both when need <= lim - the same results
                    const uint32_t need = 1 + std::min(d <= dmax(KS) ? bl[0] : 0xFFFFFFFFu, std::min(d <= dmax(KN) ? bl[1] : 0xFFFFFFFFu, bl[2]));
                    if (need <= lim && b[p + need - 1] != b[(uint32_t)j + need - 1]) { j = prv[(uint32_t)j]; continue; }
                    const uint32_t l = mlen(b, p, (uint32_t)j, lim); if (l >= 1) for (int k = 0; k < 3; ++k) if (d <= dmax(KS + k) && l > bl[k]) { bl[k] = l; bd[k] = d; } if (l == lim && d <= dmax(KS)) break; }
                j = prv[(uint32_t)j]; }
            for (int q = 0; q < 2; ++q) {   // the exact longest earlier matches; a distance below 33 lifted to its first multiple >= 33
                const int32_t c = q ? sc2[p] : sc1[p]; if (c < 0) continue; uint32_t d = p - (uint32_t)c;
                if (d < MIND) { d *= (MIND + d - 1) / d; if (d > p) continue; }
                const uint32_t src = p - d; if (memcmp(b + src, b + p, 4) != 0) continue; const uint32_t l = mlen(b, p, src, lim);
                if (l >= 1) for (int k = 0; k < 3; ++k) if (d <= dmax(KS + k) && (l > bl[k] || (l == bl[k] && d < bd[k]))) { bl[k] = l; bd[k] = d; } }
            for (int k = 1; k < 3; ++k) if (bl[k - 1] > bl[k]) { bl[k] = bl[k - 1]; bd[k] = bd[k - 1]; }
            for (int k = 0; k < 3; ++k) { len[k][p - c0] = (uint16_t)bl[k]; dist[k][p - c0] = bd[k]; } } }
};

// ---- Huffman (lengths <= 11, canonical, bit-reversed, 4 sub-streams) ----
struct BW { std::vector<uint8_t> b; uint64_t acc = 0; int n = 0;
    void put(uint32_t v, int k) { acc |= (uint64_t)v << n; n += k; while (n >= 8) { b.push_back((uint8_t)acc); acc >>= 8; n -= 8; } }
    void end() { if (n) b.push_back((uint8_t)acc); acc = 0; n = 0; for (int i = 0; i < 8; ++i) b.push_back(0); } };
inline void huff_len(const uint64_t* f, int* L, int maxl) {
    int nz = 0; for (int i = 0; i < 256; ++i) { L[i] = 0; nz += f[i] != 0; } if (!nz) return; if (nz == 1) { for (int i = 0; i < 256; ++i) if (f[i]) L[i] = 1; return; }
    for (int sc = 0;; ++sc) { struct N { uint64_t w; int a, b; }; std::vector<N> nd;
        std::priority_queue<std::pair<uint64_t, int>, std::vector<std::pair<uint64_t, int>>, std::greater<std::pair<uint64_t, int>>> q;
        for (int i = 0; i < 256; ++i) if (f[i]) { nd.push_back({(f[i] >> sc) + 1, -1 - i, -1}); q.push({nd.back().w, (int)nd.size() - 1}); }
        while (q.size() > 1) { auto x = q.top(); q.pop(); auto y = q.top(); q.pop(); nd.push_back({x.first + y.first, x.second, y.second}); q.push({x.first + y.first, (int)nd.size() - 1}); }
        int mx = 0; std::vector<std::pair<int, int>> st{{(int)nd.size() - 1, 0}};
        while (!st.empty()) { const auto kd = st.back(); st.pop_back(); const int k = kd.first, d = kd.second;
            if (nd[k].b == -1) { L[-1 - nd[k].a] = d; mx = std::max(mx, d); continue; } st.push_back({nd[k].a, d + 1}); st.push_back({nd[k].b, d + 1}); }
        if (mx <= maxl) return; } }
inline uint32_t rev(uint32_t v) { uint32_t r = 0; for (uint32_t k = 0; k < HL; ++k) r |= ((v >> k) & 1) << (HL - 1 - k); return r; }
inline void huff_codes(const int* L, uint32_t* C) {   // canonical codes, bit-reversed (the decoder peeks the low bits); lengths 1..HL
    int cnt[16] = {0}; for (int a = 0; a < 256; ++a) cnt[L[a]]++; cnt[0] = 0; uint32_t nx[16] = {0}, c = 0;
    for (int l = 1; l <= (int)HL; ++l) { nx[l] = c; c = (c + cnt[l]) << 1; }
    for (int a = 0; a < 256; ++a) if (L[a]) { const uint32_t code = nx[L[a]]++; C[a] = rev(code << (HL - L[a])); } }
inline std::vector<uint8_t> huff_enc(const uint8_t* s, uint32_t n) {   // 128 B of 4-bit lengths, 3 x u24 sizes of sub-streams 0..2, the 4 sub-streams
    uint64_t f[256] = {0}; for (uint32_t i = 0; i < n; ++i) f[s[i]]++; int L[256]; huff_len(f, L, HL); uint32_t C[256] = {0}; huff_codes(L, C);
    std::vector<uint8_t> o(128, 0); for (int a = 0; a < 256; ++a) o[a >> 1] |= (uint8_t)(L[a] << ((a & 1) * 4));
    const uint32_t q = (n + 3) / 4; BW w[4];
    for (int j = 0; j < 4; ++j) { const uint32_t lo = std::min(n, j * q), hi = std::min(n, lo + q); for (uint32_t i = lo; i < hi; ++i) w[j].put(C[s[i]], L[s[i]]); w[j].end(); }
    for (int j = 0; j < 3; ++j) put24(o, (uint32_t)w[j].b.size());
    for (int j = 0; j < 4; ++j) o.insert(o.end(), w[j].b.begin(), w[j].b.end());
    return o; }
inline void put_stream(std::vector<uint8_t>& o, const std::vector<uint8_t>& s) {   // Huffman when it is not 64+ bytes above raw
    uint8_t m = 0; std::vector<uint8_t> h; if (!s.empty()) { h = huff_enc(s.data(), (uint32_t)s.size()); m = h.size() >= s.size() + 64 ? 0 : 1; }
    const std::vector<uint8_t>& best = m ? h : s; o.push_back(m); put24(o, (uint32_t)best.size()); o.insert(o.end(), best.begin(), best.end()); }
inline uint64_t scratch_need(uint32_t tc, uint32_t lc, uint32_t c0, uint32_t c1, uint32_t c2) {   // decoder buffers of one E block
    return (uint64_t)tc + 64 + lc + 192 + std::max(c0, tc) + 64 + std::max(c1, tc) + 64 + std::max(c2, tc) + 64; }

// ---- encoder: one frame of n <= 16 MiB bytes -> out (version byte included). false: libsais failed. need: the largest E block's scratch
inline bool encode_frame(const uint8_t* src, uint32_t n, std::vector<uint8_t>& out, uint64_t& need) {
    std::vector<uint8_t> b(src, src + n), fl;
    for (uint32_t o = 0; o < n || (n == 0 && o == 0); o += CHUNK) {
        const uint32_t k = std::min(n - o, CHUNK); const uint8_t f = n ? probe(b.data() + o, k) : 0; fl.push_back(f);
        if (f == 1) e8_fwd(b.data() + o, k); else if (f >= 2) d_fwd(b.data() + o, k, f - 1u); if (n == 0) break; }
    b.resize((size_t)n + 16, 0);
    out.clear(); out.push_back(FRAME_VERSION); for (int i = 0; i < 7; ++i) out.push_back((uint8_t)((uint64_t)n >> (8 * i)));
    out.push_back(0x80 | 0x40 | 0x20 | TABLE_ID); uint8_t h4[4]; wr32(h4, (uint32_t)fl.size()); out.insert(out.end(), h4, h4 + 4); out.insert(out.end(), fl.begin(), fl.end()); out.push_back((uint8_t)FRAME_LOG);
    // table entries grouped by (kind, lit) ascending, lengths ascending (the parse's relaxation order)
    struct G { int kind; uint32_t lit; std::vector<std::pair<uint32_t, uint8_t>> v; }; std::vector<G> gs;
    { std::vector<std::pair<std::pair<int, uint32_t>, std::pair<uint32_t, uint8_t>>> all; for (int e = 0; e < 256; ++e) all.push_back({{TAB[e].kind, TAB[e].lit}, {TAB[e].len, (uint8_t)e}});
      std::sort(all.begin(), all.end()); for (auto& x : all) { if (gs.empty() || gs.back().kind != x.first.first || gs.back().lit != x.first.second) gs.push_back({x.first.first, x.first.second, {}}); gs.back().v.push_back(x.second); } }
    struct FG { int kind; uint32_t lit, n; int64_t add; uint32_t len[64]; uint8_t e[64]; }; std::vector<FG> fgs;   // BWTENC-2: gs, flat
    for (const G& g : gs) { FG f{}; f.kind = g.kind; f.lit = g.lit; f.n = (uint32_t)g.v.size(); f.add = 64 * (1 + (int64_t)g.lit) + 1 + 64 * offb(g.kind);
        if (f.n > 64) return false; for (uint32_t i = 0; i < f.n; ++i) { f.len[i] = g.v[i].first; f.e[i] = g.v[i].second; } fgs.push_back(f); }
    std::vector<uint32_t> kr_r, kr_m;
    Finder fd(b.data(), n); if (!fd.sa()) return false;
    std::vector<uint16_t> fln[3]; std::vector<uint32_t> fdst[3]; std::vector<int64_t> cost; std::vector<uint32_t> from, rep_at, dist_at; std::vector<uint8_t> ent; uint32_t rep = 0;
    const int64_t U = 64, TP = 1; need = 0;
    std::vector<uint8_t> sc, sl, s0, s1, s2;
    for (uint32_t c0 = 0; c0 < n || (n == 0 && c0 == 0); c0 += CHUNK) {
        const uint32_t c1 = std::min(n, c0 + CHUNK), m = c1 - c0; const uint32_t lim = n > SUF ? std::min<uint32_t>(m, n - SUF > c0 ? n - SUF - c0 : 0) : 0;   // tokens end <= n - 32
        fd.run(c0, c1, fln, fdst);
        cost.assign(m + 1, INT64_MAX); from.assign(m + 1, 0); rep_at.assign(m + 1, 0); dist_at.assign(m + 1, 0); ent.assign(m + 1, 0); cost[0] = 0; rep_at[0] = rep;
        // BWTENC-2: the relaxation as before - groups in (kind, lit) order, lengths ascending, strict < (the first of equal costs
        // stays) - over flat tables and raw pointers; a rep match's length depends on p and r alone (the cap lim - p on p), so it is
        // kept per p for the last r asked. The same costs, the same choices, the same frame bytes.
        int64_t* const C = cost.data(); uint32_t* const FR = from.data(); uint32_t* const RA = rep_at.data(); uint32_t* const DA = dist_at.data(); uint8_t* const EN = ent.data();
        kr_r.assign(m + 1, 0); kr_m.assign(m + 1, 0);
        for (uint32_t k = 0; k < lim; ++k) {
            if (C[k] == INT64_MAX) continue; const int64_t ck = C[k]; const uint32_t r = RA[k];
            for (const FG& g : fgs) {
                const uint32_t p = k + g.lit; if (p > lim) continue;
                if (g.kind == KL) { const int64_t base = ck + g.add; if (base < C[p]) { C[p] = base; FR[p] = k; EN[p] = g.e[0]; RA[p] = r; DA[p] = 0; } continue; }
                uint32_t M, d;
                if (g.kind == KR) { if (!r || r > c0 + p) continue; d = r;
                    if (kr_r[p] == r) M = kr_m[p]; else { M = mlen(b.data(), c0 + p, c0 + p - r, std::min<uint32_t>(MAXLEN, lim - p)); kr_r[p] = r; kr_m[p] = M; } }
                else { const int q = g.kind - KS;
#ifndef AX_DENSE_NO_EDGE_GUARD
                    if (p >= m) continue;   // DENSE-OOB-1: p == lim == m leaves no length (lim - p = 0); fln/fdst hold m entries
#endif
                    M = std::min<uint32_t>(fln[q][p], lim - p); d = fdst[q][p]; }
                const int64_t cb = ck + g.add; int64_t* const Cp = C + p;
                for (uint32_t i = 0; i < g.n && g.len[i] <= M; ++i) { const uint32_t L = g.len[i]; if (cb < Cp[L]) { const uint32_t j = p + L; Cp[L] = cb; FR[j] = k; EN[j] = g.e[i]; RA[j] = d; DA[j] = d; } } } }
        uint32_t best = 0; int64_t bc = INT64_MAX; for (uint32_t k = 0; k <= lim; ++k) if (cost[k] != INT64_MAX && cost[k] + U * (int64_t)(m - k) < bc) { bc = cost[k] + U * (int64_t)(m - k); best = k; }
        std::vector<std::pair<uint8_t, uint32_t>> path; for (uint32_t k = best; k > 0; k = from[k]) path.push_back({ent[k], dist_at[k]}); std::reverse(path.begin(), path.end());
        // E blocks: cut after the token that brings the block to >= 256 KiB of output (not after the chunk's last token); the chunk's
        // trailing literals go to its last E block
        uint32_t pos = 0; uint64_t blk_out = 0;
        auto flush = [&](bool last) {
            if (last) { const uint32_t tr = m - pos; sl.insert(sl.end(), b.data() + c0 + pos, b.data() + c0 + m); pos = m; blk_out += tr; }
            put24(out, (uint32_t)blk_out); put24(out, (uint32_t)sc.size()); put24(out, (uint32_t)sl.size()); put24(out, (uint32_t)s0.size()); put24(out, (uint32_t)s1.size()); put24(out, (uint32_t)s2.size());
            need = std::max(need, scratch_need((uint32_t)sc.size(), (uint32_t)sl.size(), (uint32_t)s0.size(), (uint32_t)s1.size(), (uint32_t)s2.size()));
            put_stream(out, sc); put_stream(out, sl); put_stream(out, s0); put_stream(out, s1); put_stream(out, s2);
            blk_out = 0; sc.clear(); sl.clear(); s0.clear(); s1.clear(); s2.clear(); };
        for (size_t t = 0; t < path.size(); ++t) {
            const Ent& e = TAB[path[t].first]; sc.push_back(path[t].first);
            sl.insert(sl.end(), b.data() + c0 + pos, b.data() + c0 + pos + e.lit); pos += e.lit;
            if (e.len) { if (e.kind != KR) { const uint32_t v = path[t].second - MIND; const int ob = offb(e.kind); s0.push_back((uint8_t)v); if (ob >= 2) s1.push_back((uint8_t)(v >> 8)); if (ob >= 3) s2.push_back((uint8_t)(v >> 16)); rep = path[t].second; } pos += e.len; }
            blk_out += e.lit + e.len;
            if (blk_out >= EBLK && t + 1 < path.size()) flush(false); }
        if (best) rep = rep_at[best];
        flush(true);
        if (n == 0) break; }
    return true; }

// ---- decoder ----
struct PE { uint16_t lit, len; uint8_t i0, i1, i2; uint32_t mask, rmask; };   // per command: literal / copy lengths, offset-stream steps, offset mask, ~0 = keeps the repeat distance
inline const PE* ptab() {
    static const std::vector<PE> t = [] { std::vector<PE> v(256); for (int c = 0; c < 256; ++c) { const int ob = offb(TAB[c].kind);
        v[c] = {TAB[c].lit, TAB[c].len, (uint8_t)(ob >= 1), (uint8_t)(ob >= 2), (uint8_t)(ob >= 3), ob == 0 ? 0u : ob == 1 ? 0xFFu : ob == 2 ? 0xFFFFu : 0xFFFFFFu, ob == 0 ? ~0u : 0u}; } return v; }();
    return t.data(); }
// DENSEL-PATH-1: the same table for the batched loop, two 8-byte halves. nz: the command copies; big: more than one 32-byte store for a part;
// mn: 33 for a new distance, 0 for the repeat distance (d = (r & rm) + offset + mn)
struct FA { uint8_t lit, i0, i1, i2; uint16_t len; uint8_t mn, fl; }; struct FB { uint32_t mask, rm; }; struct FT { FA a[256]; FB b[256]; };
inline const FT* ftab() { static const FT t = [] { FT v; for (int c = 0; c < 256; ++c) { const PE& e = ptab()[c]; v.a[c] = {(uint8_t)e.lit, e.i0, e.i1, e.i2, e.len, (uint8_t)(e.rmask ? 0 : MIND), (uint8_t)((e.len != 0) | ((e.lit > 32 || e.len > 32) << 1))}; v.b[c] = {e.mask, e.rmask}; } return v; }(); return &t; }
// the decoding table of a complete code (or of one symbol of length 1): tab[bits] = symbol << 8 | length, every entry of 2^HL written. cnt[l]: symbols of
// length l. Built by doubling: the codes of length l, bit-reversed, fill a table of 2^l entries, which is copied behind itself when l grows (the way of
// libdeflate; own code). The code after `c` in canonical order, reversed: the highest 0 bit below the length is set, the bits above it cleared.
inline void huff_table(const uint8_t* L, const uint32_t* cnt, uint32_t nz, uint16_t* tab) {
    if (nz == 1) { uint32_t a = 0; while (!L[a]) ++a; for (uint32_t r = 0; r < (1u << HL); ++r) tab[r] = (uint16_t)(a << 8 | 1); return; }
    uint32_t at[HL + 2]; at[1] = 0; for (uint32_t l = 1; l <= HL; ++l) at[l + 1] = at[l] + cnt[l];
    uint8_t sy[256 + 1]; { uint32_t w[HL + 1]; w[0] = 256; for (uint32_t l = 1; l <= HL; ++l) w[l] = at[l]; for (uint32_t a = 0; a < 256; ++a) { const uint32_t l = L[a]; sy[w[l]] = (uint8_t)a; w[l] += l != 0; } }
    uint32_t c = 0, k = 0; tab[0] = 0;
    for (uint32_t l = 1; l <= HL; ++l) { const uint32_t h = 1u << (l - 1); memcpy(tab + h, tab, h * sizeof *tab);   // the table of l - 1 bits, twice
        for (const uint32_t e = at[l + 1]; k < e; ++k) { tab[c] = (uint16_t)((uint32_t)sy[k] << 8 | l); const uint32_t z = c ^ (2 * h - 1); if (!z) continue; const uint32_t b = 1u << (31 - __builtin_clz(z)); c = (c & (b - 1)) | b; } } }
// one Huffman stream of n symbols; ae = end of the frame (the bit reader never reads past it)
inline bool huff_dec(const uint8_t* p, uint32_t psz, uint8_t* out, uint32_t n, const uint8_t* ae, uint16_t* tab) {
#ifndef AX_DENSE_REF
    if (psz < 137) return false; uint8_t L[256]; uint32_t cnt[16] = {0}; for (int a = 0; a < 128; ++a) { const uint32_t x = p[a]; L[2 * a] = x & 15; L[2 * a + 1] = (uint8_t)(x >> 4); ++cnt[x & 15]; ++cnt[x >> 4]; }
    { static_assert(HL == 11, "the lengths refused below"); uint32_t kr = 0; for (uint32_t l = 1; l <= HL; ++l) kr += cnt[l] << (HL - l);
      const uint32_t nz = 256 - cnt[0]; if (cnt[12] | cnt[13] | cnt[14] | cnt[15] || !(kr == (1u << HL) || (nz == 1 && kr == (1u << (HL - 1))))) return false;
      huff_table(L, cnt, nz, tab); }   // symbol high, length low: a shift takes the count as it is
#else   // the plain construction (until 2.14.0)
    if (psz < 137) return false; int L[256]; for (int a = 0; a < 256; ++a) L[a] = (p[a >> 1] >> ((a & 1) * 4)) & 15;
    { uint64_t kr = 0; int nz = 0; for (int a = 0; a < 256; ++a) if (L[a]) { if (L[a] > (int)HL) return false; kr += 1ull << (HL - L[a]); ++nz; }
      if (!(kr == (1ull << HL) || (nz == 1 && kr == (1ull << (HL - 1))))) return false; }
    uint32_t C[256] = {0}; huff_codes(L, C);   // a complete code writes every entry of tab; one symbol of length 1 writes the even ones
    int nz = 0; for (int a = 0; a < 256; ++a) if (L[a]) { ++nz; for (uint32_t r = C[a]; r < (1u << HL); r += 1u << L[a]) tab[r] = (uint16_t)(a << 8 | L[a]); }   // symbol high, length low: a shift takes the count as it is
    if (nz == 1) for (uint32_t r = 1; r < (1u << HL); r += 2) tab[r] = tab[r ^ 1];
#endif
    const uint32_t s0 = get24(p + 128), s1 = get24(p + 131), s2 = get24(p + 134);
    if (s0 < 8 || s1 < 8 || s2 < 8 || (uint64_t)137 + s0 + s1 + s2 + 8 > psz) return false;   // each sub-stream holds its 8 pad bytes
    const uint8_t* b0 = p + 137; const uint8_t* b1 = b0 + s0; const uint8_t* b2 = b1 + s1; const uint8_t* b3 = b2 + s2; const uint8_t* e3 = p + psz;
    const uint32_t q = (n + 3) / 4, n0 = std::min(n, q), n1 = std::min(n - n0, q), n2 = std::min(n - n0 - n1, q), n3 = n - n0 - n1 - n2;
    uint8_t* oo[4] = {out, out + n0, out + n0 + n1, out + n0 + n1 + n2}; const uint32_t nn[4] = {n0, n1, n2, n3};
    const uint8_t* st[4] = {b0, b1, b2, b3}; const uint8_t* en[4] = {b1 - 8, b2 - 8, b3 - 8, e3 - 8};   // sub-stream ends without their 8 pad bytes
    const uint64_t m = (1u << HL) - 1; const uint32_t nm = std::min(std::min(n0, n1), std::min(n2, n3)); uint32_t i = 0; uint64_t bp[4] = {0, 0, 0, 0};   // bp: bits consumed
    // DENSEL-PATH-1: a word is loaded with its top bit set, so the leading zeros count the bits consumed: no counter per symbol, and at least
    // 56 bits after a refill hold 5 symbols of up to 11. Loads stay 16 bytes below ae; the rest is decoded one symbol at a time below.
#ifndef AX_DENSE_REF
    if (nm >= 5 && ae - p >= 32) { const uint8_t* const PL = ae - 16; const uint64_t TOP = 1ull << 63;
        uint8_t* const o0 = oo[0]; uint8_t* const o1 = oo[1]; uint8_t* const o2 = oo[2]; uint8_t* const o3 = oo[3];   // locals: a byte store may alias oo[]
        const uint8_t *P0 = b0, *P1 = b1, *P2 = b2, *P3 = b3;
#if defined(__riscv) || defined(AX_RV_COPY_TEST)
        // RV27-3: rv64gc has no count of leading zeros (a library call): the bits consumed are summed from the table entries instead - their low 8 bits,
        // 7 + 5 * 11 = 62 at most; the symbols add above them. RV27-2: a refill reads two aligned words where both lie inside the sub-stream (ldw)
        if ((P0 <= PL) & (P1 <= PL) & (P2 <= PL) & (P3 <= PL)) { uint64_t B0 = ld64(P0), B1 = ld64(P1), B2 = ld64(P2), B3 = ld64(P3); uint32_t k0 = 0, k1 = 0, k2 = 0, k3 = 0; (void)TOP;
#define AXDL_HD(B, K, O) { const uint32_t e = tab[B & m]; B >>= e & 63; K += e; O = (uint8_t)(e >> 8); }
#define AXDL_H4(j) AXDL_HD(B0, k0, o0[i + j]) AXDL_HD(B1, k1, o1[i + j]) AXDL_HD(B2, k2, o2[i + j]) AXDL_HD(B3, k3, o3[i + j])
#define AXDL_RF(P, B, K, S, E) { P += (K & 255) >> 3; K &= 7; B = ldw(P, S, E) >> K; }
            for (; i + 5 <= nm && ((P0 <= PL) & (P1 <= PL) & (P2 <= PL) & (P3 <= PL)); i += 5) { AXDL_H4(0) AXDL_H4(1) AXDL_H4(2) AXDL_H4(3) AXDL_H4(4) AXDL_RF(P0, B0, k0, b0, b1) AXDL_RF(P1, B1, k1, b1, b2) AXDL_RF(P2, B2, k2, b2, b3) AXDL_RF(P3, B3, k3, b3, e3) }
#undef AXDL_RF
#undef AXDL_H4
#undef AXDL_HD
            bp[0] = (uint64_t)(P0 - b0) * 8 + (k0 & 255); bp[1] = (uint64_t)(P1 - b1) * 8 + (k1 & 255); bp[2] = (uint64_t)(P2 - b2) * 8 + (k2 & 255); bp[3] = (uint64_t)(P3 - b3) * 8 + (k3 & 255); } }
#else
        if ((P0 <= PL) & (P1 <= PL) & (P2 <= PL) & (P3 <= PL)) { uint64_t B0 = ld64(P0) | TOP, B1 = ld64(P1) | TOP, B2 = ld64(P2) | TOP, B3 = ld64(P3) | TOP;
#define AXDL_HD(B, O) { const uint32_t e = tab[B & m]; B >>= e & 63; O = (uint8_t)(e >> 8); }
#define AXDL_H4(j) AXDL_HD(B0, o0[i + j]) AXDL_HD(B1, o1[i + j]) AXDL_HD(B2, o2[i + j]) AXDL_HD(B3, o3[i + j])
#define AXDL_RF(P, B) { const uint32_t z = (uint32_t)__builtin_clzll(B); P += z >> 3; B = (ld64(P) | TOP) >> (z & 7); }
            // the first words hold 63 bits; every later one at least 56
            for (; i + 5 <= nm && ((P0 <= PL) & (P1 <= PL) & (P2 <= PL) & (P3 <= PL)); i += 5) { AXDL_H4(0) AXDL_H4(1) AXDL_H4(2) AXDL_H4(3) AXDL_H4(4) AXDL_RF(P0, B0) AXDL_RF(P1, B1) AXDL_RF(P2, B2) AXDL_RF(P3, B3) }
#undef AXDL_RF
#undef AXDL_H4
#undef AXDL_HD
            bp[0] = (uint64_t)(P0 - b0) * 8 + (uint64_t)__builtin_clzll(B0); bp[1] = (uint64_t)(P1 - b1) * 8 + (uint64_t)__builtin_clzll(B1);
            bp[2] = (uint64_t)(P2 - b2) * 8 + (uint64_t)__builtin_clzll(B2); bp[3] = (uint64_t)(P3 - b3) * 8 + (uint64_t)__builtin_clzll(B3); } }
#endif
#endif
    for (int j = 0; j < 4; ++j) { uint64_t b = bp[j]; const uint8_t* const s = st[j]; const uint64_t mx = (uint64_t)(en[j] - s) * 8;   // the rest one symbol at a time, bounded reads
        for (uint32_t t = i; t < nn[j]; ++t) { if (b > mx) return false; const uint32_t e = tab[(ld64s(s + (b >> 3), ae) >> (b & 7)) & m]; oo[j][t] = (uint8_t)(e >> 8); b += e & 63; }
        if (b > mx) return false; }   // bits consumed past the sub-stream
    return true; }
inline bool get_stream(const uint8_t*& p, const uint8_t* e, uint8_t* out, uint32_t n, uint16_t* tab) {
    if (e - p < 4) return false; const uint8_t md = p[0]; const uint32_t sz = get24(p + 1); p += 4; if (sz > (uint64_t)(e - p)) return false;
    bool ok;
    if (md == 0) { ok = sz == n; if (ok) memcpy(out, p, n); } else if (md == 1) ok = huff_dec(p, sz, out, n, e, tab); else ok = false;   // modes 0 and 1 only (version 1)
    p += sz; return ok; }
// DENSEL-PATH-1: the filters' inverses 16 bytes at a time with SSSE3 or AArch64 NEON (elsewhere the byte loops) - the same bytes.
// AX_DENSE_REF (verify/repro/dense_dec only) builds this decoder from its plain loops: the reference the fast paths are compared with.
#if (defined(__SSSE3__) || defined(__aarch64__)) && !defined(AX_DENSE_REF)
#if defined(__SSSE3__)
typedef __m128i V16;
inline V16 v_ld(const uint8_t* p) { return _mm_loadu_si128((const __m128i*)p); }
inline void v_st(uint8_t* p, V16 v) { _mm_storeu_si128((__m128i*)p, v); }
inline V16 v_add(V16 a, V16 b) { return _mm_add_epi8(a, b); }
template <int N> inline V16 v_sl(V16 a) { return _mm_slli_si128(a, N); }
inline V16 v_tbl(V16 a, V16 t) { return _mm_shuffle_epi8(a, t); }
inline uint32_t v_e8(const uint8_t* p) { return (uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_and_si128(v_ld(p), _mm_set1_epi8((char)0xFE)), _mm_set1_epi8((char)0xE8))); }
#else
typedef uint8x16_t V16;
inline V16 v_ld(const uint8_t* p) { return vld1q_u8(p); }
inline void v_st(uint8_t* p, V16 v) { vst1q_u8(p, v); }
inline V16 v_add(V16 a, V16 b) { return vaddq_u8(a, b); }
template <int N> inline V16 v_sl(V16 a) { return vextq_u8(vdupq_n_u8(0), a, 16 - N); }
inline V16 v_tbl(V16 a, V16 t) { return vqtbl1q_u8(a, t); }
inline uint32_t v_e8(const uint8_t* p) { static const uint8_t W[16] = {1, 2, 4, 8, 16, 32, 64, 128, 1, 2, 4, 8, 16, 32, 64, 128};
    const uint8x16_t x = vandq_u8(vceqq_u8(vandq_u8(vld1q_u8(p), vdupq_n_u8(0xFE)), vdupq_n_u8(0xE8)), vld1q_u8(W)); return (uint32_t)vaddv_u8(vget_low_u8(x)) | (uint32_t)vaddv_u8(vget_high_u8(x)) << 8; }
#endif
inline void d_inv(uint8_t* q, uint32_t k, uint32_t s) {   // q[i] += q[i - s], s = 1..4: prefix sums of stride s inside a vector + the last s sums carried on
    uint32_t i = s; if (k < 32 + s) { for (; i < k; ++i) q[i] = (uint8_t)(q[i] + q[i - s]); return; }
    const uint32_t st = s == 3 ? 15 : 16; uint8_t rp[16], tail[16]; for (uint32_t j = 0; j < 16; ++j) { rp[j] = (uint8_t)(st - s + j % s); tail[j] = (uint8_t)(j % s); }
    const V16 R = v_ld(rp); V16 c = v_tbl(v_ld(q), v_ld(tail));
    for (; i + 16 <= k; i += st) { V16 x = v_ld(q + i);
        if (s == 1) { x = v_add(x, v_sl<1>(x)); x = v_add(x, v_sl<2>(x)); x = v_add(x, v_sl<4>(x)); x = v_add(x, v_sl<8>(x)); }
        else if (s == 2) { x = v_add(x, v_sl<2>(x)); x = v_add(x, v_sl<4>(x)); x = v_add(x, v_sl<8>(x)); }
        else if (s == 4) { x = v_add(x, v_sl<4>(x)); x = v_add(x, v_sl<8>(x)); }
        else { x = v_add(x, v_sl<3>(x)); x = v_add(x, v_sl<6>(x)); x = v_add(x, v_sl<12>(x)); }
        x = v_add(x, c); const uint8_t keep = q[i + 15]; v_st(q + i, x); if (st == 15) q[i + 15] = keep;
        c = v_tbl(x, R); }
    for (; i < k; ++i) q[i] = (uint8_t)(q[i] + q[i - s]); }
inline void e8_inv(uint8_t* q, uint32_t k) {   // opcodes found 16 positions at a time; the 4 bytes after a found opcode are data, not opcodes
    uint32_t i = 0, busy = 0;                  // busy: positions below it are used. The next 16 are looked at before this block's writes: only
    if (k >= 48) { uint32_t m = v_e8(q);       // bytes below busy change under them, and those are masked out (no load waits for a store)
        for (; i + 37 <= k; i += 16) { const uint32_t nx = v_e8(q + i + 16); if (busy > i) m &= ~0u << (busy - i);   // busy - i <= 4
            while (m) { const uint32_t p = i + (uint32_t)__builtin_ctz(m); wr32(q + p + 1, rd32(q + p + 1) - (p + 5)); busy = p + 5; m &= busy - i >= 16 ? 0u : ~0u << (busy - i); }
            m = nx; } }
    for (i = std::max(i, busy); i + 5 <= k;) { if ((q[i] & 0xFE) == 0xE8) { wr32(q + i + 1, rd32(q + i + 1) - (i + 5)); i += 5; } else ++i; } }
#else
inline void d_inv(uint8_t* q, uint32_t k, uint32_t s) { for (uint32_t i = s; i < k; ++i) q[i] = (uint8_t)(q[i] + q[i - s]); }
inline void e8_inv(uint8_t* q, uint32_t k) { for (uint32_t i = 0; i + 5 <= k;) { if ((q[i] & 0xFE) == 0xE8) { wr32(q + i + 1, rd32(q + i + 1) - (i + 5)); i += 5; } else ++i; } }
#endif
inline void unfilter(uint8_t* b, uint64_t n, const uint8_t* fl) {
    for (uint64_t o = 0, c = 0; o < n; o += CHUNK, ++c) { const uint32_t k = (uint32_t)std::min<uint64_t>(n - o, CHUNK); const uint8_t f = fl[c];
        if (f == 1) e8_inv(b + o, k); else if (f >= 2) d_inv(b + o, k, f - 1u); } }
#if defined(AX_RV_COPY)
// RV27-5: decode_frame's command loops on RISC-V, one choice of the form per E block. RV: copies by length in steps of 16 bytes with ld / sd (a match
// source ends at w - d + 32 <= w - 1, d >= 33: written before it is read, as with 32 bytes at once); else 32 bytes by memcpy, a call. A function of its own
// with the cursors as locals: byte stores may alias whatever is reached through a pointer; noinline: inside decode_frame it ran out of registers. wl: out + lim. false: a source before the frame
struct RvCur { const uint8_t *cs, *li, *q0, *q1, *q2; uint8_t* w; uint32_t rr; };
template <bool RV> __attribute__((noinline)) static bool rv_cmds(RvCur& cur, const uint8_t* const ct, const uint8_t* const le, uint8_t* const ob, uint8_t* const wl, const FT* const FTB) {
    const uint8_t *cs = cur.cs, *li = cur.li, *q0 = cur.q0, *q1 = cur.q1, *q2 = cur.q2; uint8_t* w = cur.w; uint32_t rr = cur.rr;
    const auto c32 = [](uint8_t* a, const uint8_t* b) { if constexpr (RV) axrv::cp32(a, b); else cp32(a, b); };
    const auto upto32 = [](uint8_t* a, const uint8_t* b, uint32_t n) { if constexpr (RV) { axrv::cp16(a, b); if (n > 16) axrv::cp16(a + 16, b + 16); } else { (void)n; cp32(a, b); } };
    while (cs != ct) { const uint64_t nb = std::min<uint64_t>(std::min<uint64_t>((uint64_t)(ct - cs), w <= wl ? (uint64_t)(wl - w) / 1152 : 0), (uint64_t)(le - li) / 128);
        if (nb < 8) break; const uint8_t* const ce = cs + nb;
        do { const uint32_t c = *cs++; const FA& A = FTB->a[c]; const FB& Bm = FTB->b[c];
            const uint32_t v = ((uint32_t)q0[0] | (uint32_t)q1[0] << 8 | (uint32_t)q2[0] << 16) & Bm.mask; const uint32_t L = A.lit, n = A.len, fl = A.fl; q0 += A.i0; q1 += A.i1; q2 += A.i2;
            const uint32_t d = (rr & Bm.rm) + v + A.mn; rr = d;
            if (__builtin_expect(fl & 2, 0)) { for (uint32_t k = 0; k < L; k += 32) c32(w + k, li + k); w += L; li += L; if ((uint64_t)d - (fl & 1) >= (uint64_t)(w - ob)) return false;
                const uint8_t* const sp = w - d; for (uint32_t k = 0; k < n; k += 32) c32(w + k, sp + k); w += n; continue; }
            upto32(w, li, L); w += L; li += L; if (__builtin_expect((uint64_t)d - (fl & 1) >= (uint64_t)(w - ob), 0)) return false;
            upto32(w, w - d, n); w += n; } while (cs != ce); }
    // the commands left near a bound (6 % of silesia.tar's), as in the loop behind the batches in decode_frame: every one checked
    for (; cs != ct; ++cs) { const FA& A = FTB->a[*cs]; const FB& Bm = FTB->b[*cs]; const uint32_t L = A.lit, n = A.len;
        if (((uint64_t)(w - ob) + L + n > (uint64_t)(wl - ob)) | (L > (uint64_t)(le - li))) return false;   // the token ends <= n - 32: its 32-byte writes stay below n
        for (uint32_t k = 0; k < L; k += 32) c32(w + k, li + k); w += L; li += L;
        const uint32_t v = ((uint32_t)q0[0] | (uint32_t)q1[0] << 8 | (uint32_t)q2[0] << 16) & Bm.mask; q0 += A.i0; q1 += A.i1; q2 += A.i2; const uint32_t d = (rr & Bm.rm) + v + A.mn; rr = d;
        if (n != 0 && (uint64_t)d - 1 >= (uint64_t)(w - ob)) return false;   // the source inside the frame, before the copy reads
        if (n) { const uint8_t* const sp = w - d; for (uint32_t k = 0; k < n; k += 32) c32(w + k, sp + k); w += n; } }
    cur = {cs, li, q0, q1, q2, w, rr}; return true; }
#endif
// frame [f, f + fsz) -> exactly n bytes at out (n: the size the container expects). scratch_max: largest decoder buffer set of one E block.
// work: the caller's buffer for the E-block streams, kept over the frames one thread decodes (none: a buffer of this call).
// dig (with xxh): FORMAT_DENSE 2.1 - the XXH3-64 of the list of the E blocks' XXH3-64 (their output before the inverse filters, taken while it is
// still in the cache) and the filter bytes; the caller compares it (header version 9)
// 0 ok, -2 refused, -3 allocation failed
typedef uint64_t (*XxhFn)(const void*, size_t);
inline int decode_frame(const uint8_t* f, size_t fsz, uint8_t* out, uint64_t n, uint64_t scratch_max, std::vector<uint8_t>* work = nullptr, XxhFn xxh = nullptr, uint64_t* dig = nullptr) try {
    if (fsz < 9 || f[0] != FRAME_VERSION) return -2;
    uint64_t hn = 0; for (int i = 0; i < 7; ++i) hn |= (uint64_t)f[1 + i] << (8 * i);
    const uint8_t fls = f[8]; if (hn != n || n > FRAME_MAX || (fls & 0xBF) != (0xA0 | TABLE_ID)) return -2;
    const uint8_t* p = f + 9; const uint8_t* e = f + fsz; const uint8_t* fl = nullptr;
    if (fls & 0x40) { if (e - p < 4) return -2; const uint32_t nf = rd32(p); p += 4;
        if ((uint64_t)nf != std::max<uint64_t>(1, (n + CHUNK - 1) / CHUNK) || nf > (uint64_t)(e - p)) return -2;
        for (uint32_t c = 0; c < nf; ++c) if (p[c] > 5) return -2; fl = p; p += nf; }
    if (p >= e || *p++ != FRAME_LOG) return -2;   // 24 only: a frame is one window (FORMAT_DENSE 4.2)
    const PE* TP = ptab(); const uint64_t lim = n >= SUF ? n - SUF : 0; uint64_t op = 0; uint32_t rep = 0;
    std::vector<uint8_t> own; std::vector<uint8_t>& scr = work ? *work : own; std::vector<uint16_t> tab(1u << HL); std::vector<uint8_t> hl;
    do {   // at least one block (n = 0: exactly one empty block)
        if (e - p < 18) return -2;
        const uint32_t bo = get24(p), tc = get24(p + 3), lc = get24(p + 6), c0 = get24(p + 9), c1 = get24(p + 12), c2 = get24(p + 15); p += 18;
        if (op + bo > n || tc > bo || lc > bo || c0 > tc || c1 > tc || c2 > tc) return -2;
        const uint64_t need = scratch_need(tc, lc, c0, c1, c2); if (need > scratch_max) return -2;   // before the buffers
        if (scr.size() < need) { scr.clear(); scr.resize((size_t)std::min<uint64_t>(scratch_max, std::max<uint64_t>(need, 2 * (uint64_t)scr.capacity()))); }   // grown without copying
        // each offset buffer holds max(ck, tc) + 64 bytes: a bad block may step its cursor once per token, inside the buffer (the bytes
        // past ck are left from earlier blocks; such a block is refused by the cursor check after the loop)
        uint8_t* sc = scr.data(); uint8_t* sl = sc + tc + 64; uint8_t* q0 = sl + lc + 192; uint8_t* q1 = q0 + std::max(c0, tc) + 64; uint8_t* q2 = q1 + std::max(c1, tc) + 64;
        uint8_t* const q0s = q0; uint8_t* const q1s = q1; uint8_t* const q2s = q2;
        if (!get_stream(p, e, sc, tc, tab.data()) || !get_stream(p, e, sl, lc, tab.data()) || !get_stream(p, e, q0, c0, tab.data()) || !get_stream(p, e, q1, c1, tab.data()) || !get_stream(p, e, q2, c2, tab.data())) return -2;
        const uint8_t* li = sl; const uint8_t* const le = sl + lc; const uint64_t end = op + bo;
        uint64_t o = op; uint32_t r = rep;
        uint32_t t = 0;
        // DENSEL-PATH-1: batches of commands whose worst case (128 literals + 1024 copied each) fits both bounds need one check per batch;
        // the distance is still checked before every copy reads. The loop below takes the commands that are left near a bound.
#ifndef AX_DENSE_REF
        { const FT* const FTB = ftab(); uint8_t* const ob = out; uint8_t* w = out + o; uint32_t rr = r; bool bad = false;
#if defined(AX_RV_COPY)
          RvCur c{sc + t, li, q0, q1, q2, w, rr}; bad = !(axrv::fast() ? rv_cmds<true>(c, sc + tc, le, ob, out + lim, FTB) : rv_cmds<false>(c, sc + tc, le, ob, out + lim, FTB)); if (bad) return -2;
          t = (uint32_t)(c.cs - sc); li = c.li; q0 = sc + (c.q0 - sc); q1 = sc + (c.q1 - sc); q2 = sc + (c.q2 - sc); w = c.w; rr = c.rr;
#else
          while (t < tc) { const uint64_t room = lim - (uint64_t)(w - out), nb = std::min<uint64_t>(std::min<uint64_t>(tc - t, (uint64_t)(w - out) <= lim ? room / 1152 : 0), (uint64_t)(le - li) / 128);
            if (nb < 8) break; const uint8_t* cs = sc + t; const uint8_t* const ce = cs + nb; t += (uint32_t)nb;
            do { const uint32_t c = *cs++; const FA& A = FTB->a[c]; const FB& Bm = FTB->b[c];
                cp32(w, li); const uint32_t v = ((uint32_t)q0[0] | (uint32_t)q1[0] << 8 | (uint32_t)q2[0] << 16) & Bm.mask; const uint32_t L = A.lit, fl = A.fl; q0 += A.i0; q1 += A.i1; q2 += A.i2;
                const uint32_t d = (rr & Bm.rm) + v + A.mn; rr = d;
                if (__builtin_expect(fl & 2, 0)) { for (uint32_t k = 32; k < L; k += 32) cp32(w + k, li + k); w += L; li += L; if ((uint64_t)d - (fl & 1) >= (uint64_t)(w - ob)) { bad = true; break; }
                    const uint8_t* sp = w - d; for (uint32_t k = 0; k < A.len; k += 32) cp32(w + k, sp + k); w += A.len; continue; }
                w += L; li += L; if (__builtin_expect((uint64_t)d - (fl & 1) >= (uint64_t)(w - ob), 0)) { bad = true; break; }
                cp32(w, w - d); w += A.len; } while (cs != ce);
            if (bad) return -2; }
#endif
          o = (uint64_t)(w - out); r = rr; }
#endif
        for (; t < tc; ++t) { const PE en = TP[sc[t]];
            if ((o + en.lit + en.len > lim) | (en.lit > (uint64_t)(le - li))) return -2;   // the token ends <= n - 32: its 32-byte writes stay below n
            cp32(out + o, li); if (__builtin_expect(en.lit > 32, 0)) for (uint32_t k = 32; k < en.lit; k += 32) cp32(out + o + k, li + k);
            li += en.lit; o += en.lit;
            const uint32_t v = ((uint32_t)q0[0] | (uint32_t)q1[0] << 8 | (uint32_t)q2[0] << 16) & en.mask; q0 += en.i0; q1 += en.i1; q2 += en.i2;
            const uint32_t d = (r & en.rmask) | ((MIND + v) & ~en.rmask); r = d;
            if (en.len != 0 && (uint64_t)(d - 1) >= o) return -2;   // the source inside the frame, before the copy reads
            uint8_t* dst = out + o; const uint8_t* srcp = dst - d;
            cp32(dst, srcp); if (__builtin_expect(en.len > 32, 0)) for (uint32_t k = 32; k < en.len; k += 32) cp32(dst + k, srcp + k);
            o += en.len; }
        if (q0 != q0s + c0 || q1 != q1s + c1 || q2 != q2s + c2) return -2;
        const uint64_t tr = (uint64_t)(le - li); if (o + tr != end) return -2;
        memcpy(out + o, li, (size_t)tr); rep = r;
        if (xxh) { const uint64_t h = xxh(out + op, (size_t)bo); for (int i = 0; i < 8; ++i) hl.push_back((uint8_t)(h >> (8 * i))); }
        op = end;
    } while (op < n);
    if (p != e) return -2;
    if (xxh) { if (fl) hl.insert(hl.end(), fl, fl + std::max<uint64_t>(1, (n + CHUNK - 1) / CHUNK)); *dig = xxh(hl.data(), hl.size()); }
    if (fl) unfilter(out, n, fl);
    return 0;
} catch (const std::bad_alloc&) { return -3; }
}   // namespace axdl
