// fqbench.cpp - FQPROF-1 gate 4 (research driver, not in the repository): the FASTQ profile of branch profile-fastq on one
// input. Compiled as one unit with src/aceapex_api.cpp (reaches axq::open and ax_fastq_decode_blocks: the archive is opened
// once, as a persistent handle would - the prototype's reader did the same). Prints: archive size against level 12 of the
// same build (16 threads), the verified whole decode, then 100 warm-up + N random region reads of L bytes on one thread
// (find the blocks, decode them, copy the slice), each compared with the original: p50 / p99.
// Build: g++ -std=c++17 -O3 -march=x86-64-v2 -DACEAPEX_ENV_TUNING -I<zstd 1.6.0>/lib -I<tree>/src fqbench.cpp <zstd 1.6.0>/libzstd.a -lpthread
// v2 (gate 4 v2): regions decode through one persistent axq::DecScratch, zstd 1.6.0 static (the release's and the prototype's)
// Usage: ACEAPEX_BS=<block> fqbench <fastq> <N> <L>
#include "aceapex_api.cpp"
#include <chrono>
static double us_now() { return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
int main(int c, char** v) {
    if (c != 4) return 2;
    FILE* f = fopen(v[1], "rb"); if (!f) return 3; fseek(f, 0, SEEK_END); const size_t n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> in(n); if (fread(in.data(), 1, n, f) != n) return 3; fclose(f);
    const int N = atoi(v[2]); const size_t L = strtoull(v[3], 0, 10);
    std::vector<uint8_t> a(aceapex_compress_bound(n)); const double t0 = us_now();
    const int64_t z = aceapex_compress_fastq(in.data(), n, a.data(), a.size(), 16); const double te = (us_now() - t0) / 1e6;
    if (z <= 0) { printf("FASTQ compress failed %lld\n", (long long)z); return 1; } a.resize((size_t)z);
    std::vector<uint8_t> b(aceapex_compress_bound(n)); const int64_t zb = aceapex_compress(in.data(), n, b.data(), b.size(), 12, 16);
    std::vector<uint8_t> o(n); const int64_t r = aceapex_decompress_ex(a.data(), a.size(), o.data(), n, 16, ACEAPEX_VERIFY_XXH3);
    const bool full = r == (int64_t)n && o == in; std::vector<uint8_t>().swap(o);
    axq::Arc ar; if (axq::open(a.data(), a.size(), ar) != 0) { printf("open failed\n"); return 1; }
    uint32_t nraw = 0; for (uint32_t i = 0; i < ar.nb; i++) nraw += ar.pay[ar.P[i]] == 1;
    std::vector<uint8_t> tmp((size_t)ar.maxb * 2 + L); std::vector<double> t; int bad = 0; uint64_t s = 20261218; axq::DecScratch sc;
    for (int i = -100; i < N; i++) {
        s = s * 6364136223846793005ull + 1442695040888963407ull; const uint64_t off = (s >> 11) % (n - L);
        const double u0 = us_now();
        const uint32_t b0 = axq::block_of(ar, off), b1 = axq::block_of(ar, off + L - 1) + 1;
        const size_t span = (size_t)(ar.R[b1] - ar.R[b0]); if (tmp.size() < span) tmp.resize(span);
        int e = 0;   // v2: one persistent block-decoder context for the whole run (a persistent handle's), not one per call
        for (uint32_t k = b0; k < b1 && !e; k++) e = axq::dec_block(ar.pay + ar.P[k], (size_t)(ar.P[k + 1] - ar.P[k]), axq::raw_size(ar, k), tmp.data() + (ar.R[k] - ar.R[b0]), sc);
        uint8_t w[65536]; if (!e) memcpy(w, tmp.data() + (off - ar.R[b0]), L);
        const double u = us_now() - u0;
        if (e || memcmp(w, in.data() + off + (getenv("FQ_CONTROL") ? 1 : 0), L)) bad++;   // FQ_CONTROL: the original shifted by one byte - every read must be bad
        if (i >= 0) t.push_back(u); }
    std::sort(t.begin(), t.end());
    printf("FQ %s n %zu block %u blocks %u (raw %u) | fastq %lld (%.4f) level12 %lld (%.4f) -> %+.2f %% | encode %.1f MB/s 16 thr | verified decode %s | region %zu B x %d: p50 %.2f p99 %.2f us, bad %d\n",
           v[1], n, ar.bs, ar.nb, nraw, (long long)z, (double)z / n, (long long)zb, (double)zb / n, ((double)z / zb - 1) * 100, n / te / 1e6,
           full ? "ok" : "FAIL", L, N, t[t.size() / 2], t[(size_t)(t.size() * 0.99)], bad);
    return 0; }
