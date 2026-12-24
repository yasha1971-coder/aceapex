// make_seeds.cpp - seed corpus for fuzz_api (see fuzz_api.cpp for the input layout): raw-path seeds are byte 0 = 0
// followed by a valid archive (levels 1, 2, 3, 11, 14, 18, 21 of text, DNA lines, zeros, random; 300 B .. 70 KB; 21 = the
// CM profile, header version 4, 2.7.0; 22 = BWT, version 5, 2.8.0, in builds with AX_BWT; BWT-TAR-1: three version-7 archives
// built here from the level-22 blocks of their pieces - small inputs stay version 5, so the encoder alone never writes these);
// VERIFY-path seeds are byte 0 = 0x80 | level index, 25 zero bytes (no edit, no cut), then the original.
// Usage: make_seeds DIR
#include "aceapex.h"
#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cstring>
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

#ifdef AX_BWT
// BWT-TAR-1: a version-7 archive (FORMAT_BWT 6.1) of the pieces of in, assembled from the one-block version-5 archives of each piece
static uint32_t crc32c(const uint8_t* p, size_t n) { uint32_t c = ~0u; while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0x82F63B78u & (0u - (c & 1u))); } return ~c; }
static void w32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void w64(uint8_t* p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static uint32_t r32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static bool v7_archive(const std::vector<uint8_t>& in, const std::vector<size_t>& cuts, std::vector<uint8_t>& out) {
    std::vector<size_t> st{0}; for (size_t c : cuts) st.push_back(c); st.push_back(in.size());
    const uint32_t nb = (uint32_t)st.size() - 1; std::vector<std::vector<uint8_t>> blk(nb); uint32_t mem = 1; uint64_t bs = 0, pay = 0;
    for (uint32_t b = 0; b < nb; b++) { const size_t n = st[b + 1] - st[b]; std::vector<uint8_t> z(aceapex_compress_bound(n));
        const int64_t zs = aceapex_compress(in.data() + st[b], n, z.data(), z.size(), 22, 1); if (zs <= 0 || r32(z.data() + 8) != 5 || r32(z.data() + 24) != 1) return false;
        blk[b].assign(z.begin() + 68 + 16, z.begin() + zs); mem = std::max(mem, r32(z.data() + 40)); bs = std::max<uint64_t>(bs, n); pay += blk[b].size(); }
    std::vector<uint8_t> whole(aceapex_compress_bound(in.size())); if (aceapex_compress(in.data(), in.size(), whole.data(), whole.size(), 22, 1) <= 0) return false;   // its header: XXH3 of in
    const size_t head = 68 + 16 * ((size_t)nb + 1); out.assign(head, 0); memcpy(out.data(), "ACEPX2\0\0", 8); w32(&out[8], 7); w64(&out[12], in.size()); w32(&out[20], (uint32_t)bs); w32(&out[24], nb);
    memcpy(&out[28], whole.data() + 28, 8); w32(&out[36], 3); w32(&out[40], mem); w64(&out[52], pay);
    uint64_t o = 0; for (uint32_t b = 0; b <= nb; b++) { w64(&out[68 + 8 * b], o); w64(&out[68 + 8 * (nb + 1) + 8 * b], st[b]); if (b < nb) o += blk[b].size(); }
    for (uint32_t b = 0; b < nb; b++) out.insert(out.end(), blk[b].begin(), blk[b].end());
    w32(&out[44], crc32c(&out[68], head - 68)); w32(&out[48], crc32c(out.data(), 68));
    return true;
}
#endif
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
    int n7 = 0;
#ifdef AX_BWT
    {   // BWT-TAR-1: version-7 raw seeds - text pieces of 3000 / 5000 / 800 B; text + random (a stored block) + DNA; one block of 20 KB
        std::vector<uint8_t> t = gen(0, 8800), m = gen(0, 4000), r = gen(3, 3000), d = gen(1, 6000); m.insert(m.end(), r.begin(), r.end()); m.insert(m.end(), d.begin(), d.end());
        const std::vector<uint8_t> one = gen(0, 20000);
        const std::vector<std::pair<const std::vector<uint8_t>*, std::vector<size_t>>> cs = {{&t, {3000, 8000}}, {&m, {4000, 7000}}, {&one, {}}};
        for (const auto& c : cs) { std::vector<uint8_t> a; if (!v7_archive(*c.first, c.second, a)) return 1;
            std::vector<uint8_t> r1(1, 0); r1.insert(r1.end(), a.begin(), a.end()); put(std::string(argv[1]) + "/raw_bwt7_" + std::to_string(n7++), r1); }
    }
#endif
#ifdef AX_BWT
    // BWT-TAR-1 step 3: the version-7 fixtures as raw seeds - block methods 1 and 2 (CLD2, FORMAT_BWT 6.5); run from the repository root
    for (const char* fx : {"verify/fixtures/bwt/v7/bwt_tar3.aet", "verify/fixtures/bwt/v7/bwt_tar3_cld2.aet", "verify/fixtures/bwt/v7/bwt_tar3_default.aet"}) {
        FILE* p = fopen(fx, "rb"); if (!p) continue; std::vector<uint8_t> r1(1, 0); int c; while ((c = fgetc(p)) != EOF) r1.push_back((uint8_t)c); fclose(p);
        put(std::string(argv[1]) + "/raw_bwt7_" + std::to_string(n7++), r1); }
#endif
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
    // BLOCKSUM-1: raw-path seeds of --ra and --ra-gpu (version 2 with the block digest trailer)
    for (int kind = 0; kind < 4; kind++) for (int g = 0; g < 2; g++) {
        const std::vector<uint8_t> in = gen(kind, 70000); std::vector<uint8_t> z(aceapex_compress_bound(in.size()));
        const int64_t zs = g ? aceapex_compress_ra_gpu(in.data(), in.size(), z.data(), z.size(), 12, 1) : aceapex_compress_ra(in.data(), in.size(), z.data(), z.size(), 12, 1);
        if (zs <= 0) return 1;
        std::vector<uint8_t> r(1, 0); r.insert(r.end(), z.begin(), z.begin() + zs); put(std::string(argv[1]) + "/raw_bsum_" + std::to_string(2 * kind + g), r); }
    int k9 = 0;
#ifdef AX_BWT
    // DENSEL-LEVEL-1: level 27 (header version 9): the same, with bit 5 of byte 0
    for (int kind = 0; kind < 4; kind++) for (size_t n : sz) {
        const std::vector<uint8_t> in = gen(kind, n); std::vector<uint8_t> z(aceapex_compress_bound(n));
        const int64_t zs = aceapex_compress(in.data(), n, z.data(), z.size(), 27, 1);
        if (zs <= 0) return 1;
        std::vector<uint8_t> r(1, 0); r.insert(r.end(), z.begin(), z.begin() + zs); put(std::string(argv[1]) + "/raw_dense_" + std::to_string(k9), r);
        std::vector<uint8_t> v(26, 0); v[0] = 0xA0; v.insert(v.end(), in.begin(), in.end()); put(std::string(argv[1]) + "/verify_dense_" + std::to_string(k9), v);
        k9++;
    }
#endif
    printf("%d raw + %d verify seeds + 4 FASTQ-profile seeds + %d version-7 seeds + %d + %d level-26 seeds + %d + %d level-27 seeds + 8 raw --ra / --ra-gpu seeds\n", k, k, n7, k8, k8, k9, k9);
    return 0;
}
