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
// Version 7 (BWT-TAR-1, FORMAT_BWT 6): blocks along the records of a tar.
//   bwt_test api7      head_bwt7_roundtrip: three tars (records of 3 MiB / 9 MiB / 100 KB random / 5 MiB DNA / 2 KB text; 300 records
//                      of 40 KB; a tar of 1 MB that stays version 5) through compress 1 = 4 threads, version 7 (or 5), the blocks at
//                      record ends, and every read path of check_all
//   bwt_test tarcut    head_bwt7_tarcut: axb::tar_blocks on built tars: not a tar -> no blocks; a record of 70 MiB -> pieces of
//                      2^26; cuts only at record ends; a bad checksum ends the records (the rest after them joins); invariants
//   bwt_test reject7   head_bwt7_reject: one mutant per version-7 refusal rule (FORMAT_BWT 6.1); control (-DAX_BWT_HDR_NO_CHECK):
//                      exactly the header CRC, table CRC and memory mutants decode
//   bwt_test mem7      head_bwt7_memlimit: peak on 1 thread <= mem_kib; with ACEAPEX_BWT7_TOTAL_MEM (the build's) the threads that
//                      decode at once are bounded: peak on 8 threads <= max(1, TOTAL / mem_kib) x mem_kib; mem_kib over
//                      ACEAPEX_BWT7_MEM_LIMIT refused with < 1 MiB allocated; control: with the checks compiled out it allocates
//   bwt_test allocfail7 head_bwt7_alloc_fail: compress / decompress 1 and 4 threads / region of a version-7 archive, allocation k
//                      refused once and from k on
//   bwt_test cld2      head_bwt7_cld2_roundtrip: method 2 (CLD2, FORMAT_BWT 6.5) forced on every block (ACEAPEX_BWT7_CLD=force,
//                      tuning build) of three tars, and its probe off / default: 1 = 4 threads bytes, kinds as asked, every read path
//   bwt_test cld2rej   head_bwt7_cld2_reject: one mutant per method-2 rule (hashes recomputed where the rule is behind them); control
//                      (-DAX_BWT_HDR_NO_CHECK): only the need > mem_kib mutant decodes
//   bwt_test cld2mem   head_bwt7_cld2_memlimit: decode peak of method-2 blocks <= mem_kib on 1 thread; need over mem_kib refused before
//                      the record's buffers; head_bwt7_cld2_alloc_fail: allocation k refused once and from k on, decompress 1 / 4 / region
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


// ==== version 7 (BWT-TAR-1) ====
// a ustar archive of the given records (name, data): header checksum as tar writes it, data padded to 512, two end blocks
static std::vector<uint8_t> make_tar(const std::vector<std::pair<std::string, std::vector<uint8_t>>>& recs, bool end_blocks = true) {
    std::vector<uint8_t> t;
    for (const auto& r : recs) {
        uint8_t h[512] = {0}; snprintf((char*)h, 100, "%s", r.first.c_str()); memcpy(h + 100, "0000644", 7); memcpy(h + 108, "0001750", 7); memcpy(h + 116, "0001750", 7);
        snprintf((char*)h + 124, 12, "%011llo", (unsigned long long)r.second.size()); memcpy(h + 136, "14732451060", 11); h[156] = '0';
        memcpy(h + 257, "ustar", 6); memcpy(h + 263, "00", 2); memset(h + 148, ' ', 8);
        unsigned sum = 0; for (int i = 0; i < 512; i++) sum += h[i]; snprintf((char*)h + 148, 8, "%06o", sum); h[155] = ' ';
        t.insert(t.end(), h, h + 512); t.insert(t.end(), r.second.begin(), r.second.end()); t.resize((t.size() + 511) / 512 * 512, 0);
    }
    if (end_blocks) t.resize(t.size() + 1024, 0);
    return t;
}
static std::vector<uint64_t> record_ends(const std::vector<uint8_t>& t) {   // the end of every record (header + padded data)
    std::vector<uint64_t> e; uint64_t o = 0, sz;
    while (t.size() - o >= 512 && axb::tar_record(t.data() + o, sz)) { o += 512 + (sz + 511) / 512 * 512; e.push_back(o); }
    return e;
}
// version 7: the original table at its place
static uint64_t sorig7(const std::vector<uint8_t>& z, uint32_t b) { const uint32_t nb = axb::rd32(z.data() + 24); return axb::rd64(z.data() + 68 + 8 * ((size_t)nb + 1) + 8 * (size_t)b); }
static int nblocks7_of_kind(const std::vector<uint8_t>& z, uint8_t kind) {
    const uint32_t nb = axb::rd32(z.data() + 24); const size_t head = 68 + 16 * ((size_t)nb + 1); int k = 0;
    for (uint32_t b = 0; b < nb; b++) if (z[head + (size_t)axb::rd64(z.data() + 68 + 8 * (size_t)b)] == kind) k++;
    return k; }
static std::vector<uint8_t> tar_mixed() {   // 3 MiB text, 9 MiB text (its own block), 100 KB random (stored), 5 MiB DNA, 2 KB text
    return make_tar({{"a.txt", gen(0, 3u << 20)}, {"big.txt", gen(1, 9u << 20)}, {"r.bin", gen(3, 100000)}, {"g.fa", gen(2, 5u << 20)}, {"z.txt", gen(0, 2048)}}); }
static int mode_api7() {
    int bad = 0, cases = 0, v7 = 0, frames = 0, stored = 0;
    std::vector<std::pair<std::string, std::vector<uint8_t>>> many; for (int i = 0; i < 300; i++) many.push_back({"f" + std::to_string(i), gen(i % 3, 40000)});
    const std::vector<std::vector<uint8_t>> tars = {tar_mixed(), make_tar(many), make_tar({{"s.txt", gen(0, 1000000)}})};
    for (size_t i = 0; i < tars.size(); i++) {
        const std::vector<uint8_t>& in = tars[i]; ++cases; char tag[64]; snprintf(tag, sizeof tag, "tar %zu (%zu B)", i, in.size());
        const std::vector<uint8_t> z1 = compress22(in, 1), z4 = compress22(in, 4);
        if (z1 != z4) { printf("%s: 1 and 4 threads differ\n", tag); ++bad; continue; }
        const uint32_t ver = axb::rd32(z1.data() + 8), want = i == 2 ? 5 : 7;
        if (ver != want || axb::rd32(z1.data() + 36) != 3) { printf("%s: version %u, want %u\n", tag, ver, want); ++bad; continue; }
        if (z1.size() > aceapex_compress_bound(in.size())) { printf("%s: above compress_bound\n", tag); ++bad; }
        if (ver == 7) { ++v7; const uint32_t nb = axb::rd32(z1.data() + 24), bs = axb::rd32(z1.data() + 20); const std::vector<uint64_t> ends = record_ends(in);
            uint64_t mx = 0;
            for (uint32_t b = 1; b < nb; b++) { const uint64_t c = sorig7(z1, b); bool at_end = false; for (uint64_t e : ends) at_end |= e == c; if (!at_end) { printf("%s: block %u starts at %llu, not a record end\n", tag, b, (unsigned long long)c); ++bad; } }
            for (uint32_t b = 0; b < nb; b++) mx = std::max<uint64_t>(mx, sorig7(z1, b + 1) - sorig7(z1, b));
            if (mx != bs || bs > axb::BS7_MAX || sorig7(z1, nb) != in.size()) { printf("%s: block sizes (max %llu, bs %u)\n", tag, (unsigned long long)mx, bs); ++bad; }
            if (i == 0 && nb != 3) { printf("%s: %u blocks, want 3 (3 MiB text | 9 MiB | the rest)\n", tag, nb); ++bad; }
            frames += nblocks7_of_kind(z1, 1); stored += nblocks7_of_kind(z1, 0); }
        bad += check_all(in, z1, tag);
    }
    const bool ok = !bad && v7 == 2 && frames > 0;
    printf("head_bwt7_roundtrip\t%s\t%d tars (5 records 3 MiB .. 2 KB with a 9 MiB record of its own and a random one; 300 records of 40 KB; 1 MB -> version 5): 1 = 4 threads bytes, %d version 7 with blocks cut at record ends, <= compress_bound, decompress / mt 1, 4 / ex VERIFY / 60 regions / 20 ranges / stream VERIFY equal; %d frame and %d stored blocks; %d bad\n",
           ok ? "pass" : "fail", cases, v7, frames, stored, bad);
    return ok ? 0 : 1;
}
static int mode_tarcut() {
    int bad = 0, n = 0; auto inv = [&](const std::vector<uint8_t>& t, const std::vector<uint64_t>& st, const char* tag, bool cuts_at_records) {
        ++n; if (st.size() < 2 || st.front() != 0 || st.back() != t.size()) { printf("%s: ends\n", tag); ++bad; return; }
        const std::vector<uint64_t> e = record_ends(t);
        for (size_t b = 0; b + 1 < st.size(); b++) { if (st[b + 1] <= st[b] || st[b + 1] - st[b] > axb::BS7_MAX) { printf("%s: block %zu size\n", tag, b); ++bad; }
            if (b > 0 && cuts_at_records) { bool ok = false; for (uint64_t x : e) ok |= x == st[b]; if (!ok) { printf("%s: cut %llu not at a record end\n", tag, (unsigned long long)st[b]); ++bad; } } } };
    { std::vector<uint8_t> x = gen(0, 100000); if (!axb::tar_blocks(x.data(), x.size()).empty()) { printf("not a tar: blocks\n"); ++bad; } ++n; }
    { std::vector<uint8_t> t = make_tar({{"huge", std::vector<uint8_t>(70u << 20, 'x')}, {"t", gen(0, 1000)}}); const auto st = axb::tar_blocks(t.data(), t.size());
      inv(t, st, "70 MiB record", false); if (st.size() != 4 || st[1] != axb::BS7_MAX) { printf("70 MiB record: %zu blocks (want 3: 2^26, the rest of the record, the next record), second at %llu\n", st.size() - 1, (unsigned long long)(st.size() > 1 ? st[1] : 0)); ++bad; } }
    { std::vector<uint8_t> t = tar_mixed(); const auto st = axb::tar_blocks(t.data(), t.size()); inv(t, st, "mixed", true); if (st.size() != 4) { printf("mixed: %zu blocks\n", st.size() - 1); ++bad; } }
    { std::vector<uint8_t> t = make_tar({{"a", gen(0, 9u << 20)}, {"b", gen(0, 5000)}}, false); t[512 + (9u << 20) + 148] ^= 1;   // the second header's checksum broken
      const auto st = axb::tar_blocks(t.data(), t.size()); inv(t, st, "bad checksum", false); if (st.size() != 2) { printf("bad checksum: %zu blocks (the rest joins)\n", st.size() - 1); ++bad; } }
    { std::vector<std::pair<std::string, std::vector<uint8_t>>> v; for (int i = 0; i < 40; i++) v.push_back({"s" + std::to_string(i), gen(0, 1u << 20)});
      std::vector<uint8_t> t = make_tar(v); const auto st = axb::tar_blocks(t.data(), t.size()); inv(t, st, "40 x 1 MiB", true);
      for (size_t b = 0; b + 2 < st.size(); b++) if (st[b + 1] - st[b] < axb::TAR_MIN) { printf("40 x 1 MiB: block %zu below TAR_MIN\n", b); ++bad; } }
    const bool ok = bad == 0;
    printf("head_bwt7_tarcut\t%s\t%d layouts (not a tar; a 70 MiB record cut at 2^26; mixed records with one of 9 MiB; a broken second checksum; 40 records of 1 MiB): blocks of 1 .. 2^26 covering the input, cuts at record ends, blocks of small records >= TAR_MIN but the last; %d bad\n", ok ? "pass" : "fail", n, bad);
    return ok ? 0 : 1;
}
static void fix_tab7(std::vector<uint8_t>& a) { const uint32_t nb = axb::rd32(a.data() + 24); put32(a, 44, axb::crc32c(a.data() + 68, 16 * ((size_t)nb + 1))); fix_hdr(a); }
static int mode_reject7() {
    std::vector<std::pair<std::string, std::vector<uint8_t>>> rv = {{"a", gen(1, 9u << 20)}, {"r", gen(3, 40000)}, {"b", gen(0, 50000)}};
    const std::vector<uint8_t> in = make_tar(rv), z = compress22(in, 1);
    std::vector<uint8_t> o(in.size() + 64);
    if (axb::rd32(z.data() + 8) != 7 || aceapex_decompress_ex(z.data(), z.size(), o.data(), in.size(), 1, ACEAPEX_VERIFY_XXH3) != (int64_t)in.size()) {
        printf("head_bwt7_reject\tfail\tthe unmutated archive is not version 7 or does not decode\n"); return 1; }
    const uint32_t nb = axb::rd32(z.data() + 24), bs = axb::rd32(z.data() + 20); const size_t st = 68 + 8 * ((size_t)nb + 1), head = 68 + 16 * ((size_t)nb + 1);
    std::vector<Mut> M; auto add = [&](const char* r, bool ctl, std::vector<uint8_t> a) { M.push_back({r, ctl, std::move(a)}); }; std::vector<uint8_t> a;
    a = z; put32(a, 48, axb::rd32(z.data() + 48) ^ 1); add("header CRC32C wrong", true, a);
    a = z; put32(a, 20, 0); fix_hdr(a); add("block_size 0", false, a);
    a = z; put32(a, 20, axb::BS7_MAX + 1); fix_hdr(a); add("block_size above 2^26", false, a);
    a = z; put32(a, 20, bs - 1); fix_hdr(a); add("block_size below the largest block", false, a);
    a = z; put32(a, 20, bs + 1); fix_hdr(a); add("block_size above the largest block", false, a);
    a = z; put32(a, 24, 0); fix_hdr(a); add("num_blocks 0", false, a);
    a = z; put64(a, 12, nb - 1); fix_hdr(a); add("num_blocks above orig_size", false, a);
    a = z; put32(a, 40, (uint32_t)((uint64_t)ACEAPEX_BWT7_MEM_LIMIT / 1024 + 1)); fix_hdr(a); add("mem_kib over ACEAPEX_BWT7_MEM_LIMIT", true, a);
    a = z; put32(a, 44, axb::rd32(z.data() + 44) ^ 1); fix_hdr(a); add("table CRC32C wrong (both tables)", true, a);
    a = z; a[st + 8 * nb] ^= 1; add("original table byte under the table CRC", false, a);
    a = z; put64(a, st, 1); fix_tab7(a); add("original offs[0] != 0", false, a);
    a = z; put64(a, st + 8, axb::rd64(z.data() + st)); fix_tab7(a); add("original table not increasing", false, a);
    a = z; put64(a, st + 8 * (size_t)nb, axb::rd64(z.data() + st + 8 * (size_t)nb) - 1); fix_tab7(a); add("original table end != orig_size", false, a);
    a = z; put64(a, st + 8, axb::rd64(z.data() + st + 8) + 512); fix_tab7(a); add("a block's length != its frame's orig_n", false, a);
    a = z; a.resize(a.size() - 1); add("archive one byte short", false, a);
    a = z; a.push_back(0); add("archive one byte long", false, a);
    a = z; put32(a, 8, 5); fix_hdr(a); add("version 7 archive read as version 5", false, a);
    a = z; a[head + (size_t)axb::rd64(z.data() + 68)] = 2; add("block kind 2", false, a);
    int refused = 0, accepted = 0, ctl_accepted = 0, nctl = 0, n = 0;
    for (const Mut& m : M) { ++n; nctl += m.ctl;
        const int64_t r1 = aceapex_decompress_ex(m.a.data(), m.a.size(), o.data(), in.size(), 1, ACEAPEX_VERIFY_XXH3);
        const int64_t r2 = aceapex_decompress_mt(m.a.data(), m.a.size(), o.data(), in.size(), 4);
        const int64_t r3 = aceapex_decompress_region(m.a.data(), m.a.size(), o.data(), in.size(), 0, in.size());
        if (r1 == ACEAPEX_ERR_DATA && r2 == ACEAPEX_ERR_DATA && r3 == ACEAPEX_ERR_DATA) ++refused;
        else { ++accepted; if (m.ctl) ++ctl_accepted;
#ifndef AX_BWT_HDR_NO_CHECK
               printf("  not refused: %s (ex %lld, mt %lld, region %lld)\n", m.rule, (long long)r1, (long long)r2, (long long)r3);
#endif
        } }
#ifdef AX_BWT_HDR_NO_CHECK
    const bool ok = ctl_accepted == nctl && nctl == 3;
    printf("head_bwt7_reject_control\t%s\t%d version-7 mutants with the header CRC, table CRC and memory checks compiled out: %d of their %d mutants accepted (%d accepted in all)\n", ok ? "pass" : "fail", n, ctl_accepted, nctl, accepted);
#else
    const bool ok = accepted == 0;
    printf("head_bwt7_reject\t%s\t%d version-7 mutants, one per refusal rule (header, block_size = the largest block, num_blocks, memory, both tables under one CRC, the original table, block length = frame orig_n, size, kind): %d refused (ERR_DATA from ex VERIFY, mt 4 and region), %d not\n", ok ? "pass" : "fail", n, refused, accepted);
#endif
    return ok ? 0 : 1;
}
#ifdef BWT_HOOKS
static int mode_mem7() {
    std::vector<std::pair<std::string, std::vector<uint8_t>>> rv; for (int i = 0; i < 8; i++) rv.push_back({"m" + std::to_string(i), gen(0, (8u << 20) + 4096)});   // 8 records of their own
    const std::vector<uint8_t> in = make_tar(rv), z = compress22(in, 8);
    const uint64_t decl = (uint64_t)axb::rd32(z.data() + 40) * 1024, cap = std::max<uint64_t>(1, std::min<uint64_t>(8, (uint64_t)ACEAPEX_BWT7_TOTAL_MEM / decl));
    std::vector<uint8_t> o(in.size());
    track_on(); const int64_t r1 = aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 1); track_off(); const long long pk1 = g_peak.load(); const bool eq1 = r1 == (int64_t)in.size() && o == in;
    track_on(); const int64_t r8 = aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 8); track_off(); const long long pk8 = g_peak.load(); const bool eq8 = r8 == (int64_t)in.size() && o == in;
    std::vector<uint8_t> big = z; axb::wr32(big.data() + 40, (uint32_t)((uint64_t)ACEAPEX_BWT7_MEM_LIMIT / 1024 + 1)); fix_hdr(big);
    track_on(); const int64_t rb = aceapex_decompress_mt(big.data(), big.size(), o.data(), o.size(), 1); track_off(); const long long sb = g_sum.load();
#ifdef AX_BWT_HDR_NO_CHECK
    const bool ok = sb >= (8ll << 20);
    printf("head_bwt7_memlimit_control\t%s\tversion 7, mem_kib over the limit with the checks compiled out: rc %lld, %lld B allocated in the call\n", ok ? "pass" : "fail", (long long)rb, sb);
#else
    const bool ok = axb::rd32(z.data() + 8) == 7 && eq1 && eq8 && pk1 <= (long long)decl && pk8 <= (long long)(cap * decl) && rb == ACEAPEX_ERR_DATA && sb < (1 << 20);
    printf("head_bwt7_memlimit\t%s\t8 records of 8 MiB (8 blocks), 1 thread: peak %lld B <= mem_kib %llu B (%s); 8 threads under ACEAPEX_BWT7_TOTAL_MEM %llu B: at most %llu at once, peak %lld B <= %llu B (%s); mem_kib over the %llu B limit refused (rc %lld, %lld B allocated)\n",
           ok ? "pass" : "fail", pk1, (unsigned long long)decl, eq1 ? "bytes equal" : "BYTES DIFFER", (unsigned long long)ACEAPEX_BWT7_TOTAL_MEM, (unsigned long long)cap, pk8, (unsigned long long)(cap * decl), eq8 ? "bytes equal" : "BYTES DIFFER",
           (unsigned long long)ACEAPEX_BWT7_MEM_LIMIT, (long long)rb, sb);
#endif
    return ok ? 0 : 1;
}
static int mode_allocfail7() {
    const std::vector<uint8_t> in = make_tar({{"a", gen(1, 40000)}, {"r", gen(3, 30000)}, {"b", gen(0, 20000)}});
    // a version-7 archive needs a layout other than 8 MiB blocks; small inputs stay version 5, so the archive is built by hand from
    // the level-22 frames of its records: [a], [r + b + end] (blocks cut at record ends, as tar_blocks would for larger records)
    const std::vector<uint64_t> e = record_ends(in); const uint64_t cut = e[0];
    std::vector<std::vector<uint8_t>> blk(2); uint64_t need[2] = {0, 0};
    if (axb::enc_block(in.data(), (size_t)cut, blk[0], need[0], axb::mem_limit7()) || axb::enc_block(in.data() + cut, in.size() - (size_t)cut, blk[1], need[1], axb::mem_limit7())) { printf("head_bwt7_alloc_fail\tfail\tenc_block\n"); return 1; }
    const uint32_t nb = 2; const size_t head = 68 + 16 * 3; std::vector<uint8_t> z(head + blk[0].size() + blk[1].size());
    memcpy(z.data(), "ACEPX2\0\0", 8); axb::wr32(z.data() + 8, 7); axb::wr64(z.data() + 12, in.size()); axb::wr32(z.data() + 20, (uint32_t)std::max<uint64_t>(cut, in.size() - cut)); axb::wr32(z.data() + 24, nb);
    axb::wr64(z.data() + 28, OUR_CHECKSUM(in.data(), in.size())); axb::wr32(z.data() + 36, 3); axb::wr32(z.data() + 40, (uint32_t)std::max<uint64_t>(1, (std::max(need[0], need[1]) + 1023) / 1024));
    axb::wr64(z.data() + 52, blk[0].size() + blk[1].size()); axb::wr64(z.data() + 68, 0); axb::wr64(z.data() + 76, blk[0].size()); axb::wr64(z.data() + 84, blk[0].size() + blk[1].size());
    axb::wr64(z.data() + 92, 0); axb::wr64(z.data() + 100, cut); axb::wr64(z.data() + 108, in.size());
    memcpy(z.data() + head, blk[0].data(), blk[0].size()); memcpy(z.data() + head + blk[0].size(), blk[1].data(), blk[1].size());
    axb::wr32(z.data() + 44, axb::crc32c(z.data() + 68, 48)); axb::wr32(z.data() + 48, axb::crc32c(z.data(), 68));
    std::vector<uint8_t> o(in.size());
    if (aceapex_decompress_ex(z.data(), z.size(), o.data(), o.size(), 2, ACEAPEX_VERIFY_XXH3) != (int64_t)in.size() || o != in) { printf("head_bwt7_alloc_fail\tfail\tthe hand-built version-7 archive does not decode\n"); return 1; }
    struct Case { const char* name; std::function<int64_t()> fn; std::function<bool(int64_t)> right; };
    std::vector<Case> C = {
        {"decompress 1t", [&] { memset(o.data(), 0, o.size()); return aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 1); }, [&](int64_t x) { return x == (int64_t)in.size() && o == in; }},
        {"decompress 4t", [&] { memset(o.data(), 0, o.size()); return aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 4); }, [&](int64_t x) { return x == (int64_t)in.size() && o == in; }},
        {"region", [&] { memset(o.data(), 0, o.size()); return aceapex_decompress_region(z.data(), z.size(), o.data(), o.size(), cut - 100, 30000); }, [&](int64_t x) { return x == 30000 && !memcmp(o.data(), in.data() + cut - 100, 30000); }},
    };
    long runs = 0, bad = 0, refusals_seen = 0;
    for (const Case& c : C) {
        for (int w = 0; w < 2; w++) c.fn();
        const long live0 = (long)g_nlive.load(); g_cnt = 0; g_fail = -1; g_arm = true; const int64_t r0 = c.fn(); g_arm = false; const long N = g_cnt.load();
        if (!c.right(r0)) { printf("  %s: unarmed run wrong (%lld)\n", c.name, (long long)r0); ++bad; continue; }
        for (int persist = 0; persist < 2; persist++) for (long k = 0; k < N; k++) {
            g_cnt = 0; g_fail = k; g_persist = persist != 0; g_arm = true; const int64_t x = c.fn(); g_arm = false; ++runs;
            const bool ok = c.right(x) || x == ACEAPEX_ERR_MEMORY || x == ACEAPEX_ERR_DATA; if (x < 0) ++refusals_seen;
            if (!ok) { ++bad; if (bad < 10) printf("  %s: k %ld %s -> %lld\n", c.name, k, persist ? "from k on" : "once", (long long)x); }
            if ((long)g_nlive.load() != live0) { ++bad; if (bad < 10) printf("  %s: k %ld leaks\n", c.name, k); }
        }
    }
    g_persist = false;
    const bool ok = bad == 0 && refusals_seen > 0;
    printf("head_bwt7_alloc_fail\t%s\ta version-7 archive (2 blocks cut at a record end), 3 entry points (decompress 1 and 4 threads, region across the cut), allocation k refused once and from k on for every k: %ld runs, %ld ended in an error code, %ld wrong / leaking / aborted\n",
           ok ? "pass" : "fail", runs, refusals_seen, bad);
    return ok ? 0 : 1;
}
#endif

// ==== version 7, method 2 (CLD2) ====
static std::vector<uint8_t> compress22_cld(const std::vector<uint8_t>& in, int threads, const char* mode) {
    setenv("ACEAPEX_BWT7_CLD", mode, 1); std::vector<uint8_t> z = compress22(in, threads); unsetenv("ACEAPEX_BWT7_CLD"); return z; }
static std::vector<int> kinds7(const std::vector<uint8_t>& z) { const uint32_t nb = axb::rd32(z.data() + 24); const size_t head = 68 + 16 * ((size_t)nb + 1); std::vector<int> k;
    for (uint32_t b = 0; b < nb; b++) k.push_back(z[head + (size_t)axb::rd64(z.data() + 68 + 8 * (size_t)b)]); return k; }
static int mode_cld2() {
    int bad = 0, cases = 0, k2 = 0;
    std::vector<std::pair<std::string, std::vector<uint8_t>>> many; for (int i = 0; i < 300; i++) many.push_back({"f" + std::to_string(i), gen(i % 3, 40000)});
    const std::vector<std::vector<uint8_t>> tars = {tar_mixed(), make_tar(many), make_tar({{"a", gen(4, 3u << 20)}, {"b", gen(2, 9u << 20)}})};
    for (size_t i = 0; i < tars.size(); i++) {
        const std::vector<uint8_t>& in = tars[i];
        for (const char* m : {"force", "off", "default"}) { ++cases; char tag[64]; snprintf(tag, sizeof tag, "tar %zu %s", i, m);
            const bool dflt = !strcmp(m, "default"); const std::vector<uint8_t> z1 = dflt ? compress22(in, 1) : compress22_cld(in, 1, m), z4 = dflt ? compress22(in, 4) : compress22_cld(in, 4, m);
            if (z1 != z4) { printf("%s: 1 and 4 threads differ\n", tag); ++bad; continue; }
            if (axb::rd32(z1.data() + 8) != 7) { printf("%s: not version 7\n", tag); ++bad; continue; }
            const std::vector<int> k = kinds7(z1); int n2 = 0; for (int x : k) n2 += x == 2;
            if (!strcmp(m, "force") && n2 != (int)k.size()) { printf("%s: %d of %zu blocks method 2\n", tag, n2, k.size()); ++bad; }
            if (!strcmp(m, "off") && n2) { printf("%s: method 2 with ACEAPEX_BWT7_CLD=off\n", tag); ++bad; }
            k2 += n2; if (z1.size() > aceapex_compress_bound(in.size())) { printf("%s: above compress_bound\n", tag); ++bad; }
            bad += check_all(in, z1, tag); }
    }
    const bool ok = !bad && k2 > 0;
    printf("head_bwt7_cld2_roundtrip\t%s\t%d archives (3 tars x method 2 forced / off / the encoder's choice): 1 = 4 threads bytes, %d method-2 blocks, decompress / mt 1, 4 / ex VERIFY / 60 regions / 20 ranges / stream VERIFY equal; %d bad\n", ok ? "pass" : "fail", cases, k2, bad);
    return ok ? 0 : 1;
}
// the version-7 archive z with its block b's record replaced by r (offsets, tables, CRCs fixed)
static std::vector<uint8_t> with_record(const std::vector<uint8_t>& z, uint32_t b, const std::vector<uint8_t>& r) {
    const uint32_t nb = axb::rd32(z.data() + 24); const size_t head = 68 + 16 * ((size_t)nb + 1);
    std::vector<uint64_t> off(nb + 1); for (uint32_t i = 0; i <= nb; i++) off[i] = axb::rd64(z.data() + 68 + 8 * (size_t)i);
    std::vector<uint8_t> a(z.begin(), z.begin() + (long)head); int64_t d = (int64_t)r.size() - (int64_t)(off[b + 1] - off[b]);
    for (uint32_t i = 0; i < nb; i++) { if (i == b) a.insert(a.end(), r.begin(), r.end()); else a.insert(a.end(), z.begin() + (long)(head + off[i]), z.begin() + (long)(head + off[i + 1])); }
    for (uint32_t i = b + 1; i <= nb; i++) axb::wr64(a.data() + 68 + 8 * (size_t)i, off[i] + d);
    axb::wr64(a.data() + 52, axb::rd64(z.data() + 52) + d); fix_tab7(a); return a; }
static void fix_cld_hdr(std::vector<uint8_t>& r) { const uint32_t cnt = axb::rd32(r.data() + 5); const size_t h = 1 + 40 + 8 * (size_t)cnt; axb::wr64(r.data() + h - 8, ax_xxh3_64(r.data() + 1, h - 9)); }
static void fix_cld_frame(std::vector<uint8_t>& r, size_t f0, size_t f1) { axb::wr64(r.data() + f1 - 8, ax_xxh3_64(r.data() + f0, f1 - 8 - f0)); }
static int mode_cld2rej() {
    const std::vector<uint8_t> in = make_tar({{"a", gen(1, 9u << 20)}, {"b", gen(0, 300000)}}), z = compress22_cld(in, 1, "force");
    std::vector<uint8_t> o(in.size() + 64);
    if (axb::rd32(z.data() + 8) != 7 || kinds7(z)[0] != 2 || aceapex_decompress_ex(z.data(), z.size(), o.data(), in.size(), 1, ACEAPEX_VERIFY_XXH3) != (int64_t)in.size()) {
        printf("head_bwt7_cld2_reject\tfail\tthe unmutated archive is not version 7 with a method-2 block 0, or does not decode\n"); return 1; }
    const uint32_t nb = axb::rd32(z.data() + 24); const size_t head = 68 + 16 * ((size_t)nb + 1);
    const std::vector<uint8_t> r0(z.begin() + (long)(head + axb::rd64(z.data() + 68)), z.begin() + (long)(head + axb::rd64(z.data() + 76)));   // kind byte + record
    const uint32_t cnt = axb::rd32(r0.data() + 5); const size_t h = 1 + 40 + 8 * (size_t)cnt, f0 = h + (size_t)axb::rd64(r0.data() + 25), f1 = h + (size_t)axb::rd64(r0.data() + 33);
    std::vector<Mut> M; auto add = [&](const char* rule, bool ctl, std::vector<uint8_t> r) { M.push_back({rule, ctl, with_record(z, 0, r)}); }; std::vector<uint8_t> r;
    r = r0; r[1] ^= 1; add("record magic", false, r);
    r = r0; axb::wr32(r.data() + 5, cnt + 1); add("count != ceil(n / 2^24)", false, r);
    r = r0; axb::wr64(r.data() + 9, axb::rd64(r0.data() + 9) - 1); fix_cld_hdr(r); add("n != the block's length", false, r);
    r = r0; r[17] ^= 1; fix_cld_hdr(r); add("block XXH3 wrong", false, r);
    r = r0; r[h - 1] ^= 1; add("header XXH3 wrong", false, r);
    r = r0; axb::wr64(r.data() + 25, 1); fix_cld_hdr(r); add("offs[0] != 0", false, r);
    r = r0; axb::wr64(r.data() + 25 + 8 * (size_t)cnt, axb::rd64(r0.data() + 25 + 8 * (size_t)cnt) - 1); fix_cld_hdr(r); add("offs end != the frames' bytes", false, r);
    r = r0; r[f0 + 20] ^= 1; add("frame byte under its XXH3", false, r);
    r = r0; axb::wr32(r.data() + f0, axb::rd32(r0.data() + f0) - 1); fix_cld_frame(r, f0, f1); add("frame k != min(2^24, n)", false, r);
    r = r0; r[f0 + 4] ^= 1; fix_cld_frame(r, f0, f1); add("frame nf wrong", false, r);
    { const uint32_t nf = r0[f0 + 4]; const size_t e0 = f0 + 5 + nf;
      r = r0; r[f0 + 5] = 6; fix_cld_frame(r, f0, f1); add("filter 6", false, r);
      r = r0; r[e0] = 5; fix_cld_frame(r, f0, f1); add("tag 5", false, r);
      r = r0; r[e0 + 1] = 0; r[e0 + 2] = 0; r[e0 + 3] = 0; fix_cld_frame(r, f0, f1); add("E block of 0 bytes", false, r);
      r = r0; r[e0 + 3] = 0xFF; fix_cld_frame(r, f0, f1); add("E block past the frame's bytes", false, r);
      r = r0; axb::wr32(r.data() + e0 + 4, (axb::rd32(r0.data() + e0 + 1) & 0xFFFFFF) + 1); r[e0 + 7] = r0[e0 + 7]; fix_cld_frame(r, f0, f1); add("tc > bo", false, r);
      r = r0; r[e0 + 10] = 0xFF; r[e0 + 11] = 0xFF; r[e0 + 12] = 0x7F; fix_cld_frame(r, f0, f1); add("nc0 > tc", false, r); }
    r = r0; r.resize(r.size() - 1); add("record one byte short", false, r);
    { std::vector<uint8_t> a = z; axb::wr32(a.data() + 40, 1); fix_hdr(a); M.push_back({"need > mem_kib", true, a}); }
    { std::vector<uint8_t> v5 = compress22(gen(0, 50000), 1); const size_t hd = 68 + 16; std::vector<uint8_t> a(v5.begin(), v5.begin() + (long)hd); std::vector<uint8_t> rr = r0;   // kind 2 in a version-5 archive
      a.insert(a.end(), rr.begin(), rr.end()); axb::wr64(a.data() + 76, rr.size()); axb::wr64(a.data() + 52, rr.size()); fix_tab(a); M.push_back({"method 2 in version 5", false, a}); }
    int refused = 0, accepted = 0, ctl_accepted = 0, nctl = 0, n = 0;
    for (const Mut& m : M) { ++n; nctl += m.ctl; const size_t want = m.rule == std::string("method 2 in version 5") ? 50000 : in.size();
        const int64_t r1 = aceapex_decompress_ex(m.a.data(), m.a.size(), o.data(), want, 1, ACEAPEX_VERIFY_XXH3), r2 = aceapex_decompress_mt(m.a.data(), m.a.size(), o.data(), want, 4), r3 = aceapex_decompress_region(m.a.data(), m.a.size(), o.data(), want, 0, want);
        if (r1 == ACEAPEX_ERR_DATA && r2 == ACEAPEX_ERR_DATA && r3 == ACEAPEX_ERR_DATA) ++refused;
        else { ++accepted; if (m.ctl) ++ctl_accepted;
#ifndef AX_BWT_HDR_NO_CHECK
               printf("  not refused: %s (ex %lld, mt %lld, region %lld)\n", m.rule, (long long)r1, (long long)r2, (long long)r3);
#endif
        } }
#ifdef AX_BWT_HDR_NO_CHECK
    const bool ok = ctl_accepted == nctl && nctl == 1;
    printf("head_bwt7_cld2_reject_control\t%s\t%d method-2 mutants with the memory checks compiled out: %d of their %d accepted (%d accepted in all)\n", ok ? "pass" : "fail", n, ctl_accepted, nctl, accepted);
#else
    const bool ok = accepted == 0;
    printf("head_bwt7_cld2_reject\t%s\t%d method-2 mutants, one per rule (record header, counts, n, hashes, offsets, frame k / nf / filter / tag / E block / stream sizes, truncation, need over mem_kib, method 2 in version 5): %d refused (ERR_DATA from ex VERIFY, mt 4 and region), %d not\n", ok ? "pass" : "fail", n, refused, accepted);
#endif
    return ok ? 0 : 1;
}
#ifdef BWT_HOOKS
static int mode_cld2mem() {
    const std::vector<uint8_t> in = make_tar({{"a", gen(0, 9u << 20)}, {"b", gen(1, 9u << 20)}}), z = compress22_cld(in, 2, "force");
    const uint64_t decl = (uint64_t)axb::rd32(z.data() + 40) * 1024; std::vector<uint8_t> o(in.size());
    track_on(); const int64_t r1 = aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 1); track_off(); const long long pk1 = g_peak.load(); const bool eq = r1 == (int64_t)in.size() && o == in;
    std::vector<uint8_t> lo = z; axb::wr32(lo.data() + 40, 1); fix_hdr(lo);
    track_on(); const int64_t rl = aceapex_decompress_mt(lo.data(), lo.size(), o.data(), o.size(), 1); track_off(); const long long sl = g_sum.load();
    bool mem_ok = axb::rd32(z.data() + 8) == 7 && kinds7(z)[0] == 2 && eq && pk1 <= (long long)decl && rl == ACEAPEX_ERR_DATA && sl < (1 << 20);
#ifndef AX_BWT_HDR_NO_CHECK
    printf("head_bwt7_cld2_memlimit\t%s\t2 method-2 blocks of 9 MiB, 1 thread: peak %lld B <= mem_kib %llu B (%s); need over mem_kib refused (rc %lld, %lld B allocated)\n", mem_ok ? "pass" : "fail", pk1, (unsigned long long)decl, eq ? "bytes equal" : "BYTES DIFFER", (long long)rl, sl);
#endif
    // allocation refused, every k
    const std::vector<uint8_t> sin = make_tar({{"a", gen(1, 9u << 20)}, {"b", gen(0, 20000)}}), sz = compress22_cld(sin, 1, "force"); std::vector<uint8_t> so(sin.size());
    struct Case { const char* name; std::function<int64_t()> fn; std::function<bool(int64_t)> right; };
    std::vector<Case> C = {
        {"decompress 1t", [&] { return aceapex_decompress_mt(sz.data(), sz.size(), so.data(), so.size(), 1); }, [&](int64_t x) { return x == (int64_t)sin.size() && so == sin; }},
        {"region", [&] { return aceapex_decompress_region(sz.data(), sz.size(), so.data(), so.size(), 1000, 50000); }, [&](int64_t x) { return x == 50000 && !memcmp(so.data(), sin.data() + 1000, 50000); }},
    };
    long runs = 0, bad = 0, seen = 0;
    for (const Case& c : C) { for (int w = 0; w < 2; w++) c.fn();
        const long live0 = (long)g_nlive.load(); g_cnt = 0; g_fail = -1; g_arm = true; const int64_t r0 = c.fn(); g_arm = false; const long N = g_cnt.load();
        if (!c.right(r0)) { ++bad; continue; }
        for (int persist = 0; persist < 2; persist++) for (long k = 0; k < N; k++) { g_cnt = 0; g_fail = k; g_persist = persist != 0; g_arm = true; const int64_t x = c.fn(); g_arm = false; ++runs;
            if (x < 0) ++seen; if (!(c.right(x) || x == ACEAPEX_ERR_MEMORY || x == ACEAPEX_ERR_DATA)) ++bad; if ((long)g_nlive.load() != live0) ++bad; } }
    g_persist = false;
#ifndef AX_BWT_HDR_NO_CHECK
    printf("head_bwt7_cld2_alloc_fail\t%s\ta method-2 archive (9 MiB block), decompress 1 thread and region, allocation k refused once and from k on for every k: %ld runs, %ld ended in an error code, %ld wrong / leaking\n", bad == 0 && seen > 0 ? "pass" : "fail", runs, seen, bad);
#else
    (void)mem_ok; const bool ctl = sl >= (8ll << 20) || rl == (int64_t)in.size();
    printf("head_bwt7_cld2_memlimit_control\t%s\tneed over mem_kib with the checks compiled out: rc %lld, %lld B allocated\n", ctl ? "pass" : "fail", (long long)rl, sl); return ctl ? 0 : 1;
#endif
    return mem_ok && bad == 0 && seen > 0 ? 0 : 1;
}
#endif
int main(int argc, char** argv) {
    const std::string m = argc > 1 ? argv[1] : "";
    if (m == "api") return mode_api();
    if (m == "reject") return mode_reject();
    if (m == "api7") return mode_api7();
    if (m == "tarcut") return mode_tarcut();
    if (m == "reject7") return mode_reject7();
    if (m == "cld2") return mode_cld2();
    if (m == "cld2rej") return mode_cld2rej();
#ifdef BWT_HOOKS
    if (m == "mem") return mode_mem();
    if (m == "allocfail") return mode_allocfail();
    if (m == "mem7") return mode_mem7();
    if (m == "allocfail7") return mode_allocfail7();
    if (m == "cld2mem") return mode_cld2mem();
#else
    if (m == "mem" || m == "allocfail" || m == "mem7" || m == "allocfail7" || m == "cld2mem") { fprintf(stderr, "bwt_test %s: glibc only (malloc over __libc_*)\n", m.c_str()); return 2; }
#endif
    fprintf(stderr, "usage: bwt_test api|reject|mem|allocfail|api7|tarcut|reject7|mem7|allocfail7\n"); return 2;
}
