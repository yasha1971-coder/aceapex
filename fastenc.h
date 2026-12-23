// fastenc.h - DENSEL-PATH-1: a fast encoder for the unchanged DENSE-L frame (version 1, table df1). Own code. Research only, not the product.
// Finder: two bucketed hash tables (H4: 4 or 5 bytes, H8: 8 bytes; W1 / W2 newest-first ways), no chains, no suffix array. Parse: greedy or
// lazy (0..2 steps) with the repeat distance first, backward extension, skip acceleration over literals. A match and its literals are cut
// into table commands by a cover table built once (cheapest commands for (kind, literals, length) at fixed prices).
#pragma once
#include "dense/dense_codec.h"
namespace axdf {
using namespace axdl;
struct P { uint32_t hs = 5, b1 = 15, w1 = 4, b2 = 15, w2 = 2, lazy = 1, skip = 7, ins = 1; int32_t minf = 6; };
constexpr int32_t LB = 90, TB = 100;                                    // 1/16 bit: a literal 5.6 bits, a command 6.25 bits
inline int32_t OB(int k) { return k == KS ? 112 : k == KN ? 232 : k == KF ? 328 : 0; }   // offset streams after Huffman
constexpr uint32_t LM = 32, MM = 1024;
struct Cov { std::vector<uint8_t> first[5], aft[5], afk[5]; uint8_t kl[129]; std::vector<int16_t> tc[5]; };          // entry index of the first / a later command; afk: 0 stop, 1 command
inline const Cov& cover() {
    static const Cov C = [] { Cov c; memset(c.kl, 0, sizeof c.kl);
        for (int e = 0; e < 256; e++) if (TAB[e].kind == KL) c.kl[TAB[e].lit] = (uint8_t)e;
        for (int k : {(int)KR, (int)KS, (int)KN, (int)KF}) {
            std::vector<int32_t> f(MM + 1); c.aft[k].assign(MM + 1, 0); c.afk[k].assign(MM + 1, 0);
            for (uint32_t m = 0; m <= MM; m++) { f[m] = (int32_t)m * LB;                // stop: the rest goes back to the parser as literals
                for (int e = 0; e < 256; e++) { const Ent& t = TAB[e]; const uint32_t u = t.lit + t.len; if (!t.len || u > m) continue;
                    int32_t v; if (t.kind == KR) v = TB + t.lit * LB; else if (t.kind == k && !t.lit) v = TB + OB(k); else continue;
                    if (v + f[m - u] < f[m]) { f[m] = v + f[m - u]; c.aft[k][m] = (uint8_t)e; c.afk[k][m] = 1; } } }
            std::vector<int32_t> g((LM + 1) * (MM + 1), INT32_MAX / 2); c.first[k].assign((LM + 1) * (MM + 1), 0);
            for (uint32_t l = 0; l <= LM; l++) for (uint32_t m = 0; m <= MM; m++) { int32_t& G = g[l * (MM + 1) + m]; uint8_t& F = c.first[k][l * (MM + 1) + m];
                for (int e = 0; e < 256; e++) { const Ent& t = TAB[e]; if (t.lit > l) continue; int32_t v;
                    if (t.kind == KL) v = TB + g[(l - t.lit) * (MM + 1) + m]; else if (t.kind == k && t.lit == l && t.len <= m) v = TB + OB(k) + f[m - t.len]; else continue;
                    if (v < G) { G = v; F = (uint8_t)e; } } }
            c.tc[k].assign((LM + 1) * 128, 30000);   // the command price of (literals l, match m < 128) without the literals' and the first offset's own bits
            for (uint32_t l = 0; l <= LM; l++) for (uint32_t m = 1; m < 128; m++) { const int32_t v = g[l * (MM + 1) + m] - OB(k); c.tc[k][l * 128 + m] = (int16_t)std::min(v, 30000); } }
        return c; }();
    return C; }
struct Tabs { std::vector<uint32_t> t1, t2; };
inline uint32_t mlenf(const uint8_t* a, const uint8_t* b, uint32_t lim) { uint32_t l = 0; while (l + 8 <= lim) { const uint64_t x = ld64(a + l) ^ ld64(b + l); if (x) return l + (uint32_t)(__builtin_ctzll(x) >> 3); l += 8; }
    while (l < lim && a[l] == b[l]) ++l; return l; }
// the same bytes as axdl::huff_enc, written with whole-word stores. RAWT: a stream is kept raw when Huffman saves less than RAWT / 1024 of it -
// the decoder copies it instead of decoding (the format allows it; the product keeps Huffman unless it is 64 bytes longer)
static uint32_t RAWT = 0;
inline void put_stream2(std::vector<uint8_t>& o, const std::vector<uint8_t>& sv) {
    const uint32_t n = (uint32_t)sv.size(); const uint8_t* s = sv.data(); if (!n) { o.push_back(0); put24(o, 0); return; }
    uint32_t h[4][256] = {{0}}; uint32_t i = 0; for (; i + 4 <= n; i += 4) { h[0][s[i]]++; h[1][s[i + 1]]++; h[2][s[i + 2]]++; h[3][s[i + 3]]++; } for (; i < n; i++) h[0][s[i]]++;
    uint64_t f[256]; for (int a = 0; a < 256; a++) f[a] = (uint64_t)h[0][a] + h[1][a] + h[2][a] + h[3][a];
    int L[256]; huff_len(f, L, HL); uint32_t C[256] = {0}; huff_codes(L, C); uint32_t e[256]; for (int a = 0; a < 256; a++) e[a] = C[a] | (uint32_t)L[a] << 16;
    const size_t base = o.size(); o.resize(base + 4 + 137 + (size_t)n * 11 / 8 + 128); uint8_t* H = o.data() + base + 4; memset(H, 0, 137);
    for (int a = 0; a < 256; ++a) H[a >> 1] |= (uint8_t)(L[a] << ((a & 1) * 4));
    uint8_t* w = H + 137; const uint32_t q = (n + 3) / 4; uint32_t ss[4];
    for (int j = 0; j < 4; ++j) { const uint32_t lo = std::min(n, j * q), hi = std::min(n, lo + q); uint8_t* w0 = w; uint64_t acc = 0; uint32_t k = 0, x = lo;
#define AXP(c) { const uint32_t v = e[c]; acc |= (uint64_t)(v & 0xFFFF) << k; k += v >> 16; }
        for (; x + 4 <= hi; x += 4) { AXP(s[x]) AXP(s[x + 1]) AXP(s[x + 2]) AXP(s[x + 3]) memcpy(w, &acc, 8); w += k >> 3; acc >>= k & ~7u; k &= 7; }
        for (; x < hi; ++x) { AXP(s[x]) memcpy(w, &acc, 8); w += k >> 3; acc >>= k & ~7u; k &= 7; }
#undef AXP
        if (k) *w++ = (uint8_t)acc; memset(w, 0, 8); w += 8; ss[j] = (uint32_t)(w - w0); }
    for (int j = 0; j < 3; ++j) { H[128 + 3 * j] = (uint8_t)ss[j]; H[129 + 3 * j] = (uint8_t)(ss[j] >> 8); H[130 + 3 * j] = (uint8_t)(ss[j] >> 16); }
    uint32_t sz = (uint32_t)(w - H); uint8_t m = 1; if (sz >= n + 64 || (RAWT && (uint64_t)sz * 1024 > (uint64_t)n * (1024 - RAWT))) { m = 0; sz = n; memcpy(H, s, n); }
    o[base] = m; o[base + 1] = (uint8_t)sz; o[base + 2] = (uint8_t)(sz >> 8); o[base + 3] = (uint8_t)(sz >> 16); o.resize(base + 4 + sz); }

inline bool encode_fast(const uint8_t* src, uint32_t n, std::vector<uint8_t>& out, uint64_t& need, const P& pr, Tabs& T, uint64_t* ntok = nullptr, uint64_t* nlit = nullptr) {
    const Cov& CV = cover(); std::vector<uint8_t> b(src, src + n), fl;
    for (uint32_t o = 0; o < n || (n == 0 && o == 0); o += CHUNK) { const uint32_t k = std::min(n - o, CHUNK); const uint8_t f = n ? probe(b.data() + o, k) : 0; fl.push_back(f);
        if (f == 1) e8_fwd(b.data() + o, k); else if (f >= 2) d_fwd(b.data() + o, k, f - 1u); if (n == 0) break; }
    b.resize((size_t)n + 16, 0); out.clear(); out.reserve(n / 2 + 1024);
    out.push_back(FRAME_VERSION); for (int i = 0; i < 7; ++i) out.push_back((uint8_t)((uint64_t)n >> (8 * i)));
    out.push_back(0x80 | 0x40 | 0x20 | TABLE_ID); uint8_t h4[4]; wr32(h4, (uint32_t)fl.size()); out.insert(out.end(), h4, h4 + 4); out.insert(out.end(), fl.begin(), fl.end()); out.push_back((uint8_t)FRAME_LOG);
    const uint32_t lim = n > SUF ? n - SUF : 0, W1 = pr.w1, W2 = pr.w2, S1 = 64 - pr.b1, S2 = 64 - pr.b2; const uint8_t* const B = b.data();
    T.t1.assign((size_t)W1 << pr.b1, 0xFFFFFFFFu); T.t2.assign(W2 ? (size_t)W2 << pr.b2 : 1, 0xFFFFFFFFu); uint32_t* const T1 = T.t1.data(); uint32_t* const T2 = T.t2.data();
    const uint64_t K1 = pr.hs == 4 ? 0x9E3779B185EBCA87ull << 32 : 0x9E3779B185EBCA87ull << 24;
    const uint64_t K2 = 0xCF1BBCDCB7A56463ull;
    std::vector<uint8_t> sc, sl, s0, s1, s2; for (auto* v : {&sc, &sl, &s0, &s1, &s2}) v->reserve(1u << 19); need = 0; uint32_t rep = 0, anc = 0, blk = 0;
    auto flush = [&](uint32_t tr) { if (tr) { sl.insert(sl.end(), B + anc, B + anc + tr); anc += tr; blk += tr; }
        put24(out, blk); put24(out, (uint32_t)sc.size()); put24(out, (uint32_t)sl.size()); put24(out, (uint32_t)s0.size()); put24(out, (uint32_t)s1.size()); put24(out, (uint32_t)s2.size());
        need = std::max(need, scratch_need((uint32_t)sc.size(), (uint32_t)sl.size(), (uint32_t)s0.size(), (uint32_t)s1.size(), (uint32_t)s2.size()));
        if (ntok) *ntok += sc.size(); if (nlit) *nlit += sl.size();
        put_stream2(out, sc); put_stream2(out, sl); put_stream2(out, s0); put_stream2(out, s1); put_stream2(out, s2); blk = 0; sc.clear(); sl.clear(); s0.clear(); s1.clear(); s2.clear(); };
    auto emit = [&](uint32_t e, uint32_t d) { const Ent& t = TAB[e]; sc.push_back((uint8_t)e); if (t.lit) { const size_t z = sl.size(); sl.resize(z + t.lit); memcpy(sl.data() + z, B + anc, t.lit); }
        if (t.kind >= KS) { const uint32_t v = d - MIND; s0.push_back((uint8_t)v); if (t.kind >= KN) s1.push_back((uint8_t)(v >> 8)); if (t.kind == KF) s2.push_back((uint8_t)(v >> 16)); rep = d; }
        anc += t.lit + t.len; blk += t.lit + t.len; if (blk >= EBLK) flush(0); };
    auto insert = [&](uint32_t p) { const uint64_t v = ld64(B + p); uint32_t* r = T1 + (size_t)W1 * ((v * K1) >> S1); for (uint32_t i = W1; --i > 0;) r[i] = r[i - 1]; r[0] = p;
        if (W2) { uint32_t* q = T2 + (size_t)W2 * ((v * K2) >> S2); for (uint32_t i = W2; --i > 0;) q[i] = q[i - 1]; q[0] = p; } };
    struct M { int32_t g; uint32_t len, d; int k; };
    auto find = [&](uint32_t p, M& best) {   // best by estimated gain in 1/16 bit; inserts p
        const uint32_t cap = std::min<uint32_t>(MM, lim - p); const uint32_t w = rd32(B + p); const uint64_t v = ld64(B + p);
        if (rep && p > anc && rep <= p && rd32(B + p - rep) == w) { const uint32_t l = mlenf(B + p, B + p - rep, cap); const int32_t g = (int32_t)l * LB - TB; if (l >= 3 && g > best.g) best = {g, l, rep, KR}; }
        auto tryc = [&](uint32_t c) { if (c == 0xFFFFFFFFu) return; uint32_t d = p - c; if (d < MIND) { if (!d) return; d *= (MIND + d - 1) / d; if (d > p) return; }
            const uint8_t* s = B + p - d; if (rd32(s) != w) return;
            if (best.len >= 4 && best.len < cap && s[best.len] != B[p + best.len] && d > 65568 - 0u) return;
            const uint32_t l = mlenf(B + p, s, cap); const int k = d <= MIND + 255 ? KS : d <= MIND + 65535 ? KN : KF; if (k == KF && (int32_t)l < pr.minf) return;
            const int32_t g = (int32_t)l * LB - TB - OB(k); if (g > best.g) best = {g, l, d, k}; };
        uint32_t* r = T1 + (size_t)W1 * ((v * K1) >> S1); for (uint32_t i = 0; i < W1; i++) tryc(r[i]); for (uint32_t i = W1; --i > 0;) r[i] = r[i - 1]; r[0] = p;
        if (W2) { uint32_t* q = T2 + (size_t)W2 * ((v * K2) >> S2); for (uint32_t i = 0; i < W2; i++) tryc(q[i]); for (uint32_t i = W2; --i > 0;) q[i] = q[i - 1]; q[0] = p; } };
    uint32_t p = 0; const uint32_t stop = lim >= 8 ? lim - 8 : 0;
    while (p < stop) {
        M m{40, 0, 0, 0}; find(p, m);
        if (!m.len) { p += 1 + ((p - anc) >> pr.skip); continue; }
        for (uint32_t z = 0; z < pr.lazy && p + 1 < stop && m.len < 64; ) { M q{m.g + LB / 2 + (z ? LB / 2 : 0), 0, 0, 0}; find(p + 1 + z, q); if (q.len) { p += 1 + z; m = q; z = 0; } else ++z; }
        while (p > anc && m.d < p && B[p - 1] == B[p - 1 - m.d] && m.len < MM) { --p; ++m.len; }
        while (p - anc > LM) { uint32_t x = 128; while (x > p - anc) x >>= 1; emit(CV.kl[x], 0); }
        const uint32_t end = p + m.len, l = p - anc; int k = m.k; if (k == KR && (m.d != rep || !l)) k = m.d <= MIND + 255 ? KS : m.d <= MIND + 65535 ? KN : KF;
        // KR needs a literal count the table has: the cover picks literal commands first when needed
        uint32_t ll = l, r = m.len;
        for (;;) { const uint32_t e = CV.first[k][ll * (MM + 1) + r]; const Ent& t = TAB[e]; emit(e, m.d); if (t.kind == KL) { ll -= t.lit; continue; } r -= t.len; break; }
        while (r && CV.afk[k][r]) { const uint32_t e = CV.aft[k][r]; emit(e, m.d); r -= TAB[e].lit + TAB[e].len; }
        const uint32_t np = anc; (void)end; if (pr.ins) { const uint32_t hi = std::min(np, stop); for (uint32_t x = p + 1 + pr.lazy; x < hi; x += pr.ins) insert(x); }
        p = np; }
    while (lim > anc && lim - anc >= 128) emit(CV.kl[128], 0);
    flush(n - anc); return true; }
}   // namespace axdf
