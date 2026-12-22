// make_seeds.cpp - seed corpus for fuzz_api (see fuzz_api.cpp for the input layout): raw-path seeds are byte 0 = 0
// followed by a valid archive (levels 1, 2, 3, 11, 14, 18, 21 of text, DNA lines, zeros, random; 300 B .. 70 KB; 21 = the
// CM profile, header version 4, 2.7.0; 22 = BWT, version 5, 2.8.0, in builds with AX_BWT);
// VERIFY-path seeds are byte 0 = 0x80 | level index, 25 zero bytes (no edit, no cut), then the original.
// Usage: make_seeds DIR
#include "aceapex.h"
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
static uint64_t rs = 88172645463325252ull;
static uint64_t rnd() { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static std::vector<uint8_t> gen(int kind, size_t n) {
    std::vector<uint8_t> p(n); static const char* w[] = {"the ", "block ", "archive ", "genome ", "of ", "and\n"};
    for (size_t i = 0; i < n; ) {
        if (kind == 0) { const char* s = w[rnd() % 6]; while (*s && i < n) p[i++] = (uint8_t)*s++; }
        else if (kind == 1) { p[i] = (i % 61 == 60) ? '\n' : (uint8_t)"ACGT"[rnd() & 3]; i++; }
        else if (kind == 2) p[i++] = 0;
        else p[i++] = (uint8_t)rnd();
    }
    return p;
}
static void put(const std::string& path, const std::vector<uint8_t>& b) {
    FILE* f = fopen(path.c_str(), "wb"); if (!f) return; fwrite(b.data(), 1, b.size(), f); fclose(f);
}
int main(int argc, char** argv) {
    if (argc < 2) return 1;
#ifdef AX_BWT
    static const int lv[] = {11, 12, 13, 1, 4, 8, 21, 22}, li[] = {0, 1, 2, 3, 6, 10, 15, 14}; const int nl = 8;   // 22: BWT (2.8.0)
#else
    static const int lv[] = {11, 12, 13, 1, 4, 8, 21}, li[] = {0, 1, 2, 3, 6, 10, 15}; const int nl = 7;
#endif
    static const size_t sz[] = {300, 70000};
    int k = 0;
    for (int kind = 0; kind < 4; kind++) for (size_t n : sz) for (int j = 0; j < nl; j++) {
        const std::vector<uint8_t> in = gen(kind, n);
        std::vector<uint8_t> z(aceapex_compress_bound(n));
        const int64_t zs = aceapex_compress(in.data(), n, z.data(), z.size(), lv[j], 1);
        if (zs <= 0) return 1;
        std::vector<uint8_t> r(1, 0); r.insert(r.end(), z.begin(), z.begin() + zs);
        put(std::string(argv[1]) + "/raw" + std::to_string(k), r);
        std::vector<uint8_t> v(26, 0); v[0] = (uint8_t)(0x80 | li[j]); v.insert(v.end(), in.begin(), in.end());
        put(std::string(argv[1]) + "/verify" + std::to_string(k), v);
        k++;
    }
    // FQPROF-1: raw-path seeds of the FASTQ record-block profile (header version 6): FASTQ-like reads and a text (raw blocks)
    for (size_t n : sz) for (int t = 0; t < 2; t++) {
        std::vector<uint8_t> in; uint32_t x = 7 + (uint32_t)n + (uint32_t)t;
        while (in.size() < n) { x = x * 1103515245u + 12345u; const int L = 20 + (int)(x >> 24) % 100; char h[32];
            const int hl = snprintf(h, sizeof h, t ? "line %d of a text\n" : "@read%d\n", (int)in.size()); in.insert(in.end(), h, h + hl);
            if (t) continue;
            for (int i = 0; i < L; i++) { x = x * 1103515245u + 12345u; in.push_back((uint8_t)"ACGT"[(x >> 16) & 3]); }
            in.push_back('\n'); in.push_back('+'); in.push_back('\n');
            for (int i = 0; i < L; i++) { x = x * 1103515245u + 12345u; in.push_back((uint8_t)('#' + (x >> 16) % 40)); } in.push_back('\n'); }
        std::vector<uint8_t> z(aceapex_compress_bound(in.size()));
        const int64_t zs = aceapex_compress_fastq(in.data(), in.size(), z.data(), z.size(), 1);
        if (zs <= 0) return 1;
        std::vector<uint8_t> r(1, 0); r.insert(r.end(), z.begin(), z.begin() + zs);
        put(std::string(argv[1]) + "/raw_fastq" + std::to_string(n) + "_" + std::to_string(t), r); }
    // FASTP7-EMBED-1: level 26 (header version 8): raw-path seeds, and VERIFY-path seeds with bit 6 of byte 0 (fuzz_api.cpp)
    int k8 = 0;
    for (int kind = 0; kind < 4; kind++) for (size_t n : sz) {
        const std::vector<uint8_t> in = gen(kind, n);
        std::vector<uint8_t> z(aceapex_compress_bound(n));
        const int64_t zs = aceapex_compress(in.data(), n, z.data(), z.size(), 26, 1);
        if (zs <= 0) return 1;
        std::vector<uint8_t> r(1, 0); r.insert(r.end(), z.begin(), z.begin() + zs);
        put(std::string(argv[1]) + "/raw_fast8_" + std::to_string(k8), r);
        std::vector<uint8_t> v(26, 0); v[0] = 0xC0; v.insert(v.end(), in.begin(), in.end());
        put(std::string(argv[1]) + "/verify_fast8_" + std::to_string(k8), v);
        k8++;
    }
    printf("%d raw + %d verify seeds + 4 FASTQ-profile seeds + %d + %d level-26 seeds\n", k, k, k8, k8);
    return 0;
}
