// bwt_test.cpp - BWT-1 claims for the BWT profile (ACEPX2 header version 5, docs/FORMAT_BWT.md) through the public C API.
//   bwt_test api       head_bwt_roundtrip: deterministic inputs (1 B .. 300 KB, 32 KiB blocks via ACEAPEX_BS; text, CRLF text,
//                      DNA, random = stored blocks, all byte values) plus 8 MiB + 100 B of text in default 8 MiB blocks: level 22
//                      with 1 and 4 threads (same bytes, version 5, within aceapex_compress_bound), decompress / _mt (1, 4) /
//                      _ex VERIFY, short dst ERR_BUFFER, 60 regions, 20 ranges, stream VERIFY; decode_streams refuses version 5;
//                      the empty input is a version-2 header that decodes to 0 bytes
//   bwt_test reject    head_bwt_reject: one mutant per refusal rule of FORMAT_BWT 1-3 and 5 (header and frame CRCs recomputed
//                      where the rule is behind them); each must give ACEAPEX_ERR_DATA from _ex VERIFY, _mt and region.
//                      Control (-DAX_BWT_HDR_NO_CHECK): the header CRC, table CRC and memory checks are compiled out - the four
//                      mutants of exactly those checks must then decode (accepted), so the run proves each check is what refuses
//   bwt_test mem       head_bwt_memlimit: peak live heap bytes of the decoder (malloc family, glibc) on 1 thread <= mem_kib KiB
//                      (one block of 8 MiB text: filter and the largest buffers), on 4 threads <= 4 x mem_kib KiB (4 blocks); an
//                      archive whose mem_kib is over ACEAPEX_BWT_MEM_LIMIT and one whose frame needs more than mem_kib are refused
//                      with < 1 MiB allocated in the call. Control (-DAX_BWT_HDR_NO_CHECK): the over-limit archive allocates
//                      the frame's buffers (>= 8 MiB in the call)
//   bwt_test allocfail head_bwt_alloc_fail: compress and decompress (1 and 4 threads) and region with allocation k refused, every
//                      k (one refusal) and every allocation from k on (exhausted): each call gives the right result or
//                      ACEAPEX_ERR_MEMORY / ACEAPEX_ERR_DATA, never an exception or abort, and no allocation stays live
// Linux / glibc for mem and allocfail (malloc replaced over __libc_*; operator new goes through malloc).
// Build (scripts/bwt_test.sh): g++ -std=c++17 -O2 -DACEAPEX_ENV_TUNING -DAX_BWT -Isrc -Ithird_party/libsais/include
//        verify/repro/bwt/bwt_test.cpp <src/bwt/*.cpp and libsais.c objects> -lzstd -lpthread
#include "../../../src/aceapex_api.cpp"
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <new>
#include <string>
#include <vector>
#if defined(__GLIBC__)
#include <malloc.h>
#define BWT_HOOKS 1
#endif

// ---- malloc family over glibc: live / peak bytes, total bytes in a window, refusal of allocation k ----
static std::atomic<long long> g_live{0}, g_peak{0}, g_sum{0}, g_nlive{0}; static std::atomic<bool> g_track{false};
static std::atomic<bool> g_arm{false}, g_persist{false}; static std::atomic<long> g_cnt{0}, g_fail{-1};
#ifdef BWT_HOOKS
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*); void* __libc_memalign(size_t, size_t); }
static inline bool refuse() {
    if (!g_arm.load(std::memory_order_relaxed)) return false;
    const long k = g_cnt.fetch_add(1), f = g_fail.load();
    if (f >= 0 && (k == f || (g_persist.load() && k > f))) { errno = ENOMEM; return true; }
    return false;
}
#endif
static inline void acc(void* p, long long sign) {
#ifdef BWT_HOOKS
    if (!p) return;
    const long long n = (long long)malloc_usable_size(p) * sign; g_nlive.fetch_add(sign);
    if (!g_track.load(std::memory_order_relaxed)) return;
    const long long l = g_live.fetch_add(n) + n; long long pk = g_peak.load(); while (l > pk && !g_peak.compare_exchange_weak(pk, l)) {}
    if (sign > 0) g_sum.fetch_add(n);
#else
    (void)p; (void)sign;
#endif
}
#ifdef BWT_HOOKS
extern "C" void* malloc(size_t n) { if (refuse()) return nullptr; void* p = __libc_malloc(n); acc(p, 1); return p; }
extern "C" void* calloc(size_t a, size_t b) { if (refuse()) return nullptr; void* p = __libc_calloc(a, b); acc(p, 1); return p; }
extern "C" void free(void* p) { acc(p, -1); __libc_free(p); }
extern "C" void* realloc(void* p, size_t n) {
    if (!p) return malloc(n);
    if (!n) { free(p); return nullptr; }
    if (refuse()) return nullptr;
    acc(p, -1); void* q = __libc_realloc(p, n); acc(q ? q : p, 1); return q; }
extern "C" void* memalign(size_t al, size_t n) { if (refuse()) return nullptr; void* p = __libc_memalign(al, n); acc(p, 1); return p; }
extern "C" void* aligned_alloc(size_t al, size_t n) { return memalign(al, n); }
extern "C" int posix_memalign(void** pp, size_t al, size_t n) { void* p = memalign(al, n); if (!p) return ENOMEM; *pp = p; return 0; }
#endif
static void track_on() { g_live = 0; g_peak = 0; g_sum = 0; g_track = true; }
static void track_off() { g_track = false; }

// ---- inputs ----
static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint64_t rnd() { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static std::vector<uint8_t> gen(int kind, size_t n) {
    static const char* w[] = {"the ", "block ", "Archive ", "genome ", "of ", "and\n", "Context ", "BURROWS\r\n"};
    std::vector<uint8_t> p(n);
    for (size_t i = 0; i < n; ) {
        if (kind == 0) { const char* s = w[rnd() % 6]; while (*s && i < n) p[i++] = (uint8_t)*s++; }          // text
        else if (kind == 1) { const char* s = w[rnd() % 8]; while (*s && i < n) p[i++] = (uint8_t)*s++; }     // text, CRLF lines
        else if (kind == 2) { p[i++] = "ACGT"[rnd() % 4]; if (i % 61 == 0 && i < n) p[i++] = '\n'; }          // DNA lines
        else if (kind == 3) p[i++] = (uint8_t)rnd();                                                           // random: stored
        else { p[i] = (uint8_t)i; i++; }                                                                       // all byte values
    }
    return p;
}
static std::vector<uint8_t> compress22(const std::vector<uint8_t>& in, int threads, size_t cap = 0) {
    std::vector<uint8_t> z(cap ? cap : aceapex_compress_bound(in.size()));
    const int64_t r = aceapex_compress(in.data(), in.size(), z.data(), z.size(), 22, threads);
    if (r <= 0) { printf("compress level 22 failed %lld\n", (long long)r); exit(2); }
    z.resize((size_t)r); return z; }
static int nblocks_of_kind(const std::vector<uint8_t>& z, uint8_t kind) {
    const uint32_t nb = axb::rd32(z.data() + 24); const size_t head = 68 + 8 * ((size_t)nb + 1); int k = 0;
    for (uint32_t b = 0; b < nb; b++) if (z[head + (size_t)axb::rd64(z.data() + 68 + 8 * (size_t)b)] == kind) k++;
    return k; }

static int check_all(const std::vector<uint8_t>& in, const std::vector<uint8_t>& z1, const char* tag) {
    const size_t n = in.size(); int bad = 0; std::vector<uint8_t> o(n + 64);
    auto chk = [&](int64_t r, const char* what) { if (r != (int64_t)n || memcmp(o.data(), in.data(), n)) { printf("%s: %s rc %lld\n", tag, what, (long long)r); ++bad; } memset(o.data(), 0, o.size()); };
    chk(aceapex_decompress(z1.data(), z1.size(), o.data(), n), "decompress");
    chk(aceapex_decompress_mt(z1.data(), z1.size(), o.data(), n, 1), "mt 1");
    chk(aceapex_decompress_mt(z1.data(), z1.size(), o.data(), n, 4), "mt 4");
    chk(aceapex_decompress_ex(z1.data(), z1.size(), o.data(), n, 4, ACEAPEX_VERIFY_XXH3), "ex VERIFY");
    if (aceapex_decompress_mt(z1.data(), z1.size(), o.data(), n - 1, 1) != ACEAPEX_ERR_BUFFER) { printf("%s: short dst not ERR_BUFFER\n", tag); ++bad; }
    for (int r = 0; r < 60; r++) { const uint64_t off = rnd() % n, len = 1 + rnd() % (n - off);
        std::vector<uint8_t> g((size_t)len); if (aceapex_decompress_region(z1.data(), z1.size(), g.data(), g.size(), off, len) != (int64_t)len || memcmp(g.data(), in.data() + off, (size_t)len)) { printf("%s: region %llu+%llu\n", tag, (unsigned long long)off, (unsigned long long)len); ++bad; break; } }
    std::vector<aceapex_range_t> rg(20); std::vector<std::vector<uint8_t>> rb(20);
    for (int r = 0; r < 20; r++) { const uint64_t off = rnd() % n, len = rnd() % (n - off + 1); rb[r].resize((size_t)len + 1); rg[r].offset = off; rg[r].length = len; rg[r].dst = rb[r].data(); }
    const int64_t okn = aceapex_decompress_ranges(z1.data(), z1.size(), rg.data(), rg.size(), 4);
    bool rok = okn == 20; for (int r = 0; r < 20 && rok; r++) rok = rg[r].written == (int64_t)rg[r].length && !memcmp(rb[r].data(), in.data() + rg[r].offset, (size_t)rg[r].length);
    if (!rok) { printf("%s: ranges %lld\n", tag, (long long)okn); ++bad; }
    struct RC { const std::vector<uint8_t>* z; }; struct WC { std::vector<uint8_t> out; };
    RC rc{&z1}; WC wc;
    auto rdf = [](void* c, uint64_t off, void* buf, size_t len) -> int64_t { const std::vector<uint8_t>& z = *((RC*)c)->z; if (off >= z.size()) return 0; const size_t k = std::min<size_t>(len, z.size() - (size_t)off); memcpy(buf, z.data() + off, k); return (int64_t)k; };
    auto wrf = [](void* c, const void* buf, size_t len) -> int { WC* w = (WC*)c; w->out.insert(w->out.end(), (const uint8_t*)buf, (const uint8_t*)buf + len); return 0; };
    const int64_t sr = aceapex_decompress_stream(rdf, &rc, wrf, &wc, 4, ACEAPEX_STREAM_VERIFY);
    if (sr != (int64_t)n || wc.out != in) { printf("%s: stream rc %lld\n", tag, (long long)sr); ++bad; }
    aceapex_streams_t st; if (aceapex_decode_streams(z1.data(), z1.size(), &st) != ACEAPEX_ERR_DATA) { printf("%s: decode_streams accepted\n", tag); ++bad; aceapex_streams_free(&st); }
    return bad;
}
static int mode_api() {
    setenv("ACEAPEX_BS", "32768", 1);
    const size_t sizes[] = {1, 7, 4096, 32768, 32769, 100000, 300000}; int bad = 0, cases = 0, stored = 0, frames = 0;
    for (int kind = 0; kind < 5; kind++) for (size_t n : sizes) {
        const std::vector<uint8_t> in = gen(kind, n); ++cases; char tag[64]; snprintf(tag, sizeof tag, "kind %d n %zu", kind, n);
        const std::vector<uint8_t> z1 = compress22(in, 1), z4 = compress22(in, 4);
        if (z1 != z4) { printf("%s: 1 and 4 threads differ\n", tag); ++bad; continue; }
        if (axb::rd32(z1.data() + 8) != 5 || axb::rd32(z1.data() + 36) != 3) { printf("%s: not version 5 profile 3\n", tag); ++bad; continue; }
        if (z1.size() > aceapex_compress_bound(n)) { printf("%s: archive above compress_bound\n", tag); ++bad; }
        stored += nblocks_of_kind(z1, 0); frames += nblocks_of_kind(z1, 1);
        bad += check_all(in, z1, tag);
    }
    unsetenv("ACEAPEX_BS");
    { const std::vector<uint8_t> in = gen(0, (8u << 20) + 100); ++cases; const std::vector<uint8_t> z = compress22(in, 4);   // default blocks: 8 MiB + a 100 B tail
      if (axb::rd32(z.data() + 24) != 2 || axb::rd32(z.data() + 20) != (8u << 20)) { printf("8 MiB + 100: not 2 blocks of 8 MiB\n"); ++bad; }
      stored += nblocks_of_kind(z, 0); frames += nblocks_of_kind(z, 1); bad += check_all(in, z, "8 MiB + 100"); }
    { uint8_t z[256]; const int64_t r = aceapex_compress("", 0, z, sizeof z, 22, 1); uint8_t o[4];   // the empty input
      if (r != 68 || axb::rd32(z + 8) != 2 || aceapex_decompress(z, (size_t)r, o, sizeof o) != 0) { printf("empty: rc %lld\n", (long long)r); ++bad; } }
    const bool ok = !bad && stored > 0 && frames > 0;
    printf("head_bwt_roundtrip\t%s\t%d inputs (text, CRLF text, DNA, random, all byte values; 1 B .. 300 KB in 32 KiB blocks; 8 MiB + 100 B in 8 MiB blocks) + empty: 1 = 4 threads bytes, version 5, <= compress_bound, decompress / mt 1, 4 / ex VERIFY / 60 regions / 20 ranges / stream VERIFY equal, short dst ERR_BUFFER, decode_streams refused; %d frame and %d stored blocks; %d bad\n",
           ok ? "pass" : "fail", cases, frames, stored, bad);
    return ok ? 0 : 1;
}

// ---- mutants ----
struct Mut { const char* rule; bool ctl; std::vector<uint8_t> a; };
static void put32(std::vector<uint8_t>& a, size_t at, uint32_t v) { axb::wr32(a.data() + at, v); }
static void put64(std::vector<uint8_t>& a, size_t at, uint64_t v) { axb::wr64(a.data() + at, v); }
static void fix_hdr(std::vector<uint8_t>& a) { put32(a, 48, 0); put32(a, 48, axb::crc32c(a.data(), 68)); }
static void fix_tab(std::vector<uint8_t>& a) { const uint32_t nb = axb::rd32(a.data() + 24); put32(a, 44, axb::crc32c(a.data() + 68, 8 * ((size_t)nb + 1))); fix_hdr(a); }
static void fix_frame(std::vector<uint8_t>& a, size_t f) { put32(a, f + 48, 0); put32(a, f + 48, axb::crc32c(a.data() + f, 64)); }
static std::vector<Mut> mutants(const std::vector<uint8_t>& z) {
    std::vector<Mut> M; auto add = [&](const char* r, bool ctl, std::vector<uint8_t> a) { M.push_back({r, ctl, std::move(a)}); };
    const uint32_t nb = axb::rd32(z.data() + 24), bs = axb::rd32(z.data() + 20); const size_t head = 68 + 8 * ((size_t)nb + 1);
    auto boff = [&](uint32_t b) { return head + (size_t)axb::rd64(z.data() + 68 + 8 * (size_t)b); };
    size_t sb = 0, fb = 0; bool hs = false, hf = false;   // first stored block, first frame block
    for (uint32_t b = 0; b < nb; b++) { if (z[boff(b)] == 0 && !hs) { sb = boff(b); hs = true; } if (z[boff(b)] == 1 && !hf) { fb = boff(b); hf = true; } }
    std::vector<uint8_t> a;
    a = z; put32(a, 48, axb::rd32(z.data() + 48) ^ 1); add("header CRC32C wrong", true, a);
    a = z; a[29] ^= 1; add("a header byte changed under its CRC (xxhash)", false, a);
    a = z; put32(a, 36, 2); fix_hdr(a); add("profile != 3", false, a);
    a = z; put64(a, 12, 0); fix_hdr(a); add("orig_size 0", false, a);
    a = z; put32(a, 20, 0); fix_hdr(a); add("block_size 0", false, a);
    a = z; put32(a, 20, (8u << 20) + 1); fix_hdr(a); add("block_size above 8 MiB", false, a);
    a = z; put32(a, 24, nb + 1); fix_hdr(a); add("num_blocks != ceil(orig / bs)", false, a);
    a = z; put32(a, 40, (uint32_t)((uint64_t)ACEAPEX_BWT_MEM_LIMIT / 1024 + 1)); fix_hdr(a); add("mem_kib over ACEAPEX_BWT_MEM_LIMIT", true, a);
    a = z; put32(a, 40, 1); fix_hdr(a); add("mem_kib below a frame's need (per block)", true, a);
    a = z; a[60] = 1; fix_hdr(a); add("reserved u64 != 0", false, a);
    a = z; put64(a, 52, axb::rd64(z.data() + 52) + 1); fix_hdr(a); add("payload_size past the archive", false, a);
    a = z; a.resize(a.size() - 1); add("archive one byte short", false, a);
    a = z; a.push_back(0); add("archive one byte long", false, a);
    a = z; put32(a, 44, axb::rd32(z.data() + 44) ^ 1); fix_hdr(a); add("table CRC32C wrong", true, a);
    a = z; put64(a, 68, 1); fix_tab(a); add("table offs[0] != 0", false, a);
    if (nb >= 2) { a = z; put64(a, 68 + 8, 0); fix_tab(a); add("table not strictly increasing (empty block)", false, a); }
    a = z; put64(a, 68 + 8 * (size_t)nb, axb::rd64(z.data() + 68 + 8 * (size_t)nb) - 1); fix_tab(a); add("table end != payload_size", false, a);
    a = z; a[boff(0)] = 2; add("block kind 2", false, a);
    a = z; a[boff(0)] = 0xFF; add("block kind 255", false, a);
    if (hs) {
        a = z; a[sb + 1] ^= 1; add("stored block CRC32C wrong", false, a);
        a = z; a[sb + 5] ^= 1; add("stored block byte changed under its CRC", false, a);
        // a stored block one byte longer: the next offsets move, the table and header CRCs recomputed
        a = z; { const size_t at = sb + 5; a.insert(a.begin() + (ptrdiff_t)at, 0);
                 for (uint32_t b = 0; b <= nb; b++) { const size_t o = head + (size_t)axb::rd64(a.data() + 68 + 8 * (size_t)b); if (o > sb) put64(a, 68 + 8 * (size_t)b, axb::rd64(a.data() + 68 + 8 * (size_t)b) + 1); }
                 put64(a, 52, axb::rd64(a.data() + 52) + 1); fix_tab(a); }
        add("stored block length != 5 + blen(b)", false, a);
    }
    if (hf) { const size_t f = fb + 1;
        a = z; a[f] ^= 1; add("frame magic", false, a);
        a = z; a[f + 48] ^= 1; add("frame header CRC32C wrong", false, a);
        a = z; a[f + 64 + 4 * axb::rd32(z.data() + f + 28) + 1] ^= 1; add("frame body byte (body CRC32C)", false, a);
        a = z; put32(a, f + 8, axb::rd32(z.data() + f + 8) - 1); fix_frame(a, f); add("frame orig_n != the block's size", false, a);
        a = z; put32(a, f + 12, 1u << 24); fix_frame(a, f); add("frame trans_n inflated to 2^24 (need over mem_kib)", false, a);
        a = z; put32(a, f + 24, axb::rd32(z.data() + f + 24) * 2); fix_frame(a, f); add("frame r != the smallest power of two", false, a);
        a = z; put32(a, f + 28, axb::rd32(z.data() + f + 28) + 1); fix_frame(a, f); add("frame index_count != 1 + (trans_n - 1) / r", false, a);
        a = z; put32(a, f + 32, 7); fix_frame(a, f); add("frame filter 7", false, a);
        a = z; put32(a, f + 36, 9); fix_frame(a, f); add("frame entropy 9", false, a);
        a = z; put32(a, f + 40, axb::rd32(z.data() + f + 40) ^ 1); fix_frame(a, f); add("frame original CRC32C wrong", false, a);
        a = z; a[f + 52] = 1; fix_frame(a, f); add("frame reserved != 0", false, a);
        a = z; put32(a, f + 64, 0); fix_frame(a, f); add("frame index 0 (outside 1..trans_n)", false, a);
    }
    (void)bs; return M;
}
static int mode_reject() {
    setenv("ACEAPEX_BS", "32768", 1);
    std::vector<uint8_t> in = gen(1, 32768); const std::vector<uint8_t> r = gen(3, 32768), t = gen(0, 50000);   // frame, stored, frame blocks
    in.insert(in.end(), r.begin(), r.end()); in.insert(in.end(), t.begin(), t.end());
    const std::vector<uint8_t> z = compress22(in, 1);
    std::vector<uint8_t> o(in.size() + 64);
    if (aceapex_decompress_ex(z.data(), z.size(), o.data(), in.size(), 1, ACEAPEX_VERIFY_XXH3) != (int64_t)in.size() || nblocks_of_kind(z, 0) == 0 || nblocks_of_kind(z, 1) == 0) {
        printf("head_bwt_reject\tfail\tthe unmutated archive does not decode or lacks a stored or a frame block\n"); return 1; }
    int refused = 0, accepted = 0, ctl_accepted = 0, nctl = 0, n = 0;
    for (const Mut& m : mutants(z)) { ++n; nctl += m.ctl;
        const int64_t r1 = aceapex_decompress_ex(m.a.data(), m.a.size(), o.data(), in.size(), 1, ACEAPEX_VERIFY_XXH3);
        const int64_t r2 = aceapex_decompress_mt(m.a.data(), m.a.size(), o.data(), in.size(), 4);
        const int64_t r3 = aceapex_decompress_region(m.a.data(), m.a.size(), o.data(), in.size(), 0, in.size());
        if (r1 == ACEAPEX_ERR_DATA && r2 == ACEAPEX_ERR_DATA && r3 == ACEAPEX_ERR_DATA) ++refused;
        else { ++accepted; if (m.ctl) ++ctl_accepted;
#ifndef AX_BWT_HDR_NO_CHECK
               printf("  not refused: %s (ex %lld, mt %lld, region %lld)\n", m.rule, (long long)r1, (long long)r2, (long long)r3);
#endif
        }
    }
#ifdef AX_BWT_HDR_NO_CHECK
    const bool ok = ctl_accepted == nctl && nctl == 4;   // the control: exactly the checks compiled out let their mutants through
    printf("head_bwt_reject_control\t%s\t%d mutants with the header CRC, table CRC and memory checks compiled out: %d of their %d mutants accepted (%d accepted in all)\n", ok ? "pass" : "fail", n, ctl_accepted, nctl, accepted);
#else
    const bool ok = accepted == 0;
    printf("head_bwt_reject\t%s\t%d mutants, one per refusal rule (header and CRC, memory, table, block kind, stored block, frame header, CRCs, r and indexes): %d refused (ERR_DATA from ex VERIFY, mt 4 and region), %d not\n", ok ? "pass" : "fail", n, refused, accepted);
#endif
    return ok ? 0 : 1;
}

static int mode_mem() {
    const std::vector<uint8_t> in = gen(0, 8u << 20);   // one block of 8 MiB text: a filter, the largest frame buffers
    const std::vector<uint8_t> z = compress22(in, 1);
    const uint64_t decl = (uint64_t)axb::rd32(z.data() + 40) * 1024;
    std::vector<uint8_t> o(in.size());
    track_on(); const int64_t r = aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 1); track_off();
    const long long pk1 = g_peak.load(); const bool eq1 = r == (int64_t)in.size() && o == in;
    setenv("ACEAPEX_BS", "2097152", 1); const std::vector<uint8_t> z4 = compress22(in, 4); unsetenv("ACEAPEX_BS");   // 4 blocks of 2 MiB
    const uint64_t decl4 = (uint64_t)axb::rd32(z4.data() + 40) * 1024;
    track_on(); const int64_t r4 = aceapex_decompress_mt(z4.data(), z4.size(), o.data(), o.size(), 4); track_off();
    const long long pk4 = g_peak.load(); const bool eq4 = r4 == (int64_t)in.size() && o == in;
    std::vector<uint8_t> big = z; axb::wr32(big.data() + 40, (uint32_t)((uint64_t)ACEAPEX_BWT_MEM_LIMIT / 1024 + 1)); fix_hdr(big);
    track_on(); const int64_t rb = aceapex_decompress_mt(big.data(), big.size(), o.data(), o.size(), 1); track_off(); const long long sb = g_sum.load();
    std::vector<uint8_t> fr = z; { const size_t f = 68 + 16 + 1; axb::wr32(fr.data() + f + 12, 1u << 24); fix_frame(fr, f); }   // trans_n 2^24: need > mem_kib
    track_on(); const int64_t rf = aceapex_decompress_mt(fr.data(), fr.size(), o.data(), o.size(), 1); track_off(); const long long sf = g_sum.load();
#ifdef AX_BWT_HDR_NO_CHECK
    const bool ok = sb >= (8ll << 20);   // the control: with the checks compiled out the over-limit archive reaches the frame's buffers
    printf("head_bwt_memlimit_control\t%s\tover-limit mem_kib with the checks compiled out: rc %lld, %lld B allocated in the call\n", ok ? "pass" : "fail", (long long)rb, sb);
#else
    const bool ok = eq1 && eq4 && pk1 <= (long long)decl && pk4 <= 4 * (long long)decl4 && rb == ACEAPEX_ERR_DATA && sb < (1 << 20) && rf == ACEAPEX_ERR_DATA && sf < (1 << 20);
    printf("head_bwt_memlimit\t%s\t8 MiB text, 1 thread: peak %lld B <= mem_kib %llu B (%s); 4 blocks of 2 MiB, 4 threads: peak %lld B <= 4 x mem_kib %llu B (%s); mem_kib over the %llu B limit refused (rc %lld, %lld B allocated); frame need over mem_kib refused (rc %lld, %lld B allocated)\n",
           ok ? "pass" : "fail", pk1, (unsigned long long)decl, eq1 ? "bytes equal" : "BYTES DIFFER", pk4, (unsigned long long)(4 * decl4), eq4 ? "bytes equal" : "BYTES DIFFER",
           (unsigned long long)ACEAPEX_BWT_MEM_LIMIT, (long long)rb, sb, (long long)rf, sf);
#endif
    return ok ? 0 : 1;
}

// ---- allocation refused: every k, once and from k on ----
static int mode_allocfail() {
    setenv("ACEAPEX_BS", "16384", 1);
    std::vector<uint8_t> in = gen(1, 16384); const std::vector<uint8_t> r = gen(3, 16384); in.insert(in.end(), r.begin(), r.end());   // 2 blocks: frame, stored
    const std::vector<uint8_t> z = compress22(in, 1);
    struct Case { const char* name; std::function<int64_t()> fn; std::function<bool(int64_t)> right; };
    std::vector<uint8_t> o(in.size()), zz(aceapex_compress_bound(in.size()));
    std::vector<Case> C = {
        {"compress 1t", [&] { return aceapex_compress(in.data(), in.size(), zz.data(), zz.size(), 22, 1); }, [&](int64_t x) { return x == (int64_t)z.size() && !memcmp(zz.data(), z.data(), z.size()); }},
        {"compress 4t", [&] { return aceapex_compress(in.data(), in.size(), zz.data(), zz.size(), 22, 4); }, [&](int64_t x) { return x == (int64_t)z.size() && !memcmp(zz.data(), z.data(), z.size()); }},
        {"decompress 1t", [&] { memset(o.data(), 0, o.size()); return aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 1); }, [&](int64_t x) { return x == (int64_t)in.size() && o == in; }},
        {"decompress 4t", [&] { memset(o.data(), 0, o.size()); return aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 4); }, [&](int64_t x) { return x == (int64_t)in.size() && o == in; }},
        {"region", [&] { memset(o.data(), 0, o.size()); return aceapex_decompress_region(z.data(), z.size(), o.data(), o.size(), 100, 25000); }, [&](int64_t x) { return x == 25000 && !memcmp(o.data(), in.data() + 100, 25000); }},
    };
    long runs = 0, bad = 0, refusals_seen = 0;
    for (const Case& c : C) {
        for (int w = 0; w < 2; w++) c.fn();                                    // warm-up, as alloc_fail_test: lazy statics, glibc's thread stack cache
        const long live0 = (long)g_nlive.load(); g_cnt = 0; g_fail = -1; g_arm = true; const int64_t r0 = c.fn(); g_arm = false; const long N = g_cnt.load();
        if (!c.right(r0)) { printf("  %s: unarmed run wrong (%lld)\n", c.name, (long long)r0); ++bad; continue; }
        for (int persist = 0; persist < 2; persist++) for (long k = 0; k < N; k++) {
            g_cnt = 0; g_fail = k; g_persist = persist != 0; g_arm = true; const int64_t x = c.fn(); g_arm = false; ++runs;
            const bool ok = c.right(x) || x == ACEAPEX_ERR_MEMORY || x == ACEAPEX_ERR_DATA; if (x < 0) ++refusals_seen;
            if (!ok) { ++bad; if (bad < 10) printf("  %s: k %ld %s -> %lld\n", c.name, k, persist ? "from k on" : "once", (long long)x); }
            if ((long)g_nlive.load() != live0) { ++bad; if (bad < 10) printf("  %s: k %ld %s: %ld allocations live after the call\n", c.name, k, persist ? "from k on" : "once", (long)g_nlive.load() - live0); }
        }
    }
    g_persist = false;
    const bool ok = bad == 0 && refusals_seen > 0;
    printf("head_bwt_alloc_fail\t%s\t5 entry points (compress 1 and 4 threads, decompress 1 and 4 threads, region), allocation k refused once and from k on for every k: %ld runs, %ld ended in an error code, %ld wrong / leaking / aborted\n",
           ok ? "pass" : "fail", runs, refusals_seen, bad);
    return ok ? 0 : 1;
}

int main(int argc, char** argv) {
    const std::string m = argc > 1 ? argv[1] : "";
    if (m == "api") return mode_api();
    if (m == "reject") return mode_reject();
#ifdef BWT_HOOKS
    if (m == "mem") return mode_mem();
    if (m == "allocfail") return mode_allocfail();
#else
    if (m == "mem" || m == "allocfail") { fprintf(stderr, "bwt_test %s: glibc only (malloc over __libc_*)\n", m.c_str()); return 2; }
#endif
    fprintf(stderr, "usage: bwt_test api|reject|mem|allocfail\n"); return 2;
}
