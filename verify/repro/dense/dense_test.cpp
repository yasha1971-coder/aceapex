// dense_test.cpp - claims of the DENSE profile (ACEPX2 header version 9, docs/FORMAT_DENSE.md, ACEAPEX-DENSEL-LEVEL-1; from TRINITY-DENSEL-EMBED-1) through the public C API.
//   dense_test api       head_dense_roundtrip: deterministic inputs (1 B .. 300 KB in 32 KiB blocks via ACEAPEX_BS; text, CRLF text, DNA,
//                        random = stored blocks, all byte values, x86-like E8 calls, an 8-bit random walk for the delta filter) plus 16 MiB + 100 B
//                        of text in default 16 MiB blocks: level 27 with 1 and 4 threads (same bytes, version 9, within compress_bound),
//                        decompress / _mt (1, 4) / _ex VERIFY, short dst ERR_BUFFER, 60 regions, 20 ranges, stream VERIFY; decode_streams
//                        refuses version 9; the empty input is a version-2 header that decodes to 0 bytes
//   dense_test reject    head_dense_reject: one mutant per refusal rule of FORMAT_DENSE 1-4 (header CRC recomputed where the rule is behind
//                        it); each must give ACEAPEX_ERR_DATA from _ex VERIFY, _mt and region; then every truncation of a frame and four
//                        changes of every frame byte through the frame decoder: truncations refused, no crash.
//                        Control (-DAX_DENSE_HDR_NO_CHECK): the header CRC, table CRC, memory-limit and block-digest checks are compiled out - the four
//                        mutants of exactly those checks must then decode (accepted)
//   dense_test mem       head_dense_memlimit: peak live heap bytes of the decoder (malloc family, glibc) on 1 thread <= mem_kib KiB + 16 KiB
//                        (one 4 MiB block), on 4 threads <= 4 x that (4 blocks of 1 MiB); an archive whose mem_kib is over
//                        ACEAPEX_DENSE_MEM_LIMIT and one whose E block needs more than mem_kib are refused with < 1 MiB allocated in the call
//   dense_test allocfail head_dense_alloc_fail: compress and decompress (1 and 4 threads) and region with allocation k refused, every k
//                        (once and from k on): the right result or ACEAPEX_ERR_MEMORY / ACEAPEX_ERR_DATA, no abort, no allocation left live
// Linux / glibc for mem and allocfail (malloc replaced over __libc_*; operator new goes through malloc).
// Build (scripts/dense_test.sh): g++ -std=c++17 -O2 -DACEAPEX_ENV_TUNING -DAX_BWT -Isrc -Ithird_party/libsais/include
//        verify/repro/dense/dense_test.cpp <src/bwt/*.cpp and libsais.c objects> -lzstd -lpthread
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
    static const char* w[] = {"the ", "block ", "Archive ", "genome ", "of ", "and\n", "Context ", "DENSE\r\n"};
    std::vector<uint8_t> p(n);
    for (size_t i = 0; i < n; ) {
        if (kind == 0) { const char* s = w[rnd() % 6]; while (*s && i < n) p[i++] = (uint8_t)*s++; }          // text
        else if (kind == 1) { const char* s = w[rnd() % 8]; while (*s && i < n) p[i++] = (uint8_t)*s++; }     // text, CRLF lines
        else if (kind == 2) { p[i++] = "ACGT"[rnd() % 4]; if (i % 61 == 0 && i < n) p[i++] = '\n'; }          // DNA lines
        else if (kind == 3) p[i++] = (uint8_t)rnd();                                                           // random: stored
        else if (kind == 4) { p[i] = (uint8_t)i; i++; }                                                        // all byte values
        else if (kind == 5) { if (rnd() % 6 == 0) { const uint32_t t = (uint32_t)(rnd() % 4096) - 2048; const uint8_t c[5] = {0xE8, (uint8_t)t, (uint8_t)(t >> 8), (uint8_t)(t >> 16), (uint8_t)(t >> 24)};
                                for (int k = 0; k < 5 && i < n; k++) p[i++] = c[k]; } else p[i++] = (uint8_t)(rnd() % 7 + 0x40); }   // x86-like: near calls (E8 filter)
        else { p[i] = (uint8_t)((i ? p[i - 1] : 0) + rnd() % 7 - 3); i++; }                                // 8-bit random walk (delta filter)
    }
    return p;
}
static std::vector<uint8_t> compress27(const std::vector<uint8_t>& in, int threads, size_t cap = 0) {
    std::vector<uint8_t> z(cap ? cap : aceapex_compress_bound(in.size()));
    const int64_t r = aceapex_compress(in.data(), in.size(), z.data(), z.size(), 27, threads);
    if (r <= 0) { printf("compress level 27 failed %lld\n", (long long)r); exit(2); }
    z.resize((size_t)r); return z; }
static size_t head_of(const std::vector<uint8_t>& z) { return 68 + 8 * ((size_t)axd::rd32(z.data() + 24) + 1); }
static size_t blk_at(const std::vector<uint8_t>& z, uint32_t b) { return head_of(z) + (size_t)axd::rd64(z.data() + 68 + 8 * (size_t)b); }
static int nblocks_of_kind(const std::vector<uint8_t>& z, uint8_t kind) {
    const uint32_t nb = axd::rd32(z.data() + 24); int k = 0;
    for (uint32_t b = 0; b < nb; b++) if (z[blk_at(z, b)] == kind) k++;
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
    const size_t sizes[] = {1, 7, 31, 33, 4096, 32768, 32769, 100000, 300000}; int bad = 0, cases = 0, stored = 0, frames = 0;
    for (int kind = 0; kind < 7; kind++) for (size_t n : sizes) {
        const std::vector<uint8_t> in = gen(kind, n); ++cases; char tag[64]; snprintf(tag, sizeof tag, "kind %d n %zu", kind, n);
        const std::vector<uint8_t> z1 = compress27(in, 1), z4 = compress27(in, 4);
        if (z1 != z4) { printf("%s: 1 and 4 threads differ\n", tag); ++bad; continue; }
        if (axd::rd32(z1.data() + 8) != 9 || axd::rd32(z1.data() + 36) != 6) { printf("%s: not version 9 profile 6\n", tag); ++bad; continue; }
        if (z1.size() > aceapex_compress_bound(n)) { printf("%s: archive above compress_bound\n", tag); ++bad; }
        stored += nblocks_of_kind(z1, 0); frames += nblocks_of_kind(z1, 1);
        bad += check_all(in, z1, tag);
    }
    unsetenv("ACEAPEX_BS");
    { const std::vector<uint8_t> in = gen(0, (16u << 20) + 100); ++cases; const std::vector<uint8_t> z = compress27(in, 4);   // default blocks: 16 MiB + a 100 B tail
      if (axd::rd32(z.data() + 24) != 2 || axd::rd32(z.data() + 20) != (16u << 20)) { printf("16 MiB + 100: not 2 blocks of 16 MiB\n"); ++bad; }
      stored += nblocks_of_kind(z, 0); frames += nblocks_of_kind(z, 1); bad += check_all(in, z, "16 MiB + 100"); }
    { uint8_t z[256]; const int64_t r = aceapex_compress("", 0, z, sizeof z, 27, 1); uint8_t o[4];   // the empty input
      if (r != 68 || axd::rd32(z + 8) != 2 || aceapex_decompress(z, (size_t)r, o, sizeof o) != 0) { printf("empty: rc %lld\n", (long long)r); ++bad; } }
    const bool ok = !bad && stored > 0 && frames > 0;
    printf("head_dense_roundtrip\t%s\t%d inputs (text, CRLF text, DNA, random, all byte values, x86 calls, 8-bit random walk; 1 B .. 300 KB in 32 KiB blocks; 16 MiB + 100 B in 16 MiB blocks) + empty: 1 = 4 threads bytes, version 9, <= compress_bound, decompress / mt 1, 4 / ex VERIFY / 60 regions / 20 ranges / stream VERIFY equal; %d frame and %d stored blocks; %d errors\n",
           ok ? "pass" : "fail", cases, frames, stored, bad);
    return ok ? 0 : 1;
}

// ---- mutants ----
struct Mut { const char* rule; bool ctl; std::vector<uint8_t> a; };
static void put32(std::vector<uint8_t>& a, size_t at, uint32_t v) { axd::wr32(a.data() + at, v); }
static void put64(std::vector<uint8_t>& a, size_t at, uint64_t v) { axd::wr64(a.data() + at, v); }
static void fix_hdr(std::vector<uint8_t>& a) { put32(a, 48, 0); put32(a, 48, axb::crc32c(a.data(), 68)); }
static void fix_tab(std::vector<uint8_t>& a) { const uint32_t nb = axd::rd32(a.data() + 24); put32(a, 44, axb::crc32c(a.data() + 68, 8 * ((size_t)nb + 1))); fix_hdr(a); }
static std::vector<Mut> mutants(const std::vector<uint8_t>& z) {
    std::vector<Mut> M; auto add = [&](const char* r, bool c, const std::vector<uint8_t>& a) { M.push_back({r, c, a}); };
    const uint32_t nb = axd::rd32(z.data() + 24); std::vector<uint8_t> a;
    a = z; put32(a, 48, axd::rd32(z.data() + 48) ^ 1); add("header CRC32C wrong", true, a);
    a = z; put64(a, 12, 0); fix_hdr(a); add("orig_size 0", false, a);
    a = z; put32(a, 20, 0); fix_hdr(a); add("block_size 0", false, a);
    a = z; put32(a, 20, (1u << 24) + 1); fix_hdr(a); add("block_size above 16 MiB", false, a);
    a = z; put32(a, 24, nb + 1); fix_hdr(a); add("num_blocks != ceil(orig / bs)", false, a);
    a = z; put32(a, 36, 3); fix_hdr(a); add("profile != 6", false, a);
    a = z; put32(a, 40, 0); fix_hdr(a); add("mem_kib 0", false, a);
    a = z; put32(a, 40, (uint32_t)(ACEAPEX_DENSE_MEM_LIMIT / 1024 + 1)); fix_hdr(a); add("mem_kib over the limit", true, a);
    a = z; put64(a, 52, axd::rd64(z.data() + 52) + 1); fix_hdr(a); add("payload_size past the archive", false, a);
    a = z; a[60] = 1; fix_hdr(a); add("reserved != 0", false, a);
    a = z; put32(a, 44, axd::rd32(z.data() + 44) ^ 1); fix_hdr(a); add("table CRC32C wrong", true, a);
    a = z; put64(a, 68, 1); fix_tab(a); add("table start != 0", false, a);
    a = z; put64(a, 68 + 8, axd::rd64(z.data() + 68 + 16)); fix_tab(a); add("table not increasing", false, a);
    a = z; put64(a, 68 + 8 * (size_t)nb, axd::rd64(z.data() + 68 + 8 * (size_t)nb) - 1); fix_tab(a); add("table end != payload_size", false, a);
    bool st_done = false, fr_done = false;   // the rules of a stored block and of a frame, once each
    for (uint32_t b = 0; b < nb; b++) { const size_t at = blk_at(z, b);
        if (z[at] == 0) { if (st_done) continue; st_done = true; a = z; a[at + 1] ^= 1; add("stored block CRC32C wrong", false, a); a = z; a[at] = 2; add("block kind 2", false, a); continue; }
        if (fr_done) continue; fr_done = true;
        a = z; a[at + 1] ^= 1; add("block digest wrong", true, a);
        const size_t f = at + 9; const size_t nf = axd::rd32(z.data() + f + 9), fb = f + 13 + nf, e0 = fb + 1;   // frame: version, n, flags, nf, filters, log, E block 0
        a = z; a[f] = 2; add("frame version 2", false, a);
        a = z; a[f + 1] ^= 1; add("frame n != the block's size", false, a);
        a = z; a[f + 8] = 0xA2; add("frame table id 2", false, a);
        a = z; a[f + 8] &= (uint8_t)~0x20; add("frame without the frame-log byte", false, a);
        a = z; put32(a, f + 9, (uint32_t)nf + 1); add("filter count != chunks", false, a);
        a = z; a[f + 13] = 6; add("filter byte 6", false, a);
        a = z; a[fb] = 23; add("frame log 23", false, a);
        a = z; a[fb] = 25; add("frame log 25", false, a);
        a = z; a[e0] = 0xFF; a[e0 + 1] = 0xFF; a[e0 + 2] = 0xFF; add("E block out past n", false, a);
        a = z; { const uint32_t bo = axdl::get24(&z[e0]); a[e0 + 3] = (uint8_t)(bo + 1); a[e0 + 4] = (uint8_t)((bo + 1) >> 8); a[e0 + 5] = (uint8_t)((bo + 1) >> 16); } add("tokens > out", false, a);
        a = z; { const uint32_t tc = axdl::get24(&z[e0 + 3]); a[e0 + 9] = (uint8_t)(tc + 1); a[e0 + 10] = (uint8_t)((tc + 1) >> 8); a[e0 + 11] = (uint8_t)((tc + 1) >> 16); } add("offset bytes > tokens", false, a);
        a = z; a[e0 + 18] = 2; add("stream mode 2 (not in version 1)", false, a);
        a = z; if (z[e0 + 18] == 1) { a[e0 + 22] = (uint8_t)((a[e0 + 22] & 0xF0) | 12); add("Huffman length 12", false, a); }
        a = z; if (z[e0 + 18] == 1) { a[e0 + 22] = (uint8_t)((a[e0 + 22] & 0xF0) | ((a[e0 + 22] & 15) == 1 ? 2 : 1)); add("Huffman code not complete (Kraft)", false, a); } }
    return M;
}
// every truncation of a frame and four changes of every frame byte through the frame decoder (exactly n bytes of output, no slack)
static int frame_sweep(const std::vector<uint8_t>& in, long& trunc, long& changes, long& still) {
    std::vector<uint8_t> fr; uint64_t need = 0; if (!axdl::encode_frame(in.data(), (uint32_t)in.size(), fr, need)) return 1;
    std::vector<uint8_t> o(in.size() ? in.size() : 1); int bad = 0;
    if (axdl::decode_frame(fr.data(), fr.size(), o.data(), in.size(), need) != 0 || memcmp(o.data(), in.data(), in.size())) return 1;
    for (size_t k = 0; k < fr.size(); k++) { std::vector<uint8_t> t(fr.begin(), fr.begin() + k); ++trunc; if (axdl::decode_frame(t.data(), t.size(), o.data(), in.size(), need) == 0) ++bad; }
    for (size_t i = 0; i < fr.size(); i++) for (const uint8_t v : {(uint8_t)(fr[i] ^ 0xFF), (uint8_t)(fr[i] ^ 1), (uint8_t)0, (uint8_t)0xFF}) {
        if (v == fr[i]) continue; std::vector<uint8_t> t = fr; t[i] = v; ++changes; if (axdl::decode_frame(t.data(), t.size(), o.data(), in.size(), 1u << 22) == 0) ++still; }
    return bad; }
// a Huffman stream of 4 symbols 'A' (one symbol of length 1), sub-streams of s[0..3] bytes: a sub-stream shorter than its 8 pad bytes is refused
static bool huff_sub(const uint32_t (&s)[4]) {
    std::vector<uint8_t> p(137 + s[0] + s[1] + s[2] + s[3], 0), o(64); p['A' >> 1] = (uint8_t)(1 << (('A' & 1) * 4));
    for (int k = 0; k < 3; ++k) p[128 + 3 * k] = (uint8_t)s[k];
    std::vector<uint16_t> tab(1u << axdl::HL); return axdl::huff_dec(p.data(), (uint32_t)p.size(), o.data(), 4, p.data() + p.size(), tab.data()) && memcmp(o.data(), "AAAA", 4) == 0; }
static int huff_short() {   // wrong answers of 1 + 12 + 3
    int bad = !huff_sub({9, 9, 9, 9});
    for (int k = 0; k < 3; ++k) for (const uint32_t v : {0u, 1u, 7u, 8u}) { uint32_t s[4] = {9, 9, 9, 9}; s[k] = v; bad += huff_sub(s); }
    for (const uint32_t v : {0u, 7u, 8u}) bad += huff_sub({9, 9, 9, v});
    return bad; }
static int mode_reject() {
    setenv("ACEAPEX_BS", "32768", 1);
    std::vector<uint8_t> in = gen(1, 32768); const std::vector<uint8_t> r = gen(3, 32768), t = gen(5, 50000);   // frame, stored, frame (E8) blocks
    in.insert(in.end(), r.begin(), r.end()); in.insert(in.end(), t.begin(), t.end());
    const std::vector<uint8_t> z = compress27(in, 1);
    unsetenv("ACEAPEX_BS");
    std::vector<uint8_t> o(in.size() + 64);
    if (aceapex_decompress_ex(z.data(), z.size(), o.data(), in.size(), 1, ACEAPEX_VERIFY_XXH3) != (int64_t)in.size() || nblocks_of_kind(z, 0) == 0 || nblocks_of_kind(z, 1) == 0) {
        printf("head_dense_reject\tfail\tthe unmutated archive does not decode or lacks a stored or a frame block\n"); return 1; }
    int refused = 0, accepted = 0, ctl_accepted = 0, nctl = 0, n = 0;
    for (const Mut& m : mutants(z)) { ++n; nctl += m.ctl;
        const int64_t r1 = aceapex_decompress_ex(m.a.data(), m.a.size(), o.data(), in.size(), 1, ACEAPEX_VERIFY_XXH3);
        const int64_t r2 = aceapex_decompress_mt(m.a.data(), m.a.size(), o.data(), in.size(), 4);
        const int64_t r3 = aceapex_decompress_region(m.a.data(), m.a.size(), o.data(), in.size(), 0, in.size());
        if (r1 == ACEAPEX_ERR_DATA && r2 == ACEAPEX_ERR_DATA && r3 == ACEAPEX_ERR_DATA) ++refused;
        else { ++accepted; if (m.ctl) ++ctl_accepted;
#ifndef AX_DENSE_HDR_NO_CHECK
               printf("  not refused: %s (ex %lld, mt %lld, region %lld)\n", m.rule, (long long)r1, (long long)r2, (long long)r3);
#endif
        }
    }
#ifdef AX_DENSE_HDR_NO_CHECK
    const bool ok = ctl_accepted == nctl && nctl == 4;   // the control: exactly the checks compiled out let their mutants through
    printf("head_dense_reject_control\t%s\t%d mutants with the header CRC, table CRC, memory-limit and digest checks compiled out: %d of their %d mutants accepted (%d accepted in all)\n", ok ? "pass" : "fail", n, ctl_accepted, nctl, accepted);
#else
    long tr = 0, ch = 0, st = 0; int sw = 0;
    for (const std::vector<uint8_t>& s : {gen(1, 3000), gen(5, 4000), gen(6, 2500), gen(0, 40)}) sw += frame_sweep(s, tr, ch, st);
    const int hs = huff_short(); if (hs) printf("  short Huffman sub-streams: %d wrong answers\n", hs);
    const bool ok = accepted == 0 && sw == 0 && hs == 0;
    printf("head_dense_reject\t%s\t%d mutants, one per refusal rule (header and CRC, memory, table, block kind, stored block, frame header, filters, frame log, E block sizes, stream mode, Huffman lengths) and 15 streams with a short Huffman sub-stream: %d refused (ERR_DATA from ex VERIFY, mt 4 and region), %d not; frame decoder: %ld truncations (%d accepted), %ld byte changes without a crash (%ld still decode)\n",
           ok ? "pass" : "fail", n, refused, accepted, tr, sw, ch, st);
#endif
    return ok ? 0 : 1;
}

static int mode_mem() {
    const std::vector<uint8_t> in = gen(0, 4u << 20);   // one block of 4 MiB text
    const std::vector<uint8_t> z = compress27(in, 1);
    const uint64_t decl = (uint64_t)axd::rd32(z.data() + 40) * 1024 + (16u << 10);
    std::vector<uint8_t> o(in.size());
    track_on(); const int64_t r = aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 1); track_off();
    const long long pk1 = g_peak.load(); const bool eq1 = r == (int64_t)in.size() && o == in;
    setenv("ACEAPEX_BS", "1048576", 1); const std::vector<uint8_t> z4 = compress27(in, 4); unsetenv("ACEAPEX_BS");   // 4 blocks of 1 MiB
    const uint64_t decl4 = (uint64_t)axd::rd32(z4.data() + 40) * 1024 + (16u << 10);
    track_on(); const int64_t r4 = aceapex_decompress_mt(z4.data(), z4.size(), o.data(), o.size(), 4); track_off();
    const long long pk4 = g_peak.load(); const bool eq4 = r4 == (int64_t)in.size() && o == in;
    std::vector<uint8_t> big = z; axd::wr32(big.data() + 40, (uint32_t)((uint64_t)ACEAPEX_DENSE_MEM_LIMIT / 1024 + 1)); fix_hdr(big);
    track_on(); const int64_t rb = aceapex_decompress_mt(big.data(), big.size(), o.data(), o.size(), 1); track_off(); const long long sb = g_sum.load();
    std::vector<uint8_t> fr = z; { const size_t f = blk_at(z, 0) + 9, e0 = f + 14 + axd::rd32(z.data() + f + 9); for (int i = 0; i < 3; i++) { fr[e0 + 3 * i] = 0xFF; fr[e0 + 3 * i + 1] = 0xFF; fr[e0 + 3 * i + 2] = 0x3F; } }   // out, tokens, literals 4 MiB - 1 (<= n): need > mem_kib
    track_on(); const int64_t rf = aceapex_decompress_mt(fr.data(), fr.size(), o.data(), o.size(), 1); track_off(); const long long sf = g_sum.load();
#ifdef AX_DENSE_HDR_NO_CHECK
    const bool ok = rb == (int64_t)in.size();   // the control: with the limit check compiled out the over-limit archive is decoded
    printf("head_dense_memlimit_control\t%s\tover-limit mem_kib with the check compiled out: rc %lld (decoded), %lld B allocated in the call\n", ok ? "pass" : "fail", (long long)rb, sb);
#else
    const bool ok = eq1 && eq4 && pk1 <= (long long)decl && pk4 <= 4 * (long long)decl4 && rb == ACEAPEX_ERR_DATA && sb < (1 << 20) && rf == ACEAPEX_ERR_DATA && sf < (1 << 20);
    printf("head_dense_memlimit\t%s\t4 MiB text, 1 thread: peak %lld B <= mem_kib + 16 KiB = %llu B (%s); 4 blocks of 1 MiB, 4 threads: peak %lld B <= 4 x %llu B (%s); mem_kib over the %llu B limit refused (rc %lld, %lld B allocated); E block need over mem_kib refused (rc %lld, %lld B allocated)\n",
           ok ? "pass" : "fail", pk1, (unsigned long long)decl, eq1 ? "bytes equal" : "BYTES DIFFER", pk4, (unsigned long long)decl4, eq4 ? "bytes equal" : "BYTES DIFFER",
           (unsigned long long)ACEAPEX_DENSE_MEM_LIMIT, (long long)rb, sb, (long long)rf, sf);
#endif
    return ok ? 0 : 1;
}

// ---- allocation refused: every k, once and from k on ----
static int mode_allocfail() {
    setenv("ACEAPEX_BS", "16384", 1);
    std::vector<uint8_t> in = gen(1, 16384); const std::vector<uint8_t> r = gen(3, 16384); in.insert(in.end(), r.begin(), r.end());   // 2 blocks: frame, stored
    const std::vector<uint8_t> z = compress27(in, 1);
    struct Case { const char* name; std::function<int64_t()> fn; std::function<bool(int64_t)> right; };
    std::vector<uint8_t> o(in.size()), zz(aceapex_compress_bound(in.size()));
    std::vector<Case> C = {
        {"compress 1t", [&] { return aceapex_compress(in.data(), in.size(), zz.data(), zz.size(), 27, 1); }, [&](int64_t x) { return x == (int64_t)z.size() && !memcmp(zz.data(), z.data(), z.size()); }},
        {"compress 4t", [&] { return aceapex_compress(in.data(), in.size(), zz.data(), zz.size(), 27, 4); }, [&](int64_t x) { return x == (int64_t)z.size() && !memcmp(zz.data(), z.data(), z.size()); }},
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
    printf("head_dense_alloc_fail\t%s\t5 entry points (compress 1 and 4 threads, decompress 1 and 4 threads, region), allocation k refused once and from k on for every k: %ld runs, %ld ended in an error code, %ld wrong / leaking / aborted\n",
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
    if (m == "mem" || m == "allocfail") { fprintf(stderr, "dense_test %s: glibc only (malloc over __libc_*)\n", m.c_str()); return 2; }
#endif
    fprintf(stderr, "usage: dense_test api|reject|mem|allocfail\n"); return 2;
}
