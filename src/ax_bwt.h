// ax_bwt.h - the BWT profile: ACEPX2 header version 5, profile 3, library level 22 (2.8.0, BWT-1, docs/FORMAT_BWT.md).
// Container as the CM profile's (src/ax_cm.h): 68-byte header with its own CRC32C, a block table of num_blocks + 1 offsets with
// a CRC32C, blocks that are stored (kind 0) or a C2BWT001 frame of H2.32 (kind 1, src/bwt). The block codec is compiled only
// with AX_BWT: separate units in the project's Makefile, CMake and package, or compiled into aceapex_api.cpp's own unit when that
// file is built alone (TurboBench; src/ax_bwt_cfg.h, AX_BWT_EMBED). A library without it (AX_NO_BWT, a 32-bit target, the files
// absent as in lzbench) refuses level 22 and version 5 with ACEAPEX_ERR_DATA.
// Every check of the header, the table and a frame's buffers comes before the allocation it guards; no exception of the block
// codec leaves this file (std::bad_alloc -> -3, anything else -> -2).
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <new>
#include <string>
#include <vector>
#ifdef AX_BWT
#include "bwt/archive_h23.hpp"   // the codec: src/bwt/*.cpp and third_party/libsais/src/libsais.c, separate units (the Makefile's BWT_OBJS)
#endif

static inline bool ax_bwt_level(int level) { return level == 22; }   // internal and public number (>= 21 is not swapped)

namespace axb {
constexpr uint32_t VERSION = 5, PROFILE = 3, BS_MAX = 1u << 23, BS_DEFAULT = 1u << 23;
// FORMAT_BWT 3: the largest buffer set one block decoder may hold, per thread (the CM profile's limit; the worst block of
// 8 MiB a release encoder writes needs about 75 MiB). A reader built with -DACEAPEX_BWT_MEM_LIMIT=<bytes> takes another.
#ifndef ACEAPEX_BWT_MEM_LIMIT
#define ACEAPEX_BWT_MEM_LIMIT (80ull << 20)
#endif
inline uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
inline uint64_t rd64(const uint8_t* p) { return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32; }
inline void wr32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
inline void wr64(uint8_t* p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }
// CRC-32C (Castagnoli 0x1EDC6F41, reflected 0x82F63B78; "123456789" -> 0xE3069283), one byte at a time
inline uint32_t crc32c(const uint8_t* p, size_t n, uint32_t crc = 0) {
    static const std::array<uint32_t, 256> T = [] { std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0x82F63B78u & (0u - (c & 1u))); t[i] = c; }
        return t; }();
    crc = ~crc; while (n--) crc = (crc >> 8) ^ T[(crc ^ *p++) & 255u]; return ~crc;
}
inline bool little_endian_host() { const uint16_t v = 1; uint8_t b; memcpy(&b, &v, 1); return b == 1; }
inline bool is_v5(const uint8_t* p, size_t n) { return p && n >= 12 && !memcmp(p, "ACEPX2\0\0", 8) && rd32(p + 8) == VERSION; }
inline uint64_t mem_limit() { return (uint64_t)ACEAPEX_BWT_MEM_LIMIT; }

struct Arc { uint64_t orig = 0, payload = 0, xxh = 0; uint32_t bs = 0, nb = 0, mem_kib = 0; const uint8_t* tab = nullptr; const uint8_t* pay = nullptr; };

// the 68 header bytes: 0 valid, -2 refused (ACEAPEX_ERR_DATA)
inline int open_header(const uint8_t* h, Arc& a) {
#ifndef AX_BWT
    (void)h; (void)a; return -2;            // this library has no BWT codec
#else
    if (!is_v5(h, 68) || !little_endian_host()) return -2;
    uint8_t z[68]; memcpy(z, h, 68); memset(z + 48, 0, 4);
#ifndef AX_BWT_HDR_NO_CHECK   // negative control of verify/repro/bwt only
    if (crc32c(z, 68) != rd32(h + 48)) return -2;
#endif
    a.orig = rd64(h + 12); a.bs = rd32(h + 20); a.nb = rd32(h + 24); a.xxh = rd64(h + 28);
    if (a.orig == 0 || a.bs == 0 || a.bs > BS_MAX) return -2;
    if ((a.orig + a.bs - 1) / a.bs != a.nb) return -2;
    if (rd32(h + 36) != PROFILE) return -2;
    a.mem_kib = rd32(h + 40);
#ifndef AX_BWT_HDR_NO_CHECK
    if ((uint64_t)a.mem_kib * 1024 > mem_limit()) return -2;          // over the per-thread limit, before any buffer
#endif
    a.payload = rd64(h + 52); if (rd64(h + 60) != 0) return -2;
    if (a.payload < a.nb || a.payload > ((uint64_t)1 << 62)) return -2;
    return 0;
#endif
}
inline uint64_t boff(const Arc& a, uint32_t b) { return rd64(a.tab + 8 * (size_t)b); }
inline size_t blen(const Arc& a, uint32_t b) { const uint64_t o = (uint64_t)b * a.bs; return (size_t)std::min<uint64_t>(a.bs, a.orig - o); }
// the table at a.tab (num_blocks + 1 offsets): CRC, start, end, strictly increasing
inline int check_table(const Arc& a, uint32_t table_crc) {
#ifndef AX_BWT_HDR_NO_CHECK
    if (crc32c(a.tab, 8 * ((size_t)a.nb + 1)) != table_crc) return -2;
#else
    (void)table_crc;
#endif
    if (boff(a, 0) != 0 || boff(a, a.nb) != a.payload) return -2;
    for (uint32_t b = 0; b < a.nb; b++) if (boff(a, b + 1) <= boff(a, b)) return -2;
    return 0;
}
// a whole archive of exactly n bytes at p
inline int open(const uint8_t* p, size_t n, Arc& a) {
    if (!p || n < 68 || open_header(p, a) != 0) return -2;
    const uint64_t head = 68 + 8 * ((uint64_t)a.nb + 1);
    if (head > n || a.payload != (uint64_t)n - head) return -2;        // FORMAT_BWT 1: the archive is exactly head + payload
    a.tab = p + 68; a.pay = p + head;
    return check_table(a, rd32(p + 44));
}
// a failure message of the block codec -> -3 (an allocation: std::bad_alloc caught inside the codec, libsais status -2) or -2
inline int codec_err(const std::string& e) {
    return e.find("allocation failed") != std::string::npos || e.find("bad_alloc") != std::string::npos || (e.size() >= 10 && e.compare(e.size() - 10, 10, "failed: -2") == 0) ? -3 : -2; }
// FORMAT_BWT 3: the buffers a C2BWT001 frame's decode takes, from its own fields (0 if the frame header is too short)
inline uint64_t frame_need(const uint8_t* f, size_t len) {
    if (len < 64 || memcmp(f, "C2BWT001", 8)) return 0;
    const uint64_t orig_n = rd32(f + 8), trans_n = rd32(f + 12), entropy_n = rd32(f + 20), filter = rd32(f + 32);
    return 5 * (trans_n + 1) + 2 * entropy_n + (filter ? 2 : 1) * orig_n + ((uint64_t)1 << 20);
}
// one block -> exactly blen(a, b) bytes at dst. 0 ok, -2 refused, -3 allocation failed
inline int dec_block(const Arc& a, uint32_t b, const uint8_t* blk, size_t len, uint8_t* dst) {
#ifndef AX_BWT
    (void)a; (void)b; (void)blk; (void)len; (void)dst; return -2;
#else
    const size_t n = blen(a, b);
    if (len < 1) return -2;
    if (blk[0] == 0) {                                                  // stored: CRC32C, then exactly n original bytes
        if (len != 5 + n || crc32c(blk + 5, n) != rd32(blk + 1)) return -2;
        memcpy(dst, blk + 5, n); return 0;
    }
    if (blk[0] != 1) return -2;                                         // FORMAT_BWT 2: kinds 0 and 1 only
    const uint8_t* f = blk + 1; const size_t flen = len - 1;
    const uint64_t need = frame_need(f, flen); if (need == 0) return -2;
#ifndef AX_BWT_HDR_NO_CHECK
    if (need > (uint64_t)a.mem_kib * 1024) return -2;                    // before the frame's buffers
#endif
    if (rd32(f + 8) != n) return -2;
    try {
        const crown2h23::Bytes frame(f, f + flen); crown2h23::Bytes out; std::string err;
        if (!crown2h23::decode(frame, (uint32_t)n, out, err)) return codec_err(err);
        if (out.size() != n) return -2;
        memcpy(dst, out.data(), n); return 0;
    } catch (const std::bad_alloc&) { return -3; } catch (...) { return -2; }
#endif
}
// one block of n >= 1 bytes -> blk (kind byte included): the smaller complete frame of V3 and QFCdf (ties V3) over H2.32's three
// filters, a frame whose need is above the limit left out, and the stored block when it is smaller. need = its decode buffers.
// 0 ok, -2 failed, -3 allocation failed
inline int enc_block(const uint8_t* src, size_t n, std::vector<uint8_t>& blk, uint64_t& need) {
#ifndef AX_BWT
    (void)src; (void)n; (void)blk; (void)need; return -2;
#else
    try {
        const crown2h23::Bytes in(src, src + n); crown2h23::Bytes best; uint64_t best_need = 0; std::string err;
        // TRINITY-BWTENC-1: one preprocess + one BWT per filter for both coders (encode_pair); selection unchanged
        const crown2h23::Entropy ents[2] = {crown2h23::Entropy::V3, crown2h23::Entropy::QFCdf}; crown2h23::Bytes frs[2]; crown2h23::ArchiveChoice chs[2];
        if (!crown2h23::encode_pair(in, ents, 2, frs, chs, err)) return codec_err(err);
        for (int e = 0; e < 2; e++) {
            crown2h23::Bytes& fr = frs[e];
            // a failed encode is an error of the call, never a skipped candidate: the archive bytes must not depend on memory
            const uint64_t nd = frame_need(fr.data(), fr.size());
            if (nd == 0 || nd > mem_limit()) continue;
            if (best.empty() || fr.size() < best.size()) { best.swap(fr); best_need = nd; }
        }
        blk.clear();
        if (!best.empty() && 1 + best.size() < 5 + n) { blk.reserve(1 + best.size()); blk.push_back(1); blk.insert(blk.end(), best.begin(), best.end()); need = best_need; }
        else { blk.resize(5 + n); blk[0] = 0; wr32(blk.data() + 1, crc32c(src, n)); memcpy(blk.data() + 5, src, n); need = 0; }
        return 0;
    } catch (const std::bad_alloc&) { return -3; } catch (...) { return -2; }
#endif
}
}   // namespace axb

// ---- encode -------------------------------------------------------------------------------------------------
struct AxBwtEnc { const uint8_t* src; size_t n; uint32_t bs, nb; std::vector<std::vector<uint8_t>>* blocks; std::vector<uint64_t>* need; std::atomic<uint32_t> next; std::atomic<int> err; };
static void* ax_bwt_enc_worker(void* arg) {
    AxBwtEnc* j = (AxBwtEnc*)arg;
    for (;;) {
        const uint32_t b = j->next.fetch_add(1); if (b >= j->nb || j->err.load()) break;
        const size_t o = (size_t)b * j->bs, k = std::min<size_t>(j->bs, j->n - o);
        const int r = axb::enc_block(j->src + o, k, (*j->blocks)[b], (*j->need)[b]);
        if (r) { int z = 0; j->err.compare_exchange_strong(z, r); break; }
    }
    return nullptr;
}
// the stored block bounds every block: 5 + n; blocks counted at 4 KiB, the smallest ACEAPEX_BS of tuning builds
static inline size_t ax_bwt_bound(size_t n) { const size_t nb = (n + 4095) / 4096; return 68 + 8 * (nb + 1) + n + 5 * nb + 64; }
// src (n >= 1) -> archive at dst: its size, -1 (dst too small), -2, -3
static int64_t ax_bwt_compress(const uint8_t* src, size_t n, uint8_t* dst, size_t cap, int threads) {
#ifndef AX_BWT
    (void)src; (void)n; (void)dst; (void)cap; (void)threads; return -2;
#else
    if (!axb::little_endian_host()) return -2;
    uint32_t bs = axb::BS_DEFAULT;
    { const char* e = ax_getenv("ACEAPEX_BS"); if (e) { const unsigned long v = strtoul(e, 0, 10); if (v >= 4096 && v <= axb::BS_MAX) bs = (uint32_t)v; } }   // tuning builds
    const uint64_t nb64 = ((uint64_t)n + bs - 1) / bs; if (nb64 == 0 || nb64 > 0xffffffffu) return -2;
    const uint32_t nb = (uint32_t)nb64;
    std::vector<std::vector<uint8_t>> blocks(nb); std::vector<uint64_t> need(nb, 0);
    AxBwtEnc j; j.src = src; j.n = n; j.bs = bs; j.nb = nb; j.blocks = &blocks; j.need = &need; j.next = 0; j.err = 0;
    ax_run_pool(std::max(1, std::min<int>(threads > 0 ? threads : 8, (int)nb)), ax_bwt_enc_worker, &j);
    if (j.err.load()) return j.err.load();
    uint64_t payload = 0, nmax = 0;
    for (uint32_t b = 0; b < nb; b++) { payload += blocks[b].size(); nmax = std::max(nmax, need[b]); }
    const uint64_t head = 68 + 8 * ((uint64_t)nb + 1), total = head + payload;
    if (total > cap) return -1;
    const uint64_t mem_kib = std::max<uint64_t>(1, (nmax + 1023) / 1024);
    if (mem_kib * 1024 > axb::mem_limit()) return -2;
    uint8_t* h = dst; memset(h, 0, 68); memcpy(h, "ACEPX2\0\0", 8);
    axb::wr32(h + 8, axb::VERSION); axb::wr64(h + 12, n); axb::wr32(h + 20, bs); axb::wr32(h + 24, nb); axb::wr64(h + 28, OUR_CHECKSUM(src, n));
    axb::wr32(h + 36, axb::PROFILE); axb::wr32(h + 40, (uint32_t)mem_kib); axb::wr64(h + 52, payload);
    uint64_t off = 0; uint8_t* p = dst + head;
    for (uint32_t b = 0; b < nb; b++) { axb::wr64(dst + 68 + 8 * (size_t)b, off); memcpy(p + off, blocks[b].data(), blocks[b].size()); off += blocks[b].size(); }
    axb::wr64(dst + 68 + 8 * (size_t)nb, off);
    axb::wr32(h + 44, axb::crc32c(dst + 68, 8 * ((size_t)nb + 1)));
    axb::wr32(h + 48, axb::crc32c(h, 68));                                // computed with bytes 48..51 still zero
    return (int64_t)total;
#endif
}

// ---- decode -------------------------------------------------------------------------------------------------
struct AxBwtDec { const axb::Arc* a; uint8_t* dst; uint32_t b0, b1; const uint8_t* gbase; uint64_t gz0; std::atomic<uint32_t> next; std::atomic<int> err; };
static void* ax_bwt_dec_worker(void* arg) {
    AxBwtDec* j = (AxBwtDec*)arg; const axb::Arc& a = *j->a;
    for (;;) {
        const uint32_t b = j->next.fetch_add(1); if (b >= j->b1 || j->err.load()) break;
        const uint64_t o = axb::boff(a, b), e = axb::boff(a, b + 1);
        const uint8_t* blk = j->gbase ? j->gbase + (o - j->gz0) : a.pay + o;
        const int r = axb::dec_block(a, b, blk, (size_t)(e - o), j->dst + (size_t)(b - j->b0) * a.bs);
        if (r) { int z = 0; j->err.compare_exchange_strong(z, r); }
    }
    return nullptr;
}
static int ax_bwt_decode_blocks(const axb::Arc& a, uint32_t b0, uint32_t b1, uint8_t* dst, int threads, const uint8_t* gbase = nullptr, uint64_t gz0 = 0) {
    AxBwtDec j; j.a = &a; j.dst = dst; j.b0 = b0; j.b1 = b1; j.gbase = gbase; j.gz0 = gz0; j.next = b0; j.err = 0;
    ax_run_pool(std::max(1, std::min<int>(threads, (int)(b1 - b0))), ax_bwt_dec_worker, &j);
    return j.err.load();
}
static int64_t ax_bwt_decompress(const uint8_t* src, size_t ssz, uint8_t* dst, size_t cap, int threads) {
    axb::Arc a; if (axb::open(src, ssz, a) != 0) return -2;
    if (a.orig > cap) return -1;
    const int r = ax_bwt_decode_blocks(a, 0, a.nb, dst, ax_decode_budget(threads, a.orig));
    if (r) return r;
    return OUR_CHECKSUM(dst, (size_t)a.orig) == a.xxh ? (int64_t)a.orig : -2;   // the blocks' CRC32C do not bind their order
}
static int64_t ax_bwt_region(const uint8_t* src, size_t ssz, uint8_t* dst, size_t cap, uint64_t off, uint64_t len) try {
    axb::Arc a; if (axb::open(src, ssz, a) != 0) return -2;
    if (len == 0) return 0;
    if (off > a.orig || len > a.orig - off) return -2;
    if (len > cap) return -1;
    const uint32_t b0 = (uint32_t)(off / a.bs), b1 = (uint32_t)((off + len - 1) / a.bs) + 1;
    std::vector<uint8_t> tmp((size_t)(std::min<uint64_t>((uint64_t)b1 * a.bs, a.orig) - (uint64_t)b0 * a.bs));
    const int r = ax_bwt_decode_blocks(a, b0, b1, tmp.data(), 1);
    if (r) return r;
    memcpy(dst, tmp.data() + (off - (uint64_t)b0 * a.bs), (size_t)len);
    return (int64_t)len;
} catch (const std::bad_alloc&) { return -3; }
static int64_t ax_bwt_ranges(const uint8_t* p, size_t ssz, aceapex_range_t* rg, size_t count) try {
    axb::Arc a; if (axb::open(p, ssz, a) != 0) return -2;
    std::vector<size_t> order(count); for (size_t i = 0; i < count; i++) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t x, size_t y) { return rg[x].offset < rg[y].offset; });
    std::vector<uint8_t> blk((size_t)std::min<uint64_t>(a.bs, a.orig)); uint64_t cur = ~0ull; int64_t okn = 0;
    for (size_t oi = 0; oi < count; oi++) {
        aceapex_range_t* r = &rg[order[oi]];
        if (r->length == 0) { r->written = 0; okn++; continue; }
        if (!r->dst || r->offset > a.orig || r->length > a.orig - r->offset) { r->written = -2; continue; }
        uint64_t pos = r->offset; const uint64_t end = r->offset + r->length; uint8_t* out = (uint8_t*)r->dst; int64_t st = 0;
        while (pos < end) {
            const uint64_t b = pos / a.bs;
            if (b != cur) { cur = ~0ull; const int e = ax_bwt_decode_blocks(a, (uint32_t)b, (uint32_t)b + 1, blk.data(), 1); if (e) { st = e; break; } cur = b; }
            const uint64_t bst = b * a.bs; uint64_t take = bst + a.bs - pos; if (take > end - pos) take = end - pos;
            memcpy(out, blk.data() + (pos - bst), (size_t)take); out += take; pos += take;
        }
        r->written = st ? st : (int64_t)r->length; if (!st) okn++;
    }
    return okn;
} catch (const std::bad_alloc&) { return -3; }
// streaming: header + table through rd, then groups of T blocks (the archive's total size is not known here)
static int64_t ax_bwt_stream(aceapex_read_fn rd, void* rctx, aceapex_write_fn wr, void* wctx, int threads, unsigned flags, const uint8_t* h68) try {
    axb::Arc a; if (axb::open_header(h68, a) != 0) return -2;
    const uint64_t head = 68 + 8 * ((uint64_t)a.nb + 1);
    if (head > (uint64_t)SIZE_MAX) return -3;
    auto rdv = [&](std::vector<uint8_t>& v, uint64_t at, uint64_t n) -> bool {
        for (uint64_t o = 0; o < n; ) { const uint64_t k = std::min<uint64_t>(n - o, (uint64_t)1 << 24);
            if (v.size() < o + k) v.resize((size_t)(o + k));
            const int64_t r = rd(rctx, at + o, v.data() + o, (size_t)k); if (r <= 0 || (uint64_t)r > k) return false; o += (uint64_t)r; }
        return true; };
    std::vector<uint8_t> hd; if (!rdv(hd, 0, head)) return -2;
    a.tab = hd.data() + 68;
    if (axb::check_table(a, axb::rd32(h68 + 44)) != 0) return -2;
    const int T = (int)std::min<uint64_t>((uint64_t)std::max(1, ax_decode_budget(threads, a.orig)), a.nb);
    std::vector<uint8_t> zb, ob((size_t)std::min<uint64_t>((uint64_t)T * a.bs, a.orig)); int64_t rc = 0;
    XXH3_state_t* xs = nullptr; if (flags & ACEAPEX_STREAM_VERIFY) { xs = XXH3_createState(); if (!xs) return -3; XXH3_64bits_reset(xs); }
    try {
        for (uint32_t b0 = 0; b0 < a.nb && rc == 0; ) {
            const uint32_t b1 = std::min<uint32_t>(a.nb, b0 + (uint32_t)T);
            const uint64_t z0 = axb::boff(a, b0), z1 = axb::boff(a, b1);
            if (!rdv(zb, head + z0, z1 - z0)) { rc = -2; break; }
            const int e = ax_bwt_decode_blocks(a, b0, b1, ob.data(), T, zb.data(), z0); if (e) { rc = e; break; }
            const size_t n = (size_t)(std::min<uint64_t>((uint64_t)b1 * a.bs, a.orig) - (uint64_t)b0 * a.bs);
            if (xs) XXH3_64bits_update(xs, ob.data(), n);
            if (wr(wctx, ob.data(), n) != 0) { rc = -1; break; }
            b0 = b1;
        }
    } catch (const std::bad_alloc&) { rc = -3; }
    if (xs) { const uint64_t h = XXH3_64bits_digest(xs); XXH3_freeState(xs); if (rc == 0 && h != a.xxh) rc = -2; }
    return rc ? rc : (int64_t)a.orig;
} catch (const std::bad_alloc&) { return -3; }
