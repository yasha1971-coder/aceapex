// ax_cld2.h - block method 2 of header version 7 (BWT-TAR-1 step 3, docs/FORMAT_BWT.md 6.5): CLD2, a match coder for the blocks a
// tar's records give, chosen per block by the encoder when it is at most 1 % larger than the BWT frame (HW-CROWN-LAB-1's local rule).
// The parse and the streams are DENSE-L's (src/dense/dense_codec.h, docs/FORMAT_DENSE.md, frame version 1); CLD2 re-codes the
// literals of each E block with one of five predictors and keeps one u24 header per E block. Port of HW-CROWN-LAB-1's cld2.cpp /
// transcode.cpp (yasha-context HW/crown-lab-1/2026-12-21, same owner, MIT) - the bytes are those of that prototype for the same
// frames; the decoder here writes into the caller's output, is bounded by the block's length from the version-7 table, and returns
// codes instead of throwing (FORMAT_BWT 6.5: need, refusal rules).
//
// Record of a block of n bytes (after the kind byte 2):
//   "CLD2", u32 count = ceil(n / 2^24), u64 n, u64 XXH3-64 of the block (24 bytes), (count + 1) u64 frame offsets at byte 24 (from
//   the end of the header; offs[0] = 0, strictly increasing, offs[count] = the frames' bytes), u64 XXH3-64 of these 24 + 8 (count + 1)
//   header bytes - a header of h = 40 + 8 count bytes; then the frames.
// Frame of k bytes (k = min(2^24, n - i 2^24)): u32 k, u8 nf = max(1, ceil(k / 2^20)), nf filters (0..5, DENSE-L), then E blocks:
//   u8 tag (0..4), u24 bo, tc, lc, nc0, nc1, nc2; streams (DENSE-L put_stream) of tc commands, lc literals (predicted by tag),
//   nc0..nc2 distance bytes; ... until k bytes; u64 XXH3-64 of the frame's bytes before it.
#pragma once
#include <cstdint>
#include <cstring>
#include <new>
#include <vector>
#include "dense/dense_codec.h"

namespace axcl {
using V = std::vector<uint8_t>;
constexpr uint32_t FRAME = axdl::FRAME_MAX;   // 2^24 bytes of a block per frame
inline uint64_t rd64(const uint8_t* p) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | p[i]; return v; }
inline void put32(V& v, uint32_t x) { for (int i = 0; i < 4; i++) v.push_back((uint8_t)(x >> (8 * i))); }
inline void put64(V& v, uint64_t x) { put32(v, (uint32_t)x); put32(v, (uint32_t)(x >> 32)); }
inline void add(V& v, const V& s) { v.insert(v.end(), s.begin(), s.end()); }
// the predictor of a tag: 0 none, 1 the previous match distance, 2 the next one, 3 the byte before, 4 the byte 4 back
inline uint32_t pred(uint32_t tag, uint32_t prev, uint32_t next) { return tag == 0 ? 0 : tag == 1 ? prev : tag == 2 ? next : tag == 3 ? 1 : tag == 4 ? 4 : 0; }
// FORMAT_BWT 6.5: the decode buffers of a block of n bytes - per frame the five streams of one E block (each <= its k + 192 B) and the
// Huffman table; the output is the caller's. need = 5 (min(n, 2^24) + 192) + 1 MiB.
inline uint64_t need(uint64_t n) { return 5 * (std::min<uint64_t>(n, FRAME) + 192) + ((uint64_t)1 << 20); }

// ---- decode ----
// one stream of exactly n bytes from p (DENSE-L get_stream); false on any bound
inline bool rstream(const uint8_t*& p, const uint8_t* e, uint32_t n, uint32_t cap, V& v, uint16_t* tab) {
    if (n > cap) return false; v.resize((size_t)n + 192); if (!axdl::get_stream(p, e, v.data(), n, tab)) return false; v.resize(n); return true;
}
// one frame of exactly k bytes at f (fsz bytes, its XXH3 included) into out. 0 ok, -2 refused, -3 allocation failed
inline int dec_frame(const uint8_t* f, size_t fsz, uint8_t* out, uint32_t k) try {
    if (fsz < 13 || k == 0 || k > FRAME) return -2;
    const uint8_t* p = f; const uint8_t* e = f + fsz - 8;
    if (ax_xxh3_64(p, (size_t)(e - p)) != rd64(e)) return -2;
    const uint32_t n = axdl::rd32(p), nf = p[4]; p += 5;
    if (n != k || nf != std::max<uint32_t>(1, (n + axdl::CHUNK - 1) / axdl::CHUNK) || (size_t)(e - p) < nf) return -2;
    const uint8_t* fl = p; p += nf; for (uint32_t i = 0; i < nf; i++) if (fl[i] > 5) return -2;
    uint32_t op = 0, rep = 0; V sc, sl, s[3]; uint16_t tab[1 << axdl::HL];
    do {
        if (e - p < 19) return -2;
        const uint32_t tag = *p++, bo = axdl::get24(p), tc = axdl::get24(p + 3), lc = axdl::get24(p + 6);
        const uint32_t nc[3] = {axdl::get24(p + 9), axdl::get24(p + 12), axdl::get24(p + 15)}; p += 18;
        if (tag > 4 || bo == 0 || bo > n - op || tc > bo || lc > bo) return -2;
        if (!rstream(p, e, tc, bo, sc, tab) || !rstream(p, e, lc, bo, sl, tab)) return -2;
        for (int j = 0; j < 3; j++) if (nc[j] > tc || !rstream(p, e, nc[j], tc, s[j], tab)) return -2;
        uint32_t ix[3] = {0, 0, 0}, li = 0; const uint32_t stop = op + bo;
        for (uint8_t t : sc) {
            const axdl::Ent a = axdl::TAB[t]; const uint32_t prev = rep;
            if (a.len && a.kind != axdl::KR) { uint32_t v = 0; for (int j = 0; j < axdl::offb(a.kind); j++) { if (ix[j] >= nc[j]) return -2; v |= (uint32_t)s[j][ix[j]++] << (8 * j); } rep = v + axdl::MIND; }
            if ((uint32_t)a.lit + a.len > stop - op || a.lit > lc - li) return -2;
            const uint32_t d = pred(tag, prev, rep);
            for (uint32_t j = 0; j < a.lit; j++, op++) out[op] = (uint8_t)(sl[li++] + (d && d <= op ? out[op - d] : 0));
            if (a.len) { if (rep == 0 || rep > op) return -2; for (uint32_t j = 0; j < a.len; j++, op++) out[op] = out[op - rep]; }
        }
        for (int j = 0; j < 3; j++) if (ix[j] != nc[j]) return -2;
        if (stop - op != lc - li) return -2;
        while (op < stop) out[op++] = sl[li++];
    } while (op < n);
    if (p != e) return -2;
    axdl::unfilter(out, n, fl);
    return 0;
} catch (const std::bad_alloc&) { return -3; } catch (...) { return -2; }
// a record of exactly len bytes (after the kind byte) -> exactly n bytes at out. 0 ok, -2 refused, -3 allocation failed
inline int decode(const uint8_t* r, size_t len, uint8_t* out, uint64_t n) {
    if (len < 40 || memcmp(r, "CLD2", 4) || n == 0) return -2;
    const uint64_t count = axdl::rd32(r + 4); if (count != (n + FRAME - 1) / FRAME || rd64(r + 8) != n) return -2;
    const uint64_t h = 40 + 8 * count; if (h > len) return -2;
    if (ax_xxh3_64(r, (size_t)(h - 8)) != rd64(r + h - 8)) return -2;
    if (rd64(r + 24) != 0 || rd64(r + 24 + 8 * count) != len - h) return -2;
    for (uint64_t i = 0; i < count; i++) {
        const uint64_t u = rd64(r + 24 + 8 * i), w = rd64(r + 32 + 8 * i); if (w <= u || w > len - h) return -2;
        const int e = dec_frame(r + h + u, (size_t)(w - u), out + i * FRAME, (uint32_t)std::min<uint64_t>(FRAME, n - i * FRAME)); if (e) return e;
    }
    return ax_xxh3_64(out, (size_t)n) == rd64(r + 16) ? 0 : -2;
}

// ---- encode (HW-CROWN-LAB-1 make2, no patches) ----
inline bool wstream(const V& b, V& out) { V v; if (!b.empty()) axdl::put_stream(v, b); if (v.empty() || v.size() > 4 + b.size()) { v = {0}; axdl::put24(v, (uint32_t)b.size()); add(v, b); } out.swap(v); return true; }
// the CLD2 frame of DENSE-L frame b of the k bytes at src; false if b is not such a frame
inline bool make_frame(const V& b, const uint8_t* src, uint32_t k, V& z) {
    if (b.size() < 14) return false;
    const uint32_t nf = axdl::rd32(b.data() + 9); if (nf != std::max<uint32_t>(1, (k + axdl::CHUNK - 1) / axdl::CHUNK) || b.size() < 14 + (size_t)nf) return false;
    V y(src, src + k); z.clear(); put32(z, k); z.push_back((uint8_t)nf);
    for (uint32_t i = 0; i < nf; i++) { const uint32_t c = std::min(k - i * axdl::CHUNK, axdl::CHUNK); uint8_t* u = y.data() + (size_t)i * axdl::CHUNK; const uint8_t f = b[13 + i];
        z.push_back(f); if (f == 1) axdl::e8_fwd(u, c); else if (f) axdl::d_fwd(u, c, f - 1); }
    const uint8_t* p = b.data() + 14 + nf; const uint8_t* e = b.data() + b.size(); uint32_t op = 0, rep = 0; uint16_t tab[1 << axdl::HL]; V sc, sl, s[3];
    while (p < e) {
        if (e - p < 18) return false;
        const uint32_t bo = axdl::get24(p), tc = axdl::get24(p + 3), lc = axdl::get24(p + 6), nc[3] = {axdl::get24(p + 9), axdl::get24(p + 12), axdl::get24(p + 15)};
        const uint8_t* start = p; p += 18;
        if (!rstream(p, e, tc, axdl::FRAME_MAX, sc, tab)) return false; const uint8_t* cmdend = p;
        if (!rstream(p, e, lc, axdl::FRAME_MAX, sl, tab)) return false; const uint8_t* off = p;
        for (int j = 0; j < 3; j++) if (!rstream(p, e, nc[j], axdl::FRAME_MAX, s[j], tab)) return false;
        uint32_t index[3] = {0, 0, 0}, pr = rep, cur = op, li = 0; V alt[5];
        for (uint8_t t : sc) {
            const axdl::Ent a = axdl::TAB[t];
            if (a.len && a.kind != axdl::KR) { uint32_t v = 0; for (int j = 0; j < axdl::offb(a.kind); j++) { if (index[j] >= s[j].size()) return false; v |= (uint32_t)s[j][index[j]++] << (8 * j); } rep = v + axdl::MIND; }
            for (uint32_t j = 0; j < a.lit; j++, cur++, li++) {
                if (li >= sl.size() || cur >= k || sl[li] != y[cur]) return false;
                for (uint32_t q = 0; q < 5; q++) { const uint32_t d = pred(q, pr, rep); alt[q].push_back((uint8_t)(sl[li] - (d && d <= cur ? y[cur - d] : 0))); }
            }
            cur += a.len; pr = rep;
        }
        if ((uint64_t)cur + sl.size() - li != (uint64_t)op + bo) return false;
        for (auto& v : alt) v.insert(v.end(), sl.begin() + li, sl.end());
        V lit, q; wstream(sl, lit); uint8_t tag = 0;
        for (uint32_t i = 1; i < 5; i++) { wstream(alt[i], q); if (q.size() < lit.size()) { lit.swap(q); tag = (uint8_t)i; } }
        z.push_back(tag); z.insert(z.end(), start, cmdend); add(z, lit); z.insert(z.end(), off, p);
        op += bo;
    }
    if (op != k) return false;
    put64(z, ax_xxh3_64(z.data(), z.size()));
    return true;
}
// the record of the n >= 1 bytes at src; false on a codec failure (the encoder then keeps the BWT frame)
inline bool encode(const uint8_t* src, uint64_t n, V& rec) try {
    const uint64_t count = (n + FRAME - 1) / FRAME; rec.assign({'C', 'L', 'D', '2'}); put32(rec, (uint32_t)count); put64(rec, n); put64(rec, ax_xxh3_64(src, (size_t)n));
    V fr, b, z;
    for (uint64_t i = 0; i < count; i++) {
        const uint32_t k = (uint32_t)std::min<uint64_t>(FRAME, n - i * FRAME); uint64_t nd = 0;
        if (!axdl::encode_frame(src + i * FRAME, k, b, nd) || !make_frame(b, src + i * FRAME, k, z)) return false;
        put64(rec, fr.size()); add(fr, z);
    }
    put64(rec, fr.size()); put64(rec, ax_xxh3_64(rec.data(), rec.size())); add(rec, fr);
    return true;
} catch (...) { return false; }
}   // namespace axcl
