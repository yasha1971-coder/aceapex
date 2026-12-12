// fast_wide_fuzz.cpp - decoder A (src/ax_fast_wide.h, AVX2, min match 5: both group paths A <16, 32> and W <32, 64> and the
// per-block choice) against the generic block decoder axf_dec_block
// (ax_fast.h) under ASan/UBSan (claim head_fastp4_wide_fuzz). Seeds: archives of random slices of an input (0..80 KiB) at
// the min-match-5 levels 4, 8 and 9; every block decoded by each path on exact-size heap buffers must give the original.
// Mutants of each block (bit flips, random runs, truncation, extension, token fields ll / mc / distance, block header
// fields, a wrong output size): every path and axf_dec_block on exact-size buffers must agree - all reject, or all decode to the same
// n bytes (the format defines every output byte, so a difference is a bug in one of them). Any read or write outside the
// buffers is an ASan report. -DAXW_NEGATIVE: decoder A with an output buffer one byte short of a valid block - the run must
// end in an ASan report (negative control). Without AVX2 on the CPU the run says so and exits 3.
// Build: g++ -O1 -g -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o fast_wide_fuzz scripts/fast_wide_fuzz.cpp src/aceapex_api.cpp -lzstd -lpthread
// Usage: fast_wide_fuzz file seconds [seed]
#include "aceapex.h"
#include "ax_fast_wide.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <memory>
#include <random>
#include <chrono>
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s file seconds [seed]\n", argv[0]); return 1; }
#ifndef AXF_WIDE
    printf("head_fastp4_wide_fuzz\tdeclared\tdecoder A not built on this target\n"); return 3;
#else
    if (!__builtin_cpu_supports("avx2")) { printf("head_fastp4_wide_fuzz\tdeclared\tno AVX2 on this CPU\n"); return 3; }
    FILE* f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); const size_t fn = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> in(fn); if (fread(in.data(), 1, fn, f) != fn) return 1; fclose(f);
    const double T = atof(argv[2]); std::mt19937_64 rng(argc > 3 ? strtoull(argv[3], 0, 10) : 1);
    uint64_t seeds = 0, blocks = 0, mutants = 0, both_ok = 0, both_bad = 0; const double t0 = now();
    static const int levels[3] = {4, 8, 9};
    while (now() - t0 < T) {
        uint32_t n = (uint32_t)(rng() % 81921); if (rng() % 8 == 0) n = (uint32_t)(rng() % 300); if (n > fn) n = (uint32_t)fn; if (!n) n = 1;
        const size_t off = fn > n ? rng() % (fn - n) : 0; const int lvl = levels[rng() % 3];
        std::vector<uint8_t> z(aceapex_compress_bound(n));
        const int64_t zs = aceapex_compress(in.data() + off, n, z.data(), z.size(), lvl, 1);
        if (zs <= 0) { printf("COMPRESS FAILED n=%u lvl=%d\n", n, lvl); return 2; }
        z.resize((size_t)zs);
        axf_arc_t a; if (axf_open(z.data(), z.size(), &a) != 0 || a.mm != 5) { printf("VALID ARCHIVE REFUSED n=%u lvl=%d\n", n, lvl); return 2; }
        seeds++;
        for (uint32_t b = 0; b < a.nb; b++) {
            const uint64_t bo = axf_boff(&a, b), be = axf_boff(&a, b + 1); const uint32_t k = axf_block_len(&a, b);
            const std::vector<uint8_t> blk(a.data + bo, a.data + be); const uint8_t* want = in.data() + off + (size_t)b * a.bs;
            {   std::unique_ptr<uint8_t[]> s(new uint8_t[blk.size()]); memcpy(s.get(), blk.data(), blk.size());
#ifdef AXW_NEGATIVE
                std::unique_ptr<uint8_t[]> o(new uint8_t[k - 1 ? k - 1 : 1]); if (rng() % 2) (void)axw::dec_wide<16, 32>(s.get(), blk.size(), o.get(), k); else (void)axw::dec_wide<32, 64>(s.get(), blk.size(), o.get(), k);
                if (k > 1) { printf("NEGATIVE CONTROL NOT CAUGHT\n"); return 4; } continue;
#endif
                std::unique_ptr<uint8_t[]> oa(new uint8_t[k]), ob(new uint8_t[k]);
                for (int v = 0; v < 3; v++) { const uint32_t r = v == 0 ? axw::dec_block(s.get(), blk.size(), oa.get(), k) : v == 1 ? axw::dec_wide<16, 32>(s.get(), blk.size(), oa.get(), k) : axw::dec_wide<32, 64>(s.get(), blk.size(), oa.get(), k);
                    if (r != k || memcmp(oa.get(), want, k)) { printf("DECODER A (path %d) WRONG on a valid block n=%u lvl=%d b=%u\n", v, n, lvl, b); return 2; } }
                if (axf_dec_block(s.get(), blk.size(), ob.get(), k, 5) != k || memcmp(ob.get(), want, k)) { printf("GENERIC DECODER WRONG on a valid block n=%u lvl=%d b=%u\n", n, lvl, b); return 2; }
            }
            blocks++;
            for (int m = 0; m < 64; m++) {
                std::vector<uint8_t> x = blk; uint32_t nn = k; const int kind = (int)(rng() % 7);
                const uint32_t ntok = blk.size() >= 12 ? (uint32_t)blk[0] | (uint32_t)blk[1] << 8 | (uint32_t)blk[2] << 16 | (uint32_t)blk[3] << 24 : 0;
                if (kind == 0) { int c = 1 + (int)(rng() % 8); while (c--) x[rng() % x.size()] ^= (uint8_t)(1u << (rng() % 8)); }
                else if (kind == 1) { const size_t p = rng() % x.size(), L = std::min<size_t>(x.size() - p, 1 + rng() % 64); for (size_t q = 0; q < L; q++) x[p + q] = (uint8_t)rng(); }
                else if (kind == 2) x.resize(rng() % (x.size() + 1));
                else if (kind == 3) { size_t L = 1 + rng() % 300; while (L--) x.push_back((uint8_t)rng()); }
                else if (kind == 4) { if (ntok) { const size_t i = 12 + 4 * (rng() % ntok); uint32_t t; memcpy(&t, x.data() + i, 4);
                    const int w = (int)(rng() % 5);
                    if (w == 0) t = (t & ~63u) | (uint32_t)(rng() % 64);                      // ll, 0..63 (63: an extension)
                    else if (w == 1) t = (t & ~(63u << 6)) | (uint32_t)(rng() % 64) << 6;     // mc, 0..63
                    else if (w == 2) t = (t & 0xfffu) | (uint32_t)(rng() & 0xfffff) << 12;   // distance
                    else if (w == 3) t = (t & 0xfffu) | (uint32_t)(rng() % 4096) << 12;      // a near distance (source before the block)
                    else t = (uint32_t)rng();
                    memcpy(x.data() + i, &t, 4); } }
                else if (kind == 5) { const size_t p = 4 * (rng() % 3); uint32_t v; memcpy(&v, x.data() + p, 4); v += (uint32_t)(rng() % 7) - 3; if (rng() % 4 == 0) v = (uint32_t)rng(); memcpy(x.data() + p, &v, 4); }
                else nn = (rng() % 2) ? (uint32_t)(rng() % (k + 200)) : k + (uint32_t)(rng() % 3) - 1;
                mutants++;
                std::unique_ptr<uint8_t[]> s(new uint8_t[x.size() ? x.size() : 1]); if (!x.empty()) memcpy(s.get(), x.data(), x.size());
                std::unique_ptr<uint8_t[]> oa(new uint8_t[nn ? nn : 1]), ob(new uint8_t[nn ? nn : 1]);
                const uint32_t rb = axf_dec_block(s.get(), x.size(), ob.get(), nn, 5); uint32_t ra = 0;
                for (int v = 0; v < 3; v++) {
                    ra = v == 0 ? axw::dec_block(s.get(), x.size(), oa.get(), nn) : v == 1 ? axw::dec_wide<16, 32>(s.get(), x.size(), oa.get(), nn) : axw::dec_wide<32, 64>(s.get(), x.size(), oa.get(), nn);
                    if (ra != rb || (ra && memcmp(oa.get(), ob.get(), nn))) {
                        printf("DECODERS DISAGREE n=%u lvl=%d b=%u kind=%d path=%d: A=%u generic=%u%s\n", n, lvl, b, kind, v, ra, rb, ra == rb ? " (bytes differ)" : ""); return 2; } }
                if (ra) both_ok++; else both_bad++;
            }
        }
    }
    printf("head_fastp4_wide_fuzz\tpass\t%llu valid archives (levels 4, 8, 9), %llu blocks decoded right by decoder A (choice, paths A and W) and the generic decoder, %llu block mutants: %llu rejected by all four, %llu decoded by all four to the same bytes; no disagreement, no ASan/UBSan report in %.0f s\n",
           (unsigned long long)seeds, (unsigned long long)blocks, (unsigned long long)mutants, (unsigned long long)both_bad, (unsigned long long)both_ok, now() - t0);
    return 0;
#endif
}
