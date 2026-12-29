// region_alloc_test.cpp - claims head_region_alloc and head_region_alloc_bound (+ a control each): the buffers of a C++ region read stay with the
// thread (REGION-ALLOC-1). One unit with the library, for its counter of allocations made for region reads (g_ax_keep_allocs) and the thread's set.
//  head_region_alloc        after one pass over an archive 300 reads allocate nothing - blocks of 4, 16 and 64 KiB, --ra, --ra-gpu - and every read is
//                           right: while the archives take turns, after a refused read (range outside, short buffer), after a damaged block (a refused
//                           read or the right bytes), from 4 threads on one archive (their sets differ) and in batches. Control -DAX_KEEP_NONE (the
//                           buffers freed after every read, as until 2.14.0): it allocates.
//  head_region_alloc_bound  after every read, archives with blocks of 1 MiB and reads of 3 MB included, the thread keeps at most 5 x 256 KiB and one
//                           ZSTD_DCtx; a small read after a big one is right. Control -DAX_KEEP_ALL (big buffers kept): above it.
// Build: g++ -std=c++17 -O2 -DACEAPEX_ENV_TUNING -Isrc verify/repro/region_alloc/region_alloc_test.cpp -lzstd -lpthread
#include "aceapex_api.cpp"
#include <cstdio>
#include <string>
typedef std::vector<unsigned char> B;
static uint32_t rnd(uint64_t& s) { s = s * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(s >> 33); }
static B make(size_t n, int kind) { B v; uint64_t s = 11 + (uint64_t)kind; v.reserve(n + 64); static const char* w[] = {"region ", "alloc ", "thread ", "keeps ", "its ", "buffers\n"};
    while (v.size() < n) { if (kind == 0) { const char* q = w[rnd(s) % 6]; while (*q) v.push_back((unsigned char)*q++); char d[16]; snprintf(d, sizeof d, "%u ", rnd(s) % 100000); for (char* c = d; *c; c++) v.push_back((unsigned char)*c); }
        else if (kind == 1) v.push_back(v.size() % 61 == 60 ? '\n' : (unsigned char)"ACGT"[rnd(s) & 3]); else v.push_back((unsigned char)rnd(s)); }
    v.resize(n); return v; }
struct A { std::string name; B z; const B* x; bool small; };
static int64_t rd(const A& a, uint64_t f, uint64_t l, B& o) { o.assign((size_t)l, 0x5A); return aceapex_decompress_region(a.z.data(), a.z.size(), o.data(), o.size(), f, l); }
static bool right(const A& a, uint64_t f, uint64_t l) { B o; return rd(a, f, l, o) == (int64_t)l && !memcmp(o.data(), a.x->data() + f, (size_t)l); }
static size_t kept() { return t_keep ? t_keep->bytes() : 0; }
int main() {
    const size_t N = 5u << 20; const B txt = make(N, 0), dna = make(N, 1), rnds = make(N, 2); std::vector<A> as; std::string bad;
    auto put = [&](const std::string& n, const B& x, bool small, int mode, int lvl) { A a{n, B(aceapex_compress_bound(N)), &x, small};
        const int64_t z = mode == 1 ? aceapex_compress_ra(x.data(), N, a.z.data(), a.z.size(), lvl, 4) : mode == 2 ? aceapex_compress_ra_gpu(x.data(), N, a.z.data(), a.z.size(), lvl, 4) : aceapex_compress(x.data(), N, a.z.data(), a.z.size(), lvl, 4);
        if (z <= 0) { bad += " compress:" + n; return; } a.z.resize((size_t)z); as.push_back(a); };
    setenv("LIT_CHUNK", "65536", 1); setenv("FSE_CHUNK", "4096", 1);
    for (const char* bs : {"4096", "16384", "65536"}) { setenv("ACEAPEX_BS", bs, 1); put(std::string("text.") + bs, txt, true, 0, 12); put(std::string("dna.") + bs, dna, true, 0, 12); }
    unsetenv("ACEAPEX_BS"); unsetenv("LIT_CHUNK"); unsetenv("FSE_CHUNK");
    put("text.ra", txt, true, 1, 12); put("dna.ra", dna, true, 1, 12); put("text.ra-gpu", txt, true, 2, 12); put("random.ra-gpu", rnds, true, 2, 12);
    put("text.l12", txt, false, 0, 12); put("dna.l14", dna, false, 0, 14); put("text.l1", txt, false, 0, 1); put("text.l22", txt, false, 0, 26);
    uint64_t q = 5; long reads = 0, wrong = 0, extra = 0, dam = 0, dam_ref = 0; size_t peak = 0; B o;
    auto see = [&] { peak = std::max(peak, kept()); };
    // the same reads twice: the second pass finds every buffer
    for (const A& a : as) if (a.small) { const uint64_t s0 = q; for (int p = 0; p < 2; p++) { q = s0; const long n0 = g_ax_keep_allocs.load();
        for (int i = 0; i < 300; i++) { const uint64_t l = 1 + rnd(q) % 65536, f = rnd(q) % (N - l); reads++; wrong += !right(a, f, l); see(); }
        if (p) { const long d = g_ax_keep_allocs.load() - n0; extra += d; if (d) bad += " " + a.name + ":" + std::to_string(d); } } }
    // archives in turn, refused reads between, reads over many blocks, then small ones
    for (int i = 0; i < 600; i++) { const A& a = as[rnd(q) % as.size()]; const uint64_t l = i % 7 == 0 ? 3000000 : 1 + rnd(q) % 20000, f = rnd(q) % (N - l); reads++; wrong += !right(a, f, l); see();
        if (i % 5 == 0) { wrong += rd(a, N - 10, 11, o) >= 0; o.resize(5); wrong += aceapex_decompress_region(a.z.data(), a.z.size(), o.data(), o.size(), 0, 6) != ACEAPEX_ERR_BUFFER; } }
    // one bit of a block's data changed (blocks with a digest or a checksum): refused or right, and the next read of the intact archive right
    for (const A& a : as) if (a.name.find(".ra") != std::string::npos) for (int i = 0; i < 150; i++) { A m = a; m.z[m.z.size() / 4 + rnd(q) % (m.z.size() / 2)] ^= (unsigned char)(1u << (rnd(q) % 8));
        for (int k = 0; k < 4; k++) { const uint64_t l = 200000, f = rnd(q) % (N - l); const int64_t r = rd(m, f, l, o); dam++; if (r < 0) dam_ref++; else wrong += memcmp(o.data(), a.x->data() + f, (size_t)l) != 0; }
        const uint64_t f = rnd(q) % (N - 5000); reads++; wrong += !right(a, f, 5000); }
    // batches, on this thread and on several
    for (const A& a : as) for (size_t cnt : {(size_t)20, (size_t)700}) { std::vector<B> d(cnt, B(3000)); std::vector<aceapex_range_t> g(cnt); for (size_t i = 0; i < cnt; i++) g[i] = {rnd(q) % (N - 3000), 3000, d[i].data(), 0};
        wrong += aceapex_decompress_ranges(a.z.data(), a.z.size(), g.data(), cnt, 4) != (int64_t)cnt; for (size_t i = 0; i < cnt; i++) { reads++; wrong += g[i].written != 3000 || memcmp(d[i].data(), a.x->data() + g[i].offset, 3000) != 0; } see(); }
    // four threads on one archive, then on archives in turn; each has its own set
    std::atomic<long> tw{0}, tr{0}; std::atomic<size_t> tp{0}; AxKeep* sets[4] = {};
    { std::vector<std::thread> th; std::atomic<int> ready{0}; for (int t = 0; t < 4; t++) th.emplace_back([&, t] { uint64_t s = 100 + (uint64_t)t; const A* a = &as[2];
        for (int i = 0; i < 500; i++) { if (i > 250) a = &as[rnd(s) % as.size()]; const uint64_t l = 1 + rnd(s) % 70000, f = rnd(s) % (N - l); tr++; tw += !right(*a, f, l); size_t b = kept(), c = tp.load(); while (b > c && !tp.compare_exchange_weak(c, b)) {} }
        sets[t] = t_keep; ready++; while (ready < 4) std::this_thread::yield(); }); for (auto& x : th) x.join(); }
    for (int i = 0; i < 4; i++) for (int j = 0; j < i; j++) tw += sets[i] && sets[i] == sets[j];
    peak = std::max(peak, tp.load()); wrong += tw; reads += tr; ZSTD_DCtx* one = ZSTD_createDCtx(); const size_t lim = 5 * (AX_KEEP_MAX + AX_KEEP_LINE) + ZSTD_sizeof_DCtx(one); ZSTD_freeDCtx(one); const bool ok = wrong == 0 && bad.empty() && as.size() == 14 && dam_ref > 0;
#if defined(AX_KEEP_NONE)
    printf("head_region_alloc_control\t%s\tbuffers freed after every read (until 2.14.0): %ld allocations in 3000 reads, %ld wrong reads\n", extra > 3000 && !wrong ? "pass" : "fail", extra, wrong); (void)ok; (void)lim; return 0;
#elif defined(AX_KEEP_ALL)
    printf("head_region_alloc_bound_control\t%s\tbig buffers kept: %zu bytes with the thread, the limit is %zu\n", peak > lim ? "pass" : "fail", peak, lim); (void)ok; return 0;
#else
    printf("head_region_alloc\t%s\tC++ region reads: %ld allocations in the second pass of 300 reads on 10 archives with blocks up to 64 KiB; %ld reads (archives in turn, after refused and damaged reads, batches, 4 threads): %ld wrong; %ld reads of damaged archives, %ld refused, no other bytes%s\n", ok ? "pass" : "fail", extra, reads, wrong, dam, dam_ref, bad.c_str());
    printf("head_region_alloc_bound\t%s\ta thread keeps at most %zu bytes between reads (blocks up to 1 MiB, reads up to 3 MB), limit %zu\n", ok && peak <= lim ? "pass" : "fail", peak, lim); return ok && peak <= lim ? 0 : 1;
#endif
}
