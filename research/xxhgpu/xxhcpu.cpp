// xxhcpu.cpp - ACEAPEX-XXHGPU-1, the CPU price of the two integrity layouts (research; branch xxhgpu-proto, not in a release). xxHash's own SIMD
// kernels (XXH_INLINE_ALL: XXH3_accumulate, XXH3_scrambleAcc, XXH3_hashLong_internal_loop, XXH3_finalizeLong_64b).
//   now  XXH3_64bits over the whole output, one thread (one chain: it cannot be split)
//   A    table of the 8 accumulators every STEP bytes; verify: every segment from its stored state to the next one, the last one adds
//        the tail and must give the header digest; T threads over the segments. Build: one pass (the encoder's own XXH3 pass, states
//        captured on the way).
//   B    XXH3-64 per block of BS bytes; verify: T threads over the blocks. Build: one extra hashing of every block.
// Each timing: median of 9; before timing every variant is checked on clean data and must refuse one changed data byte and one changed
// table entry. Usage: xxhcpu <file> <threads>
#define XXH_INLINE_ALL
#include "xxhash.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
typedef unsigned char B;
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static const size_t BL = 1024, SS = 192;
struct Acc { XXH_ALIGN(64) xxh_u64 a[8]; };
// the accumulators in a local aligned array (as XXH3's own long loop keeps them: restrict, no aliasing with the input)
static void blocks(xxh_u64* state, const B* XXH_RESTRICT p, size_t nblk) { XXH_ALIGN(64) xxh_u64 acc[8]; memcpy(acc, state, 64);
    for (size_t i = 0; i < nblk; i++) { XXH3_accumulate(acc, p + i * BL, XXH3_kSecret, 16); XXH3_scrambleAcc(acc, XXH3_kSecret + SS - 64); } memcpy(state, acc, 64); }
static size_t tabA(const B* in, size_t n, size_t bpS, std::vector<Acc>& tab) {   // returns segments
    const size_t nb = (n - 1) / BL, nseg = nb ? (nb + bpS - 1) / bpS : 1; tab.resize(nseg); Acc c = {XXH3_INIT_ACC};
    for (size_t s = 0; s + 1 < nseg; s++) { blocks(c.a, in + s * bpS * BL, bpS); tab[s] = c; } return nseg; }
static bool verA(const B* in, size_t n, size_t bpS, const std::vector<Acc>& tab, size_t nseg, xxh_u64 want, int T) {
    std::atomic<size_t> next(0); std::atomic<int> bad(0);
    auto w = [&] { for (;;) { const size_t s = next.fetch_add(1); if (s >= nseg || bad.load()) break;
        Acc c; if (s) c = tab[s - 1]; else { Acc i0 = {XXH3_INIT_ACC}; c = i0; }
        const B* p = in + s * bpS * BL;
        if (s + 1 < nseg) { blocks(c.a, p, bpS); if (memcmp(c.a, tab[s].a, 64)) bad = 1; }
        else { XXH3_hashLong_internal_loop(c.a, p, n - s * bpS * BL, XXH3_kSecret, SS, XXH3_accumulate, XXH3_scrambleAcc); if (XXH3_finalizeLong_64b(c.a, XXH3_kSecret, (xxh_u64)n) != want) bad = 1; } } };
    std::vector<std::thread> th; for (int t = 1; t < T; t++) th.emplace_back(w); w(); for (auto& x : th) x.join(); return !bad; }
static bool verB(const B* in, size_t n, size_t bs, const std::vector<xxh_u64>& dig, int T) {
    const size_t nblk = (n + bs - 1) / bs; std::atomic<size_t> next(0); std::atomic<int> bad(0);
    auto w = [&] { for (;;) { const size_t i = next.fetch_add(1); if (i >= nblk || bad.load()) break; if (XXH3_64bits(in + i * bs, std::min(bs, n - i * bs)) != dig[i]) bad = 1; } };
    std::vector<std::thread> th; for (int t = 1; t < T; t++) th.emplace_back(w); w(); for (auto& x : th) x.join(); return !bad; }
template <class F> static double med9(F f) { std::vector<double> t; for (int i = 0; i < 9; i++) { const double t0 = now(); f(); t.push_back(now() - t0); } std::sort(t.begin(), t.end()); return t[4]; }
int main(int c, char** v) {
    if (c != 3) return 2; FILE* f = fopen(v[1], "rb"); if (!f) return 3; fseek(f, 0, SEEK_END); const size_t n = ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<B> x(n); if (fread(x.data(), 1, n, f) != n) return 3; fclose(f); const int T = atoi(v[2]); B* in = x.data();
    const xxh_u64 want = XXH3_64bits(in, n); volatile xxh_u64 sink = 0;
    const double t_now = med9([&] { sink = XXH3_64bits(in, n); });
    printf("XC %s n %zu threads %d | now: XXH3 whole, 1 thread %.2f ms (%.1f GB/s)\n", v[1], n, T, t_now * 1e3, n / t_now / 1e9);
    for (size_t step : {(size_t)1 << 20, (size_t)1 << 16}) { const size_t bpS = step / BL; std::vector<Acc> tab; size_t nseg = 0;
        const double t_build = med9([&] { nseg = tabA(in, n, bpS, tab); });
        const bool ok = verA(in, n, bpS, tab, nseg, want, T);
        in[n / 2] ^= 1; const bool c1 = !verA(in, n, bpS, tab, nseg, want, T); in[n / 2] ^= 1; in[n - 1] ^= 1; const bool c2 = !verA(in, n, bpS, tab, nseg, want, T); in[n - 1] ^= 1;
        bool c3 = true; if (nseg > 1) { tab[nseg / 2].a[3] ^= 4; c3 = !verA(in, n, bpS, tab, nseg, want, T); tab[nseg / 2].a[3] ^= 4; }
        const double t1 = med9([&] { sink = verA(in, n, bpS, tab, nseg, want, 1); }), tT = med9([&] { sink = verA(in, n, bpS, tab, nseg, want, T); });
        printf("XC A step %zu: segments %zu, table %zu B | build (one pass) %.2f ms | verify 1 thread %.2f ms (%.1f GB/s, x%.2f of now), %d threads %.2f ms (%.1f GB/s, x%.2f) | clean %s, controls %d/3\n",
               step, nseg, (nseg - 1) * 64, t_build * 1e3, t1 * 1e3, n / t1 / 1e9, t_now / t1, T, tT * 1e3, n / tT / 1e9, t_now / tT, ok ? "ok" : "FAIL", c1 + c2 + c3); }
    for (size_t bs : {(size_t)1 << 20, (size_t)1 << 16}) { const size_t nblk = (n + bs - 1) / bs; std::vector<xxh_u64> dig(nblk);
        const double t_build = med9([&] { for (size_t i = 0; i < nblk; i++) dig[i] = XXH3_64bits(in + i * bs, std::min(bs, n - i * bs)); });
        const bool ok = verB(in, n, bs, dig, T);
        in[n / 2] ^= 1; const bool c1 = !verB(in, n, bs, dig, T); in[n / 2] ^= 1; in[n - 1] ^= 1; const bool c2 = !verB(in, n, bs, dig, T); in[n - 1] ^= 1;
        dig[nblk / 2] ^= 4; const bool c3 = !verB(in, n, bs, dig, T); dig[nblk / 2] ^= 4;
        const double t1 = med9([&] { sink = verB(in, n, bs, dig, 1); }), tT = med9([&] { sink = verB(in, n, bs, dig, T); });
        printf("XC B block %zu: blocks %zu, digests %zu B | build (extra pass, 1 thread) %.2f ms | verify 1 thread %.2f ms (%.1f GB/s, x%.2f of now), %d threads %.2f ms (%.1f GB/s, x%.2f) | clean %s, controls %d/3\n",
               bs, nblk, nblk * 8, t_build * 1e3, t1 * 1e3, n / t1 / 1e9, t_now / t1, T, tT * 1e3, n / tT / 1e9, t_now / tT, ok ? "ok" : "FAIL", c1 + c2 + c3); }
    (void)sink; return 0; }
