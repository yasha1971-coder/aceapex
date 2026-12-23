// optenc.h - DENSEL-PATH-1: priced dynamic-programming parse for the unchanged DENSE-L frame. Own code, research only.
// Differs from the product's encoder: (1) prices are bits after Huffman (literals by value, offset bytes per class, commands on average),
// updated from what was emitted - the product prices raw bytes; (2) literals and matches are relaxed separately and cut into table commands
// afterwards by the cover table of fastenc.h - about 40 relaxations a position instead of about 200; (3) candidates: bucketed hash tables
// (every position), optionally the two suffix-order neighbours (sa=1) instead of chains of depth 64. Segments of 64 KiB.
#pragma once
#if defined(__x86_64__)
#include <x86intrin.h>
#else
static inline unsigned long long __rdtsc() { return 0; }   // phase shares are printed on x86 only
#endif
#include "fastenc.h"
namespace axdo {
using namespace axdl; using axdf::P; using axdf::Tabs; using axdf::Cov; using axdf::MM; using axdf::LM; using axdf::mlenf;
struct Q { uint32_t sa = 0, nice = 96, tp = 0, b1 = 17, w1 = 4, b2 = 17, w2 = 2, hs = 4, adapt = 1; };
constexpr uint32_t SEG = 1u << 16; static uint64_t TSA = 0, TFI = 0, TDP = 0, TEM = 0;
inline int32_t bits16(uint64_t part, uint64_t tot) {   // -16*log2(part/tot), 16..176
    const double x = -16.0 * __builtin_log2((double)(part + 0.5) / (double)(tot + 1)); return x < 16 ? 16 : x > 176 ? 176 : (int32_t)(x + 0.5); }
inline bool encode_opt(const uint8_t* src, uint32_t n, std::vector<uint8_t>& out, uint64_t& need, const Q& q, Tabs& T, uint64_t* ntok = nullptr, uint64_t* nlit = nullptr) {
    const Cov& CV = axdf::cover(); std::vector<uint8_t> b(src, src + n), fl;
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
            if (sl.size() > 4000) { ent(sl); for (int i = 0; i < 256; i++) lc[i] = (lc[i] + std::min(160, bits16(h[i], sl.size()))) / 2; } }
        axdf::put_stream2(out, sc); axdf::put_stream2(out, sl); axdf::put_stream2(out, s0); axdf::put_stream2(out, s1); axdf::put_stream2(out, s2); blk = 0; sc.clear(); sl.clear(); s0.clear(); s1.clear(); s2.clear(); };
    auto emit = [&](uint32_t e, uint32_t d) { const Ent& t = TAB[e]; sc.push_back((uint8_t)e); if (t.lit) { const size_t z = sl.size(); sl.resize(z + t.lit); memcpy(sl.data() + z, B + anc, t.lit); }
        if (t.kind >= KS) { const uint32_t v = d - MIND; s0.push_back((uint8_t)v); if (t.kind >= KN) s1.push_back((uint8_t)(v >> 8)); if (t.kind == KF) s2.push_back((uint8_t)(v >> 16)); rep = d; }
        anc += t.lit + t.len; blk += t.lit + t.len; if (blk >= EBLK) flush(0); };
    std::vector<uint16_t> len[3], fl_(SEG + 1), ru(SEG + 1); std::vector<uint32_t> dst[3], ra(SEG + 1), da(SEG + 1); std::vector<int32_t> cs(SEG + 1); std::vector<uint8_t> kd(SEG + 1); for (int k = 0; k < 3; k++) { len[k].resize(SEG); dst[k].resize(SEG); }
    struct St { uint32_t p, d; uint16_t l; uint8_t k; }; std::vector<St> path;
    for (uint32_t c0 = 0; c0 < lim; c0 += SEG) {
        const uint32_t m = std::min(SEG, lim - c0); uint32_t skip_to = 0; const uint64_t t1_ = __rdtsc();
        for (uint32_t i = 0; i < m; i++) { const uint32_t p = c0 + i; const uint64_t v = ld64(B + p); const uint32_t w = (uint32_t)v; uint32_t bl[3] = {0, 0, 0}, bd[3] = {0, 0, 0};
            uint32_t* r = T1 + (size_t)W1 * ((v * K1) >> S1); uint32_t* z = T2 + (size_t)W2 * ((v * K2) >> S2);
            if (i >= skip_to) { const uint32_t cap = std::min<uint32_t>(MM, m - i);
                auto tryc = [&](uint32_t c) { if (c == 0xFFFFFFFFu) return; uint32_t d = p - c; if (d < MIND) { if (!d) return; d *= (MIND + d - 1) / d; if (d > p) return; }
                    const uint8_t* s = B + p - d; if (rd32(s) != w) return; const int k = d <= MIND + 255 ? 0 : d <= MIND + 65535 ? 1 : 2; if (bl[k] >= cap || s[bl[k]] != B[p + bl[k]]) return;
                    const uint32_t l = mlenf(B + p, s, cap); if (l > bl[k]) { bl[k] = l; bd[k] = d; } };
                for (uint32_t x = 0; x < W1; x++) tryc(r[x]); for (uint32_t x = 0; x < W2; x++) tryc(z[x]); if (q.sa) { const int32_t* a = s1a.data() + 2 * (size_t)p; __builtin_prefetch(B + (uint32_t)a[40]); __builtin_prefetch(B + (uint32_t)a[41]); if (a[0] >= 0) tryc((uint32_t)a[0]); if (a[1] >= 0) tryc((uint32_t)a[1]); }
                const uint32_t bm = std::max(bl[0], std::max(bl[1], bl[2])); if (bm >= q.nice) skip_to = i + bm - 1; }
            for (uint32_t x = W1; --x > 0;) r[x] = r[x - 1]; r[0] = p; if (W2) { for (uint32_t x = W2; --x > 0;) z[x] = z[x - 1]; z[0] = p; }
            for (int k = 0; k < 3; k++) { len[k][i] = (uint16_t)std::min(bl[k], m - i); dst[k][i] = bd[k]; } }
        const uint64_t t2_ = __rdtsc(); TFI += t2_ - t1_; int32_t tl[4][97]; (void)tl; for (int k = 0; k < 4; k++) for (uint32_t L = 1; L <= 96; L++) tl[k][L] = tb * NT[L] + (k == 0 && L < 4 ? 8 : 0) + (L > 12 ? 12 : 0) + (L > 24 ? 16 : 0);
        int32_t lr[64]; lr[0] = 0; for (uint32_t x = 1; x < 64; x++) lr[x] = x <= 3 ? 10 * (int32_t)x : x < 8 ? 60 : tb; 
        std::fill(cs.begin(), cs.begin() + m + 1, INT32_MAX / 2); cs[0] = 0; ru[0] = (uint16_t)std::min(63u, c0 - anc); ra[0] = rep; int32_t* const C = cs.data();
        for (uint32_t i = 0; i < m; i++) { const int32_t c = C[i]; const uint32_t u = ru[i], r = ra[i], p = c0 + i;
            { const uint32_t u2 = std::min(63u, u + 1); const int32_t v = c + lc[B[p]] + lr[u2] - lr[u]; if (v < C[i + 1]) { C[i + 1] = v; fl_[i + 1] = 1; kd[i + 1] = KL; ru[i + 1] = (uint16_t)u2; ra[i + 1] = r; } }
            auto rx = [&](uint32_t L, int32_t v, int k, uint32_t d) { if (v < C[i + L]) { C[i + L] = v; fl_[i + L] = (uint16_t)L; kd[i + L] = (uint8_t)k; ru[i + L] = 0; ra[i + L] = d; da[i + L] = d; } };
            if (r && u && r <= p && B[p] == B[p - r] && B[p + 1] == B[p + 1 - r]) { const uint32_t M = mlenf(B + p, B + p - r, std::min<uint32_t>(MM, m - i)); const int16_t* y = CV.tc[KR].data() + std::min(u, LM) * 128; const int32_t o = c - lr[u] + (int32_t)q.tp; if (M > 96) rx(M, o + tb * NT[M], KR, r); else for (uint32_t L = 2; L <= M; L++) rx(L, o + y[L], KR, r); }
            uint32_t lo = 4; for (int k = 0; k < 3; k++) { const uint32_t M = len[k][i]; if (M < lo) continue; const uint32_t d = dst[k][i]; const int16_t* y = CV.tc[KS + k].data() + std::min(u, LM) * 128; const int32_t o = c - lr[u] + (int32_t)q.tp + ob[KS + k] + (k == 2 ? hi2[(uint8_t)((d - MIND) >> 16)] : 0);
                if (M >= q.nice || M > 96) rx(M, o + tb * NT[M], KS + k, d); else for (uint32_t L = lo; L <= M; L++) rx(L, o + y[L], KS + k, d); lo = M + 1; } }
        const uint64_t t3_ = __rdtsc(); TDP += t3_ - t2_; path.clear(); for (uint32_t i = m; i > 0;) { const uint32_t L = fl_[i]; if (kd[i] != KL) path.push_back({c0 + i - L, da[i], (uint16_t)L, kd[i]}); i -= L; }
        for (size_t t = path.size(); t-- > 0;) { St x = path[t]; uint32_t p = x.p, l = x.l; int k = x.k; if (p < anc) continue;
            while (p - anc > LM) { uint32_t y = 128; while (y > p - anc) y >>= 1; emit(CV.kl[y], 0); }
            uint32_t ll = p - anc; if (k == KR && (x.d != rep || !ll)) k = x.d <= MIND + 255 ? KS : x.d <= MIND + 65535 ? KN : KF; if (k != KR && l < 4) continue;
            if (k != KR && x.d == rep && ll) k = KR;
            for (;;) { const uint32_t e = CV.first[k][ll * (MM + 1) + l]; const Ent& y = TAB[e]; emit(e, x.d); if (y.kind == KL) { ll -= y.lit; continue; } l -= y.len; break; }
            while (l && CV.afk[k][l]) { const uint32_t e = CV.aft[k][l]; emit(e, x.d); l -= TAB[e].lit + TAB[e].len; } } TEM += __rdtsc() - t3_; }
    while (lim > anc && lim - anc >= 128) emit(CV.kl[128], 0);
    flush(n - anc); return true; }
}   // namespace axdo
