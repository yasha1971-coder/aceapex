// cm_test.cpp - CM-1 gate G4 claims for the CM profile (ACEPX2 header version 4, docs/CM-1.md) through the public C API.
//   cm_test api     head_cm_roundtrip: deterministic inputs (1 B .. 300 KB, several blocks via ACEAPEX_BS = 32 KiB): compress
//                   level 21 with 1 and 4 threads (same bytes), decompress / _mt (1, 4) / _ex VERIFY, 60 regions, 20 ranges,
//                   stream with VERIFY; decode_streams refuses version 4
//   cm_test reject  head_cm_reject: one mutant per refusal rule of docs/CM-1.md 1-3 on a fresh archive; each must give
//                   ACEAPEX_ERR_DATA from aceapex_decompress_ex(VERIFY) and from aceapex_decompress_mt. Negative control:
//                   built with -DAX_CM_HDR_NO_CHECK the memory rules (model_kib, block_kib, the limit, F per block) let their
//                   mutants through - the run must then report them accepted
//   cm_test mem     head_cm_memlimit: peak live bytes of operator new during a 1-thread decode <= (model_kib + block_kib)
//                   KiB + 2 MiB; an archive whose block_kib puts it over the limit is refused having allocated < 1 MiB in all
//                   (the model, allocated in 4 MiB tables, never is). Control: -DAX_CM_HDR_NO_CHECK - the model is allocated
// Build: g++ -std=c++17 -O2 -DACEAPEX_ENV_TUNING -DACEAPEX_CM_MEM_LIMIT='(176ull<<20)' -Isrc verify/repro/cm/cm_test.cpp -lzstd -lpthread
#include "../../../src/aceapex_api.cpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

// ---- operator new accounting (all C++ allocations of the decoder: the model's vectors, the block buffers) ----
static std::atomic<size_t> g_live{0}, g_peak{0}, g_maxreq{0}, g_sum{0}; static std::atomic<bool> g_track{false};
static void* acct_alloc(size_t n) {
    void* p = malloc(n + 16); if (!p) throw std::bad_alloc();
    *(size_t*)p = n;
    if (g_track.load()) { const size_t l = g_live.fetch_add(n) + n; size_t pk = g_peak.load(); while (l > pk && !g_peak.compare_exchange_weak(pk, l)) {}
        size_t mr = g_maxreq.load(); while (n > mr && !g_maxreq.compare_exchange_weak(mr, n)) {} g_sum.fetch_add(n); }
    return (char*)p + 16; }
static void acct_free(void* q) { if (!q) return; char* p = (char*)q - 16; const size_t n = *(size_t*)p; if (g_track.load()) g_live.fetch_sub(std::min(n, g_live.load())); free(p); }
void* operator new(size_t n) { return acct_alloc(n); }
void* operator new[](size_t n) { return acct_alloc(n); }
void operator delete(void* p) noexcept { acct_free(p); }
void operator delete[](void* p) noexcept { acct_free(p); }
void operator delete(void* p, size_t) noexcept { acct_free(p); }
void operator delete[](void* p, size_t) noexcept { acct_free(p); }
// 2.9.0 (V3EMBED-1): model 3's large tables (rev 64 HAlloc) come from aligned_alloc and go back through free, not through
// operator new / delete - counted here too (a small table of live aligned blocks), so peak and sum cover the whole model.
// glibc: aligned_alloc and free interposed over __libc_memalign / __libc_free. Other C libraries (macOS): aligned_alloc only,
// over posix_memalign; its blocks are not subtracted when freed, so the peak there is an upper bound (one model per decode).
static void al_count(size_t n) {
    if (g_track.load()) { const size_t l = g_live.fetch_add(n) + n; size_t pk = g_peak.load(); while (l > pk && !g_peak.compare_exchange_weak(pk, l)) {}
        size_t mr = g_maxreq.load(); while (n > mr && !g_maxreq.compare_exchange_weak(mr, n)) {} g_sum.fetch_add(n); } }
#if defined(__GLIBC__)
extern "C" void __libc_free(void*);
extern "C" void* __libc_memalign(size_t, size_t);
static std::atomic_flag g_al_lock = ATOMIC_FLAG_INIT; static void* g_al_p[256]; static size_t g_al_n[256];
extern "C" void* aligned_alloc(size_t al, size_t n) {
    void* p = __libc_memalign(al, n); if (!p) return nullptr;
    while (g_al_lock.test_and_set()) {}
    for (int i = 0; i < 256; ++i) if (!g_al_p[i]) { g_al_p[i] = p; g_al_n[i] = n; break; }
    g_al_lock.clear();
    al_count(n);
    return p; }
extern "C" void free(void* p) {
    if (p) { size_t n = 0; while (g_al_lock.test_and_set()) {}
        for (int i = 0; i < 256; ++i) if (g_al_p[i] == p) { n = g_al_n[i]; g_al_p[i] = nullptr; break; }
        g_al_lock.clear();
        if (n && g_track.load()) g_live.fetch_sub(std::min(n, g_live.load())); }
    __libc_free(p); }
#elif !defined(_WIN32)
extern "C" void* aligned_alloc(size_t al, size_t n) { void* p = nullptr; if (posix_memalign(&p, al, n)) return nullptr; al_count(n); return p; }
#endif

static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint64_t rnd() { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static std::vector<uint8_t> gen(int kind, size_t n) {
    static const char* w[] = {"the ", "block ", "Archive ", "genome ", "of ", "and\n", "CONTEXT ", "mixing\r\n"};
    std::vector<uint8_t> p(n);
    for (size_t i = 0; i < n; ) {
        if (kind == 0) { const char* s = w[rnd() % 6]; while (*s && i < n) p[i++] = (uint8_t)*s++; }          // text
        else if (kind == 1) { const char* s = w[rnd() % 8]; while (*s && i < n) p[i++] = (uint8_t)*s++; }     // text, mixed endings
        else if (kind == 2) { p[i++] = "ACGT"[rnd() % 4]; if (i % 61 == 0 && i < n) p[i++] = '\n'; }          // DNA lines
        else p[i++] = (uint8_t)rnd();                                                                          // random
    }
    return p;
}
static std::vector<uint8_t> crlf_text(size_t n) { std::vector<uint8_t> p; while (p.size() < n) { const char* s = "line of text\r\n"; for (; *s && p.size() < n; ++s) p.push_back((uint8_t)*s); } if (p.back() == '\r') p.back() = 'x'; return p; }
static std::vector<uint8_t> compress21(const std::vector<uint8_t>& in, int threads) {
    std::vector<uint8_t> z(aceapex_compress_bound(in.size())); const int64_t r = aceapex_compress(in.data(), in.size(), z.data(), z.size(), 21, threads);
    if (r <= 0) { printf("compress failed %lld\n", (long long)r); exit(2); } z.resize((size_t)r); return z; }

static int mode_api() {
    setenv("ACEAPEX_BS", "32768", 1);
    const size_t sizes[] = {1, 7, 4096, 32768, 32769, 100000, 300000}; int bad = 0, cases = 0;
    for (int kind = 0; kind < 4; kind++) for (size_t n : sizes) {
        std::vector<uint8_t> in = kind == 1 && n > 1000 ? crlf_text(n) : gen(kind, n); ++cases;
        const std::vector<uint8_t> z1 = compress21(in, 1), z4 = compress21(in, 4);
        if (z1 != z4) { printf("kind %d n %zu: 1 and 4 threads differ\n", kind, n); ++bad; continue; }
        if (axc::rd32(z1.data() + 8) != 4) { printf("kind %d n %zu: not version 4\n", kind, n); ++bad; continue; }
        std::vector<uint8_t> o(n + 64);
        auto chk = [&](int64_t r, const char* what) { if (r != (int64_t)n || memcmp(o.data(), in.data(), n)) { printf("kind %d n %zu: %s rc %lld\n", kind, n, what, (long long)r); ++bad; } memset(o.data(), 0, o.size()); };
        chk(aceapex_decompress(z1.data(), z1.size(), o.data(), n), "decompress");
        chk(aceapex_decompress_mt(z1.data(), z1.size(), o.data(), n, 1), "mt 1");
        chk(aceapex_decompress_mt(z1.data(), z1.size(), o.data(), n, 4), "mt 4");
        chk(aceapex_decompress_ex(z1.data(), z1.size(), o.data(), n, 4, ACEAPEX_VERIFY_XXH3), "ex VERIFY");
        if (aceapex_decompress_mt(z1.data(), z1.size(), o.data(), n - 1, 1) != ACEAPEX_ERR_BUFFER) { printf("kind %d n %zu: short dst not ERR_BUFFER\n", kind, n); ++bad; }
        for (int r = 0; r < 60; r++) { const uint64_t off = rnd() % n, len = 1 + rnd() % (n - off);
            std::vector<uint8_t> g((size_t)len); if (aceapex_decompress_region(z1.data(), z1.size(), g.data(), g.size(), off, len) != (int64_t)len || memcmp(g.data(), in.data() + off, (size_t)len)) { printf("kind %d n %zu: region %llu+%llu\n", kind, n, (unsigned long long)off, (unsigned long long)len); ++bad; break; } }
        std::vector<aceapex_range_t> rg(20); std::vector<std::vector<uint8_t>> rb(20);
        for (int r = 0; r < 20; r++) { const uint64_t off = rnd() % n, len = rnd() % (n - off + 1); rb[r].resize((size_t)len + 1); rg[r].offset = off; rg[r].length = len; rg[r].dst = rb[r].data(); }
        const int64_t okn = aceapex_decompress_ranges(z1.data(), z1.size(), rg.data(), rg.size(), 4);
        bool rok = okn == 20; for (int r = 0; r < 20 && rok; r++) rok = rg[r].written == (int64_t)rg[r].length && !memcmp(rb[r].data(), in.data() + rg[r].offset, (size_t)rg[r].length);
        if (!rok) { printf("kind %d n %zu: ranges %lld\n", kind, n, (long long)okn); ++bad; }
        struct RC { const std::vector<uint8_t>* z; }; struct WC { std::vector<uint8_t> out; };
        RC rc{&z1}; WC wc;
        auto rdf = [](void* c, uint64_t off, void* buf, size_t len) -> int64_t { const std::vector<uint8_t>& z = *((RC*)c)->z; if (off >= z.size()) return 0; const size_t k = std::min<size_t>(len, z.size() - (size_t)off); memcpy(buf, z.data() + off, k); return (int64_t)k; };
        auto wrf = [](void* c, const void* buf, size_t len) -> int { WC* w = (WC*)c; w->out.insert(w->out.end(), (const uint8_t*)buf, (const uint8_t*)buf + len); return 0; };
        const int64_t sr = aceapex_decompress_stream(rdf, &rc, wrf, &wc, 4, ACEAPEX_STREAM_VERIFY);
        if (sr != (int64_t)n || wc.out != in) { printf("kind %d n %zu: stream rc %lld\n", kind, n, (long long)sr); ++bad; }
        aceapex_streams_t st; if (aceapex_decode_streams(z1.data(), z1.size(), &st) != ACEAPEX_ERR_DATA) { printf("kind %d n %zu: decode_streams accepted\n", kind, n); ++bad; aceapex_streams_free(&st); }
    }
    printf("head_cm_roundtrip\t%s\t%d inputs (text, CRLF text, DNA, random; 1 B .. 300 KB, 32 KiB blocks): 1 = 4 threads bytes, decompress / mt 1, 4 / ex VERIFY / 60 regions / 20 ranges / stream VERIFY equal, short dst ERR_BUFFER, decode_streams refused; %d bad\n", bad ? "fail" : "pass", cases, bad);
    return bad ? 1 : 0;
}

struct Mut { const char* rule; bool mem; std::vector<uint8_t> a; };
static void put32(std::vector<uint8_t>& a, size_t at, uint32_t v) { axc::wr32(a.data() + at, v); }
static void put64(std::vector<uint8_t>& a, size_t at, uint64_t v) { axc::wr64(a.data() + at, v); }
static std::vector<Mut> mutants(const std::vector<uint8_t>& z) {
    std::vector<Mut> M; auto add = [&](const char* r, bool mem, std::vector<uint8_t> a) { M.push_back({r, mem, std::move(a)}); };
    const uint32_t nb = axc::rd32(z.data() + 24), bs = axc::rd32(z.data() + 20); const size_t head = 68 + 8 * ((size_t)nb + 1);
    std::vector<uint8_t> a;
    a = z; put32(a, 36, 3); add("profile != 2", false, a);
    a = z; a[48] = 5; add("model_version 5 (unknown; 2.9.0 reads 1 to 4)", false, a);
    a = z; a[49] = 21; add("model_hb != the version's", false, a);
    a = z; a[50] = 1; add("reserved u16 != 0", false, a);
    a = z; a[60] = 1; add("reserved u64 != 0", false, a);
    a = z; put32(a, 40, axc::model_kib() + 1); add("model_kib above the version's constant", true, a);
    a = z; put32(a, 40, axc::model_kib() - 1); add("model_kib below the version's constant", true, a);
    a = z; put32(a, 44, 0); add("block_kib 0", true, a);
    a = z; put32(a, 44, (uint32_t)(axc::fmax_bytes(bs) / 1024 + 2)); add("block_kib above F_max(block_size)", true, a);
    a = z; put32(a, 44, 1); add("block_kib below a block's F (checked per block)", true, a);
    a = z; put64(a, 12, 0); add("orig_size 0", false, a);
    a = z; put32(a, 20, 0); add("block_size 0", false, a);
    a = z; put32(a, 20, (8u << 20) + 1); add("block_size above 8 MiB", false, a);
    a = z; put32(a, 24, nb + 1); add("num_blocks != ceil(orig / bs)", false, a);
    a = z; put64(a, 52, axc::rd64(z.data() + 52) + 1); add("payload_size past the archive", false, a);
    a = z; a.resize(a.size() - 1); add("archive one byte short", false, a);
    if (nb >= 2) { a = z; put64(a, 68 + 8, 0); add("block table not strictly increasing (empty block)", false, a); }
    a = z; put64(a, 68 + 8 * (size_t)nb, axc::rd64(z.data() + 68 + 8 * (size_t)nb) - 1); add("block table end != payload_size", false, a);
    a = z; a[head] = (uint8_t)(axcm::M_SQL | axcm::M_E8); add("block mode: SQLite with E8/E9", false, a);
    a = z; a[head] = (uint8_t)(axcm::M_CASE); add("block mode: case without dictionary", false, a);
    for (uint32_t b = 0; b < nb; b++) { const size_t o = head + (size_t)axc::rd64(z.data() + 68 + 8 * (size_t)b);
        if (z[o] & (axcm::M_DICT | axcm::M_CRLF)) { a = z; put32(a, o + 1, 0xFFFFFFFFu); add("block m above m_bound(n)", false, a); break; } }
    a = z; put32(a, 44, (uint32_t)((uint64_t)ACEAPEX_CM_MEM_LIMIT / 1024 - axc::model_kib() + 1)); add("model + block over the per-thread limit", true, a);
    return M;
}
static int mode_reject() {
    setenv("ACEAPEX_BS", "32768", 1);
    std::vector<uint8_t> in = crlf_text(70000); const std::vector<uint8_t> t = gen(0, 60000); in.insert(in.end(), t.begin(), t.end());
    const std::vector<uint8_t> z = compress21(in, 1);
    std::vector<uint8_t> o(in.size() + 64);
    if (aceapex_decompress_ex(z.data(), z.size(), o.data(), in.size(), 1, ACEAPEX_VERIFY_XXH3) != (int64_t)in.size()) { printf("head_cm_reject\tfail\tthe unmutated archive does not decode\n"); return 1; }
    int refused = 0, accepted = 0, mem_accepted = 0, n = 0;
    for (const Mut& m : mutants(z)) { ++n;
        const int64_t r1 = aceapex_decompress_ex(m.a.data(), m.a.size(), o.data(), in.size(), 1, ACEAPEX_VERIFY_XXH3);
        const int64_t r2 = aceapex_decompress_mt(m.a.data(), m.a.size(), o.data(), in.size(), 1);
        if (r1 == ACEAPEX_ERR_DATA && r2 == ACEAPEX_ERR_DATA) ++refused;
        else { ++accepted; if (m.mem) ++mem_accepted; printf("  not refused: %s (ex %lld, mt %lld)\n", m.rule, (long long)r1, (long long)r2); }
    }
#ifdef AX_CM_HDR_NO_CHECK
    const bool ok = mem_accepted >= 5;   // the control: the memory rules are off, their mutants go through
    printf("head_cm_reject_control\t%s\t%d mutants, %d accepted (%d of the memory rules) with the memory checks compiled out\n", ok ? "pass" : "fail", n, accepted, mem_accepted);
#else
    const bool ok = accepted == 0;
    printf("head_cm_reject\t%s\t%d mutants, one per refusal rule (header, memory, block table, block header): %d refused (ERR_DATA from ex VERIFY and mt), %d not\n", ok ? "pass" : "fail", n, refused, accepted);
#endif
    return ok ? 0 : 1;
}
static int mode_mem() {
    std::vector<uint8_t> in = gen(0, 1u << 20);   // one block (8 MiB blocks): text, so the dictionary stages run
    const std::vector<uint8_t> z = compress21(in, 1);
    const uint64_t budget = ((uint64_t)axc::rd32(z.data() + 40) + axc::rd32(z.data() + 44)) * 1024 + (2u << 20);
    std::vector<uint8_t> o(in.size());
    g_live = 0; g_peak = 0; g_maxreq = 0; g_track = true;
    const int64_t r = aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 1);
    g_track = false; const size_t peak = g_peak.load();
    const bool dec_ok = r == (int64_t)in.size() && o == in;
    std::vector<uint8_t> big = z; axc::wr32(big.data() + 44, (uint32_t)((uint64_t)ACEAPEX_CM_MEM_LIMIT / 1024 - axc::model_kib() + 1));
    g_live = 0; g_peak = 0; g_maxreq = 0; g_sum = 0; g_track = true;
    const int64_t r2 = aceapex_decompress_mt(big.data(), big.size(), o.data(), o.size(), 1);
    g_track = false; const size_t sum = g_sum.load();
    const bool refused_before = r2 == ACEAPEX_ERR_DATA && sum < (1u << 20);
#ifdef AX_CM_HDR_NO_CHECK
    const bool ok = sum >= axc::write_model()->model_bytes / 2;   // the control: the over-limit archive reaches the model allocation
    printf("head_cm_memlimit_control\t%s\tover-limit archive with the checks compiled out: rc %lld, %zu B allocated in the call\n", ok ? "pass" : "fail", (long long)r2, sum);
#else
    const bool ok = dec_ok && peak <= budget && refused_before;
    printf("head_cm_memlimit\t%s\t1-thread decode of 1 MiB text: peak %zu B <= model_kib + block_kib + 2 MiB = %llu B (%s); over-limit block_kib refused (rc %lld) with %zu B allocated in the call (< 1 MiB; the model is %zu B)\n",
           ok ? "pass" : "fail", peak, (unsigned long long)budget, dec_ok ? "bytes equal" : "BYTES DIFFER", (long long)r2, sum, (size_t)axc::write_model()->model_bytes);
#endif
    return ok ? 0 : 1;
}
// cm_test peak FILE...  (measurement for the default ACEAPEX_CM_MEM_LIMIT, gate G4): each file compressed at level 21
// (1 thread, default blocks), decoded on 1 thread with operator new tracked; one PEAK line per file
static std::vector<uint8_t> rdfile(const char* f) { std::vector<uint8_t> v; FILE* p = fopen(f, "rb"); if (!p) return v; fseek(p, 0, SEEK_END); long n = ftell(p); fseek(p, 0, SEEK_SET); v.resize(n > 0 ? (size_t)n : 0); if (n > 0 && fread(v.data(), 1, v.size(), p) != v.size()) v.clear(); fclose(p); return v; }
static int mode_peak(int argc, char** argv) {
    size_t maxpeak = 0; uint64_t maxdecl = 0; int bad = 0;
    for (int i = 2; i < argc; i++) {
        const std::vector<uint8_t> in = rdfile(argv[i]); if (in.empty()) { printf("PEAK\t%s\tMISSING\n", argv[i]); ++bad; continue; }
        const std::vector<uint8_t> z = compress21(in, 1);
        const uint64_t decl = ((uint64_t)axc::rd32(z.data() + 40) + axc::rd32(z.data() + 44)) * 1024;
        std::vector<uint8_t> o(in.size());
        g_live = 0; g_peak = 0; g_track = true;
        const int64_t r = aceapex_decompress_mt(z.data(), z.size(), o.data(), o.size(), 1);
        g_track = false; const size_t pk = g_peak.load(); const bool eq = r == (int64_t)in.size() && o == in;
        const char* nm = strrchr(argv[i], '/'); nm = nm ? nm + 1 : argv[i];
        printf("PEAK\t%s\tbytes %zu\tarchive %zu\tmode %u\tpeak %zu B\tdeclared model+block %llu B\t%s\t%s\n", nm, in.size(), z.size(), (unsigned)z[68 + 16],
               pk, (unsigned long long)decl, pk <= decl ? "within" : "OVER", eq ? "bytes equal" : "BYTES DIFFER");
        fflush(stdout); maxpeak = std::max(maxpeak, pk); maxdecl = std::max(maxdecl, decl); if (pk > decl || !eq) ++bad;
    }
    printf("PEAK\tmax\tpeak %zu B (%.2f MiB)\tdeclared %llu B (%.2f MiB)\t%s\n", maxpeak, maxpeak / 1048576.0, (unsigned long long)maxdecl, maxdecl / 1048576.0, bad ? "FAIL" : "pass");
    return bad ? 1 : 0;
}
int main(int argc, char** argv) {
    const std::string m = argc > 1 ? argv[1] : "";
    if (m == "peak") return mode_peak(argc, argv);
    if (m == "api") return mode_api();
    if (m == "reject") return mode_reject();
    if (m == "mem") return mode_mem();
    fprintf(stderr, "usage: cm_test api|reject|mem\n"); return 2;
}
